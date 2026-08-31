#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"
#include "host_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Host link over USB-Serial/JTAG.
 * Domain events framed as newline JSON (protocol v2). See docs/host-protocol.md.
 */

esp_err_t host_link_init(void);
bool host_link_ready(void);

void host_link_send_hello(void);
void host_link_send_start(void);
void host_link_send_continue(void);
void host_link_send_stop(void);
void host_link_send_beat(bool accent, uint8_t beat_in_bar, uint8_t step);
void host_link_send_position(uint32_t bar, uint8_t step, uint8_t beat, uint16_t tick,
                             bool accent);
void host_link_send_note(uint8_t note, uint8_t velocity);
/** Live key feedback for host UI: index 0..7 = S1..S8, down=1/0. */
void host_link_send_key(uint8_t index, bool down);
void host_link_send_status(uint16_t bpm, bool running, uint8_t beat_in_bar, uint8_t step,
                           uint32_t bar, uint16_t tick, bool drum_mode, uint8_t volume,
                           uint8_t brightness, bool battery_valid, uint16_t battery_mv,
                           uint8_t battery_percent, bool external_power, bool charging,
                           uint32_t uptime_s);
void host_link_send_pattern_dump(void);
void host_link_send_ack(const char *cmd, bool ok, uint32_t rev);
void host_link_send_error(const char *cmd, const char *msg);

typedef host_protocol_handlers_t host_link_handlers_t;

void host_link_set_handlers(const host_link_handlers_t *handlers);
void host_link_poll_rx(void);

#ifdef __cplusplus
}
#endif
