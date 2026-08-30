#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool valid;
    uint16_t millivolts;
    uint8_t percent;
    bool external_power;
    bool charging;
} board_battery_status_t;

esp_err_t board_battery_init(void);
esp_err_t board_battery_poll(int64_t now_us);
void board_battery_get_status(board_battery_status_t *out);

#ifdef __cplusplus
}
#endif
