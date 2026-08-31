#pragma once

#include "esp_err.h"
#include "host_session.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOST_PROTOCOL_MAX_MESSAGE_LEN 2048

typedef void (*host_on_transport_fn)(bool start, bool restart);
typedef void (*host_on_bpm_fn)(uint16_t bpm);
typedef void (*host_on_swing_fn)(uint8_t swing);
typedef void (*host_on_variation_fn)(uint8_t var);
typedef void (*host_on_fill_fn)(bool held);
typedef void (*host_on_note_fn)(uint8_t note, uint8_t velocity);
typedef void (*host_on_click_fn)(bool enabled);
typedef void (*host_on_mode_fn)(bool drum_mode);
typedef void (*host_on_volume_fn)(uint8_t volume);
typedef void (*host_on_brightness_fn)(uint8_t brightness);
typedef void (*host_on_pattern_set_fn)(uint8_t bank, uint32_t rev, const uint8_t *bytes);
typedef void (*host_on_save_fn)(void);
typedef void (*host_on_ping_fn)(void);
typedef void (*host_on_record_fn)(bool armed);

typedef struct {
    host_on_transport_fn on_transport;
    host_on_bpm_fn on_bpm;
    host_on_swing_fn on_swing;
    host_on_variation_fn on_variation;
    host_on_fill_fn on_fill;
    host_on_note_fn on_note;
    host_on_click_fn on_click;
    host_on_mode_fn on_mode;
    host_on_volume_fn on_volume;
    host_on_brightness_fn on_brightness;
    host_on_pattern_set_fn on_pattern_set;
    host_on_save_fn on_save;
    host_on_ping_fn on_ping;
    host_on_record_fn on_record;
} host_protocol_handlers_t;

esp_err_t host_protocol_init(void);
void host_protocol_set_handlers(const host_protocol_handlers_t *handlers);

/* Transports submit bytes here; command callbacks run from host_protocol_poll(). */
void host_protocol_receive(host_session_t *session, const uint8_t *data, size_t len);
/* 清理断开会话的半包，避免固定槽位复用后串入下一客户端。 */
void host_protocol_forget_session(host_session_t *session);
void host_protocol_poll(void);

void host_protocol_send_hello(void);
void host_protocol_send_hello_to_session(host_session_t *session);
void host_protocol_send_start(void);
void host_protocol_send_continue(void);
void host_protocol_send_stop(void);
void host_protocol_send_beat(bool accent, uint8_t beat_in_bar, uint8_t step);
void host_protocol_send_position(uint32_t bar, uint8_t step, uint8_t beat, uint16_t tick,
                                 bool accent);
void host_protocol_send_note(uint8_t note, uint8_t velocity);
void host_protocol_send_key(uint8_t index, bool down);
void host_protocol_send_status(uint16_t bpm, bool running, uint8_t beat_in_bar, uint8_t step,
                               uint32_t bar, uint16_t tick, bool drum_mode, uint8_t volume,
                               uint8_t brightness, bool battery_valid, uint16_t battery_mv,
                               uint8_t battery_percent, bool external_power, bool charging,
                               uint32_t uptime_s);
void host_protocol_send_pattern_dump(void);
void host_protocol_send_pattern_dump_to_session(host_session_t *session);
void host_protocol_send_ack(const char *cmd, bool ok, uint32_t rev);
void host_protocol_send_error(const char *cmd, const char *msg);

#ifdef __cplusplus
}
#endif
