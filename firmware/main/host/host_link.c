#include "host_link.h"

#include "host_protocol.h"
#include "transport_manager.h"
#include "transport_usb.h"

esp_err_t host_link_init(void)
{
    esp_err_t err = transport_manager_init();
    if (err != ESP_OK) return err;
    err = host_protocol_init();
    if (err != ESP_OK) return err;
    err = transport_usb_init();
    if (err != ESP_OK) return err;

    host_protocol_send_hello();
    return ESP_OK;
}

bool host_link_ready(void)
{
    return transport_usb_ready();
}

void host_link_send_hello(void) { host_protocol_send_hello(); }
void host_link_send_start(void) { host_protocol_send_start(); }
void host_link_send_continue(void) { host_protocol_send_continue(); }
void host_link_send_stop(void) { host_protocol_send_stop(); }

void host_link_send_beat(bool accent, uint8_t beat_in_bar, uint8_t step)
{
    host_protocol_send_beat(accent, beat_in_bar, step);
}

void host_link_send_position(uint32_t bar, uint8_t step, uint8_t beat, uint16_t tick,
                             bool accent)
{
    host_protocol_send_position(bar, step, beat, tick, accent);
}

void host_link_send_note(uint8_t note, uint8_t velocity)
{
    host_protocol_send_note(note, velocity);
}

void host_link_send_key(uint8_t index, bool down)
{
    host_protocol_send_key(index, down);
}

void host_link_send_status(uint16_t bpm, bool running, uint8_t beat_in_bar, uint8_t step,
                           uint32_t bar, uint16_t tick, bool drum_mode, uint8_t volume,
                           uint8_t brightness, bool battery_valid, uint16_t battery_mv,
                           uint8_t battery_percent, bool external_power, bool charging,
                           uint32_t uptime_s)
{
    host_protocol_send_status(bpm, running, beat_in_bar, step, bar, tick, drum_mode, volume,
                              brightness, battery_valid, battery_mv, battery_percent,
                              external_power, charging, uptime_s);
}

void host_link_send_pattern_dump(void)
{
    host_protocol_send_pattern_dump();
}

void host_link_send_ack(const char *cmd, bool ok, uint32_t rev)
{
    host_protocol_send_ack(cmd, ok, rev);
}

void host_link_send_error(const char *cmd, const char *msg)
{
    host_protocol_send_error(cmd, msg);
}

void host_link_set_handlers(const host_link_handlers_t *handlers)
{
    host_protocol_set_handlers(handlers);
}

void host_link_poll_rx(void)
{
    transport_usb_poll();
    host_protocol_poll();
}
