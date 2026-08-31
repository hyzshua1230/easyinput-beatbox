#include "host_protocol.h"

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "pattern.h"
#include "transport_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_PROTOCOL_QUEUE_DEPTH 8
#define HOST_PROTOCOL_POLL_BUDGET 8

typedef struct {
    host_session_t *session;
    uint32_t session_id;
    size_t len;
    char data[HOST_PROTOCOL_MAX_MESSAGE_LEN + 1];
} host_protocol_message_t;

typedef struct {
    host_session_t *session;
    uint32_t session_id;
    size_t len;
    char data[HOST_PROTOCOL_MAX_MESSAGE_LEN + 1];
} host_protocol_rx_state_t;

static host_protocol_handlers_t s_handlers;
static QueueHandle_t s_message_queue;
static SemaphoreHandle_t s_rx_mutex;
static host_protocol_rx_state_t s_rx[HOST_SESSION_MAX];

static void send_json(host_session_t *session, const char *json)
{
    if (json == NULL) {
        return;
    }
    if (session != NULL) {
        (void)host_send_to_session(session, json, strlen(json));
    } else {
        host_broadcast(json, strlen(json));
    }
}

static bool extract_quoted_type(const char *line, char *out, size_t out_len)
{
    const char *t = strstr(line, "\"t\"");
    if (t == NULL) return false;
    const char *colon = strchr(t, ':');
    if (colon == NULL) return false;
    const char *q1 = strchr(colon, '"');
    if (q1 == NULL) return false;
    const char *q2 = strchr(q1 + 1, '"');
    if (q2 == NULL || (size_t)(q2 - (q1 + 1)) >= out_len) return false;
    memcpy(out, q1 + 1, (size_t)(q2 - (q1 + 1)));
    out[q2 - (q1 + 1)] = '\0';
    return true;
}

static bool extract_int_field(const char *line, const char *key, long *out)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\":", key);
    const char *p = strstr(line, pattern);
    if (p == NULL) return false;
    const char *value = p + strlen(pattern);
    char *end = NULL;
    const long parsed = strtol(value, &end, 10);
    if (end == value) return false;
    *out = parsed;
    return true;
}

static bool extract_quoted_field(const char *line, const char *key, char *out, size_t out_len)
{
    char pattern[32];
    snprintf(pattern, sizeof(pattern), "\"%s\"", key);
    const char *p = strstr(line, pattern);
    if (p == NULL) return false;
    const char *colon = strchr(p, ':');
    if (colon == NULL) return false;
    const char *q1 = strchr(colon, '"');
    if (q1 == NULL) return false;
    const char *q2 = strchr(q1 + 1, '"');
    if (q2 == NULL || (size_t)(q2 - (q1 + 1)) >= out_len) return false;
    memcpy(out, q1 + 1, (size_t)(q2 - (q1 + 1)));
    out[q2 - (q1 + 1)] = '\0';
    return true;
}

