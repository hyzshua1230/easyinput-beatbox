#pragma once

#include "esp_err.h"
#include "host_session.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t transport_manager_init(void);
esp_err_t transport_manager_register(host_transport_type_t type, host_session_send_fn send,
                                     void *context, host_session_t **out_session);
void transport_manager_unregister(host_session_t *session);
host_session_t *transport_manager_get_usb_session(void);

/* Host protocol output always passes through these framing-neutral paths. */
esp_err_t host_send_to_session(host_session_t *session, const char *json, size_t len);
void host_broadcast(const char *json, size_t len);

#ifdef __cplusplus
}
#endif
