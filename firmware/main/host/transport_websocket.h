#pragma once

#include "esp_err.h"
#include "esp_http_server.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

esp_err_t transport_websocket_init(void);
esp_err_t transport_websocket_on_connect(httpd_handle_t server, int sockfd);
esp_err_t transport_websocket_on_frame(httpd_handle_t server, int sockfd, const uint8_t *data,
                                       size_t len);
void transport_websocket_on_close(httpd_handle_t server, int sockfd);

#ifdef __cplusplus
}
#endif