static void handle_message(host_session_t *session, const char *line)
{
    char type[32];
    if (!extract_quoted_type(line, type, sizeof(type))) return;

    if (strcmp(type, "start") == 0) {
        if (s_handlers.on_transport) s_handlers.on_transport(true, true);
        return;
    }
    if (strcmp(type, "continue") == 0) {
        if (s_handlers.on_transport) s_handlers.on_transport(true, false);
        return;
    }
    if (strcmp(type, "stop") == 0) {
        if (s_handlers.on_transport) s_handlers.on_transport(false, false);
        return;
    }
    if (strcmp(type, "ping") == 0) {
        host_protocol_send_hello_to_session(session);
        if (s_handlers.on_ping) s_handlers.on_ping();
        else host_protocol_send_pattern_dump_to_session(session);
        return;
    }
    if (strcmp(type, "bpm") == 0 && s_handlers.on_bpm) {
        long bpm = 120;
        if (extract_int_field(line, "v", &bpm)) s_handlers.on_bpm((uint16_t)bpm);
        return;
    }
    if (strcmp(type, "swing") == 0 && s_handlers.on_swing) {
        long swing = 50;
        if (extract_int_field(line, "v", &swing)) s_handlers.on_swing((uint8_t)swing);
        return;
    }
    if (strcmp(type, "variation") == 0 && s_handlers.on_variation) {
        long var = 0;
        if (extract_int_field(line, "v", &var)) s_handlers.on_variation((uint8_t)var);
        return;
    }
    if (strcmp(type, "fill") == 0 && s_handlers.on_fill) {
        long fill = 0;
        if (extract_int_field(line, "v", &fill)) s_handlers.on_fill(fill != 0);
        return;
    }
    if (strcmp(type, "click") == 0 && s_handlers.on_click) {
        long click = 1;
        if (extract_int_field(line, "v", &click)) s_handlers.on_click(click != 0);
        return;
    }
    if (strcmp(type, "mode") == 0 && s_handlers.on_mode) {
        long mode = 0;
        if (extract_int_field(line, "v", &mode)) s_handlers.on_mode(mode != 0);
        return;
    }
    if (strcmp(type, "volume") == 0 && s_handlers.on_volume) {
        long volume = 100;
        if (extract_int_field(line, "v", &volume)) {
            if (volume < 0) volume = 0;
            if (volume > BEATBOX_VOLUME_MAX) volume = BEATBOX_VOLUME_MAX;
            s_handlers.on_volume((uint8_t)volume);
        }
        return;
    }
    if (strcmp(type, "brightness") == 0 && s_handlers.on_brightness) {
        long brightness = 100;
        if (extract_int_field(line, "v", &brightness)) {
            if (brightness < 0) brightness = 0;
            if (brightness > 100) brightness = 100;
            s_handlers.on_brightness((uint8_t)brightness);
        }
        return;
    }
    if (strcmp(type, "note") == 0 && s_handlers.on_note) {
        long n = 0;
        long v = 127;
        if (extract_int_field(line, "n", &n)) {
            (void)extract_int_field(line, "v", &v);
            s_handlers.on_note((uint8_t)n, (uint8_t)v);
        }
        return;
    }
    if (strcmp(type, "pattern_get") == 0) {
        host_protocol_send_pattern_dump_to_session(session);
        return;
    }
    if (strcmp(type, "pattern_set") == 0 && s_handlers.on_pattern_set) {
        long bank = 0;
        long rev = 0;
        char hex[BEATBOX_PATTERN_HEX_CHARS + 1];
        if (!extract_int_field(line, "bank", &bank) || !extract_int_field(line, "rev", &rev) ||
            !extract_quoted_field(line, "p", hex, sizeof(hex))) {
            host_protocol_send_error("pattern_set", "bad_args");
            return;
        }
        uint8_t bytes[BEATBOX_PATTERN_BYTES];
        if (pattern_decode_hex(hex, bytes) != ESP_OK) {
            host_protocol_send_error("pattern_set", "bad_hex");
            return;
        }
        s_handlers.on_pattern_set((uint8_t)bank, (uint32_t)rev, bytes);
        return;
    }
    if (strcmp(type, "save") == 0 && s_handlers.on_save) {
        s_handlers.on_save();
        return;
    }
    if (strcmp(type, "record") == 0 && s_handlers.on_record) {
        long armed = 0;
        if (extract_int_field(line, "v", &armed)) s_handlers.on_record(armed != 0);
    }
}

static host_protocol_rx_state_t *rx_state_for(host_session_t *session)
{
    for (size_t i = 0; i < HOST_SESSION_MAX; ++i) {
        if (s_rx[i].session == session) {
            if (s_rx[i].session_id != session->session_id) {
                s_rx[i].session_id = session->session_id;
                s_rx[i].len = 0;
            }
            return &s_rx[i];
        }
    }
    for (size_t i = 0; i < HOST_SESSION_MAX; ++i) {
        if (s_rx[i].session == NULL) {
            s_rx[i].session = session;
            s_rx[i].session_id = session->session_id;
            return &s_rx[i];
        }
    }
    return NULL;
}

static void enqueue_message(host_session_t *session, const char *data, size_t len)
{
    if (s_message_queue == NULL || len == 0 || len > HOST_PROTOCOL_MAX_MESSAGE_LEN) return;
    host_protocol_message_t message = {
        .session = session,
        .session_id = session->session_id,
        .len = len,
    };
    memcpy(message.data, data, len);
    message.data[len] = '\0';
    (void)xQueueSend(s_message_queue, &message, 0);
}

