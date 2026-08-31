#pragma once

#include "device_storage.h"

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*device_controls_status_callback_t)(void);

void device_controls_init(bool storage_ready, bool audio_ready, uint8_t fallback_volume,
                          device_controls_status_callback_t status_callback);

uint8_t device_controls_get_volume(void);
uint8_t device_controls_get_brightness(void);

bool device_controls_set_volume(uint8_t volume);
bool device_controls_set_brightness(uint8_t brightness);

device_preferences_t device_controls_current_preferences(void);
void device_controls_mark_preferences_saved(void);
void device_controls_flush_preferences_if_due(int64_t now_us, bool transport_running);

#ifdef __cplusplus
}
#endif
