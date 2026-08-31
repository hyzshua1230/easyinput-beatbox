#include "transport_manager.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

#include <string.h>

static const char *TAG = "transport";
static host_session_t s_sessions[HOST_SESSION_MAX];
static SemaphoreHandle_t s_session_mutex;
static uint32_t s_next_session_id = 1;
static bool s_initialized;

static bool lock_sessions(void)
{
    return s_session_mutex != NULL &&
           xSemaphoreTake(s_session_mutex, pdMS_TO_TICKS(100)) == pdTRUE;
}

static void unlock_sessions(void)
{
    (void)xSemaphoreGive(s_session_mutex);
}

esp_err_t transport_manager_init(void)
{
    if (s_initialized) {
        return ESP_OK;
    }
    s_session_mutex = xSemaphoreCreateMutex();
    if (s_session_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }
    memset(s_sessions, 0, sizeof(s_sessions));
    s_next_session_id = 1;
    s_initialized = true;
    ESP_LOGI(TAG, "session manager ready (USB=1, WebSocket=%d)",
             HOST_WEBSOCKET_SESSION_MAX);
    return ESP_OK;
}

esp_err_t transport_manager_register(host_transport_type_t type, host_session_send_fn send,
                                     void *context, host_session_t **out_session)
{
    if (!s_initialized || send == NULL || out_session == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!lock_sessions()) {
        return ESP_ERR_TIMEOUT;
    }

    size_t first = 0;
    size_t last = HOST_SESSION_MAX;
    if (type == HOST_TRANSPORT_USB) {
        last = 1;
    }

    for (size_t i = first; i < last; ++i) {
        if (s_sessions[i].connected) {
            if (type == HOST_TRANSPORT_USB && s_sessions[i].send == send) {
                *out_session = &s_sessions[i];
                unlock_sessions();
                return ESP_OK;
            }
            continue;
        }
        host_session_init(&s_sessions[i], s_next_session_id++, type, send, context);
        *out_session = &s_sessions[i];
        unlock_sessions();
        return ESP_OK;
    }

    unlock_sessions();
    return ESP_ERR_NO_MEM;
}

void transport_manager_unregister(host_session_t *session)
{
    if (!s_initialized || session == NULL || !lock_sessions()) {
        return;
    }
    host_session_disconnect(session);
    unlock_sessions();
}

host_session_t *transport_manager_get_usb_session(void)
{
    if (!s_initialized) {
        return NULL;
    }
    return s_sessions[0].connected ? &s_sessions[0] : NULL;
}

esp_err_t host_send_to_session(host_session_t *session, const char *json, size_t len)
{
    if (session == NULL || json == NULL || len == 0 || !s_initialized || !lock_sessions()) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!session->connected || session->send == NULL) {
        unlock_sessions();
        return ESP_ERR_INVALID_STATE;
    }

    const int result = session->send(session, (const uint8_t *)json, len);
    if (result >= 0) {
        host_session_note_tx(session);
    }
    unlock_sessions();
    return result >= 0 ? ESP_OK : ESP_FAIL;
}

void host_broadcast(const char *json, size_t len)
{
    if (json == NULL || len == 0 || !s_initialized || !lock_sessions()) {
        return;
    }
    for (size_t i = 0; i < HOST_SESSION_MAX; ++i) {
        host_session_t *session = &s_sessions[i];
        if (!session->connected || session->send == NULL) {
            continue;
        }
        if (session->send(session, (const uint8_t *)json, len) >= 0) {
            host_session_note_tx(session);
        }
    }
    unlock_sessions();
}
