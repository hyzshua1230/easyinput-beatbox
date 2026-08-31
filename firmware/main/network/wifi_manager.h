#pragma once

#include "esp_err.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t wifi_manager_start(void);
bool wifi_manager_ready(void);
const char *wifi_manager_get_ssid(void);

#ifdef __cplusplus
}
#endif
