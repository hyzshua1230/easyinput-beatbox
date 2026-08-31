#pragma once

#include "pattern.h"

#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    pattern_bank_t banks[BEATBOX_BANK_COUNT];
    uint32_t revision;
    uint16_t bpm;
    uint8_t swing;
    uint8_t volume;
    uint8_t brightness;
    bool click;
    bool drum_mode;
} device_storage_snapshot_t;

typedef struct {
    uint8_t volume;
    uint8_t brightness;
} device_preferences_t;

esp_err_t device_storage_init(void);
esp_err_t device_storage_load(device_storage_snapshot_t *out);
esp_err_t device_storage_save(const device_storage_snapshot_t *snapshot);
esp_err_t device_storage_load_preferences(device_preferences_t *out);
esp_err_t device_storage_save_preferences(const device_preferences_t *prefs);
