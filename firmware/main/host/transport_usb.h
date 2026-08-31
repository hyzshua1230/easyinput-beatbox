#pragma once

#include "esp_err.h"
#include "host_session.h"

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t transport_usb_init(void);
bool transport_usb_ready(void);
host_session_t *transport_usb_session(void);
void transport_usb_poll(void);

#ifdef __cplusplus
}
#endif
