#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t led_status_init(void);
esp_err_t led_status_set_solid_rgb(uint8_t r, uint8_t g, uint8_t b);
esp_err_t led_status_set_brightness(uint8_t percent);
uint8_t led_status_get_brightness(void);

typedef enum {
    LED_SETTING_VOLUME = 0,
    LED_SETTING_BRIGHTNESS,
} led_setting_type_t;

/**
 * Trigger the next beat position and five-color rotation.
 */
void led_status_on_beat(uint8_t step, bool is_accent, int64_t now_us);

/** Render a soft five-color flow; call roughly every 10–20 ms. */
esp_err_t led_status_update(int64_t now_us, uint16_t bpm, bool running);

/** Briefly visualize the BPM range after an encoder turn. */
void led_status_show_tempo(uint16_t bpm, int64_t now_us);
/** Brief directional cue for Pattern A/B selection. */
void led_status_show_variation(uint8_t variation, int64_t now_us);
/** Show a five-pixel level meter for the temporary Quick Settings mode. */
void led_status_show_setting(led_setting_type_t type, uint8_t percent, int64_t now_us);
void led_status_hide_setting(void);
/** Keep a distinctive stage cue while Fill is held. */
void led_status_set_fill(bool active);

esp_err_t led_status_clear(void);

#ifdef __cplusplus
}
#endif