esp_err_t host_protocol_init(void)
{
    if (s_message_queue != NULL) return ESP_OK;
    memset(s_rx, 0, sizeof(s_rx));
    memset(&s_handlers, 0, sizeof(s_handlers));
    s_rx_mutex = xSemaphoreCreateMutex();
    if (s_rx_mutex == NULL) return ESP_ERR_NO_MEM;
    s_message_queue = xQueueCreate(HOST_PROTOCOL_QUEUE_DEPTH, sizeof(host_protocol_message_t));
    if (s_message_queue == NULL) {
        vSemaphoreDelete(s_rx_mutex);
        s_rx_mutex = NULL;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void host_protocol_set_handlers(const host_protocol_handlers_t *handlers)
{
    if (handlers != NULL) s_handlers = *handlers;
    else memset(&s_handlers, 0, sizeof(s_handlers));
}

void host_protocol_receive(host_session_t *session, const uint8_t *data, size_t len)
{
    if (session == NULL || data == NULL || len == 0 || !session->connected) return;
    host_session_note_rx(session);
    if (s_rx_mutex == NULL || xSemaphoreTake(s_rx_mutex, portMAX_DELAY) != pdTRUE) return;
    host_protocol_rx_state_t *rx = rx_state_for(session);
    if (rx == NULL) {
        xSemaphoreGive(s_rx_mutex);
        return;
    }

    for (size_t i = 0; i < len; ++i) {
        const char c = (char)data[i];
        if (c == '\r') continue;
        if (c == '\n') {
            if (rx->len > 0) {
                rx->data[rx->len] = '\0';
                enqueue_message(session, rx->data, rx->len);
                rx->len = 0;
            }
            continue;
        }
        if (rx->len + 1 < sizeof(rx->data)) rx->data[rx->len++] = c;
        else rx->len = 0;
    }
    xSemaphoreGive(s_rx_mutex);
}

void host_protocol_forget_session(host_session_t *session)
{
    if (session == NULL || s_rx_mutex == NULL ||
        xSemaphoreTake(s_rx_mutex, portMAX_DELAY) != pdTRUE) {
        return;
    }

    for (size_t i = 0; i < HOST_SESSION_MAX; ++i) {
        if (s_rx[i].session == session) {
            s_rx[i].session = NULL;
            s_rx[i].session_id = 0;
            s_rx[i].len = 0;
            break;
        }
    }
    xSemaphoreGive(s_rx_mutex);
}

void host_protocol_poll(void)
{
    if (s_message_queue == NULL) return;
    host_protocol_message_t message;
    for (int i = 0; i < HOST_PROTOCOL_POLL_BUDGET; ++i) {
        if (xQueueReceive(s_message_queue, &message, 0) != pdTRUE) break;
        if (message.session != NULL && message.session->connected &&
            message.session->session_id == message.session_id) {
            handle_message(message.session, message.data);
        }
    }
}

void host_protocol_send_hello_to_session(host_session_t *session)
{
    send_json(session,
              "{\"t\":\"hello\",\"v\":2,\"name\":\"EasyInput Beatbox\",\"caps\":[\"drum\",\"pattern\","
              "\"swing\",\"volume\",\"record\",\"brightness\",\"battery\",\"uptime\",\"storage\"]}");
}

void host_protocol_send_hello(void) { host_protocol_send_hello_to_session(NULL); }
void host_protocol_send_start(void) { send_json(NULL, "{\"t\":\"start\"}"); }
void host_protocol_send_continue(void) { send_json(NULL, "{\"t\":\"continue\"}"); }
void host_protocol_send_stop(void) { send_json(NULL, "{\"t\":\"stop\"}"); }

void host_protocol_send_beat(bool accent, uint8_t beat_in_bar, uint8_t step)
{
    char line[128];
    snprintf(line, sizeof(line), "{\"t\":\"beat\",\"accent\":%d,\"beat\":%u,\"step\":%u}",
             accent ? 1 : 0, (unsigned)(beat_in_bar & 0x03), (unsigned)(step & 0x0f));
    send_json(NULL, line);
}

void host_protocol_send_position(uint32_t bar, uint8_t step, uint8_t beat, uint16_t tick,
                                 bool accent)
{
    char line[160];
    snprintf(line, sizeof(line),
             "{\"t\":\"position\",\"bar\":%lu,\"step\":%u,\"beat\":%u,\"tick\":%u,\"accent\":%d}",
             (unsigned long)bar, (unsigned)(step & 0x0f), (unsigned)(beat & 0x03),
             (unsigned)tick, accent ? 1 : 0);
    send_json(NULL, line);
}

void host_protocol_send_note(uint8_t note, uint8_t velocity)
{
    char line[96];
    snprintf(line, sizeof(line), "{\"t\":\"note\",\"n\":%u,\"v\":%u}", (unsigned)note,
             (unsigned)velocity);
    send_json(NULL, line);
}

void host_protocol_send_key(uint8_t index, bool down)
{
    char line[72];
    snprintf(line, sizeof(line), "{\"t\":\"key\",\"i\":%u,\"v\":%d}", (unsigned)(index & 0x07),
             down ? 1 : 0);
    send_json(NULL, line);
}

void host_protocol_send_status(uint16_t bpm, bool running, uint8_t beat_in_bar, uint8_t step,
                               uint32_t bar, uint16_t tick, bool drum_mode, uint8_t volume,
                               uint8_t brightness, bool battery_valid, uint16_t battery_mv,
                               uint8_t battery_percent, bool external_power, bool charging,
                               uint32_t uptime_s)
{
    char line[448];
    if (battery_valid) {
        snprintf(line, sizeof(line),
                 "{\"t\":\"state\",\"bpm\":%u,\"run\":%d,\"beat\":%u,\"step\":%u,"
                 "\"bar\":%lu,\"tick\":%u,\"swing\":%u,\"var\":%u,\"fill\":%d,"
                 "\"rev\":%lu,\"click\":%d,\"mode\":%u,\"vol\":%u,\"bright\":%u,"
                 "\"bat_mv\":%u,\"bat_pct\":%u,\"ext_power\":%d,\"charging\":%d,"
                 "\"uptime_s\":%lu}",
                 (unsigned)bpm, running ? 1 : 0, (unsigned)(beat_in_bar & 0x03),
                 (unsigned)(step & 0x0f), (unsigned long)bar, (unsigned)tick,
                 (unsigned)pattern_swing(), (unsigned)pattern_variation(),
                 pattern_fill_active() ? 1 : 0, (unsigned long)pattern_revision(),
                 pattern_click_enabled() ? 1 : 0, drum_mode ? 1u : 0u,
                 (unsigned)(volume > BEATBOX_VOLUME_MAX ? BEATBOX_VOLUME_MAX : volume),
                 (unsigned)(brightness > 100u ? 100u : brightness), (unsigned)battery_mv,
                 (unsigned)(battery_percent > 100u ? 100u : battery_percent),
                 external_power ? 1 : 0, charging ? 1 : 0, (unsigned long)uptime_s);
    } else {
        snprintf(line, sizeof(line),
                 "{\"t\":\"state\",\"bpm\":%u,\"run\":%d,\"beat\":%u,\"step\":%u,"
                 "\"bar\":%lu,\"tick\":%u,\"swing\":%u,\"var\":%u,\"fill\":%d,"
                 "\"rev\":%lu,\"click\":%d,\"mode\":%u,\"vol\":%u,\"bright\":%u,"
                 "\"ext_power\":%d,\"charging\":%d,\"uptime_s\":%lu}",
                 (unsigned)bpm, running ? 1 : 0, (unsigned)(beat_in_bar & 0x03),
                 (unsigned)(step & 0x0f), (unsigned long)bar, (unsigned)tick,
                 (unsigned)pattern_swing(), (unsigned)pattern_variation(),
                 pattern_fill_active() ? 1 : 0, (unsigned long)pattern_revision(),
                 pattern_click_enabled() ? 1 : 0, drum_mode ? 1u : 0u,
                 (unsigned)(volume > BEATBOX_VOLUME_MAX ? BEATBOX_VOLUME_MAX : volume),
                 (unsigned)(brightness > 100u ? 100u : brightness), external_power ? 1 : 0,
                 charging ? 1 : 0, (unsigned long)uptime_s);
    }
    send_json(NULL, line);
}

static void send_pattern_dump(host_session_t *session)
{
    char hex[BEATBOX_PATTERN_HEX_CHARS + 1];
    char line[280];
    for (uint8_t bank = 0; bank < BEATBOX_BANK_COUNT; ++bank) {
        pattern_encode_hex(pattern_bank(bank), hex, sizeof(hex));
        snprintf(line, sizeof(line), "{\"t\":\"pattern\",\"bank\":%u,\"rev\":%lu,\"p\":\"%s\"}",
                 (unsigned)bank, (unsigned long)pattern_revision(), hex);
        send_json(session, line);
    }
}

void host_protocol_send_pattern_dump(void) { send_pattern_dump(NULL); }
void host_protocol_send_pattern_dump_to_session(host_session_t *session) { send_pattern_dump(session); }

void host_protocol_send_ack(const char *cmd, bool ok, uint32_t rev)
{
    char line[128];
    snprintf(line, sizeof(line), "{\"t\":\"ack\",\"cmd\":\"%s\",\"ok\":%d,\"rev\":%lu}",
             cmd ? cmd : "", ok ? 1 : 0, (unsigned long)rev);
    send_json(NULL, line);
}

void host_protocol_send_error(const char *cmd, const char *msg)
{
    char line[192];
    snprintf(line, sizeof(line), "{\"t\":\"error\",\"cmd\":\"%s\",\"msg\":\"%s\"}",
             cmd ? cmd : "", msg ? msg : "");
    send_json(NULL, line);
}
