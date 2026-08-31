#include "transport_websocket.h"

#include "host_protocol.h"
#include "host_transport.h"
#include "transport_manager.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    httpd_handle_t server;
    int sockfd;
    host_session_t *session;
} websocket_context_t;

typedef struct {
    httpd_handle_t server;
    int sockfd;
    uint32_t session_id;
    size_t len;
    uint8_t payload[];
} websocket_send_work_t;

static websocket_context_t s_contexts[HOST_WEBSOCKET_SESSION_MAX];

static websocket_context_t *find_context(httpd_handle_t server, int sockfd)
{
    for (size_t i = 0; i < HOST_WEBSOCKET_SESSION_MAX; ++i) {
        if (s_contexts[i].session != NULL && s_contexts[i].server == server &&
            s_contexts[i].sockfd == sockfd) {
            return &s_contexts[i];
        }
    }
    return NULL;
}

static void send_work(void *arg)
{
    websocket_send_work_t *work = arg;
    websocket_context_t *context = find_context(work->server, work->sockfd);
    if (context != NULL && context->session != NULL && context->session->connected &&
        context->session->session_id == work->session_id &&
        httpd_ws_get_fd_info(work->server, work->sockfd) == HTTPD_WS_CLIENT_WEBSOCKET) {
        httpd_ws_frame_t frame = {
            .final = true,
            .fragmented = false,
            .type = HTTPD_WS_TYPE_TEXT,
            .payload = work->payload,
            .len = work->len,
        };
        (void)httpd_ws_send_frame_async(work->server, work->sockfd, &frame);
    }
    free(work);
}

static int websocket_send(host_session_t *session, const uint8_t *data, size_t len)
{
    if (session == NULL || data == NULL || len == 0 || len > HOST_PROTOCOL_MAX_MESSAGE_LEN) {
        return -1;
    }
    websocket_context_t *context = session->context;
    if (context == NULL || context->server == NULL || context->sockfd < 0) return -1;

    websocket_send_work_t *work = malloc(sizeof(*work) + len);
    if (work == NULL) return -1;
    work->server = context->server;
    work->sockfd = context->sockfd;
    work->session_id = session->session_id;
    work->len = len;
    memcpy(work->payload, data, len);
    const esp_err_t err = httpd_queue_work(context->server, send_work, work);
    if (err != ESP_OK) {
        free(work);
        return -1;
    }
    return (int)len;
}

esp_err_t transport_websocket_init(void)
{
    memset(s_contexts, 0, sizeof(s_contexts));
    return ESP_OK;
}

esp_err_t transport_websocket_on_connect(httpd_handle_t server, int sockfd)
{
    if (find_context(server, sockfd) != NULL) return ESP_OK;
    for (size_t i = 0; i < HOST_WEBSOCKET_SESSION_MAX; ++i) {
        if (s_contexts[i].session != NULL) continue;
        websocket_context_t *context = &s_contexts[i];
        context->server = server;
        context->sockfd = sockfd;
        const esp_err_t err = transport_manager_register(HOST_TRANSPORT_WEBSOCKET,
                                                          websocket_send, context,
                                                          &context->session);
        if (err != ESP_OK) {
            memset(context, 0, sizeof(*context));
            return err;
        }
        return ESP_OK;
    }
    return ESP_ERR_NO_MEM;
}

esp_err_t transport_websocket_on_frame(httpd_handle_t server, int sockfd, const uint8_t *data,
                                       size_t len)
{
    websocket_context_t *context = find_context(server, sockfd);
    if (context == NULL || data == NULL || len == 0) return ESP_ERR_INVALID_STATE;
    if (memchr(data, '\n', len) != NULL || memchr(data, '\r', len) != NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    host_protocol_receive(context->session, data, len);
    static const uint8_t delimiter = '\n';
    host_protocol_receive(context->session, &delimiter, 1);
    return ESP_OK;
}

void transport_websocket_on_close(httpd_handle_t server, int sockfd)
{
    websocket_context_t *context = find_context(server, sockfd);
    if (context == NULL) return;
    host_protocol_forget_session(context->session);
    transport_manager_unregister(context->session);
    memset(context, 0, sizeof(*context));
}
