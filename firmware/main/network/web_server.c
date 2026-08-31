#include "web_server.h"

#include "esp_http_server.h"
#include "esp_log.h"
#include "host_protocol.h"
#include "transport_websocket.h"

#include <stdlib.h>
#include <unistd.h>

static const char *TAG = "web_server";
static httpd_handle_t s_server;

static esp_err_t ws_post_handshake_cb(httpd_req_t *req)
{
    return transport_websocket_on_connect(req->handle, httpd_req_to_sockfd(req));
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    httpd_ws_frame_t frame = {0};
    esp_err_t err = httpd_ws_recv_frame(req, &frame, 0);
    if (err != ESP_OK) return err;
    if (frame.type != HTTPD_WS_TYPE_TEXT) {
        return frame.type == HTTPD_WS_TYPE_PING || frame.type == HTTPD_WS_TYPE_PONG ||
                       frame.type == HTTPD_WS_TYPE_CLOSE
                   ? ESP_OK
                   : ESP_ERR_NOT_SUPPORTED;
    }
    if (!frame.final) return ESP_ERR_NOT_SUPPORTED;
    if (frame.len == 0) return ESP_OK;
    if (frame.len > HOST_PROTOCOL_MAX_MESSAGE_LEN) return ESP_ERR_INVALID_SIZE;

    uint8_t *payload = calloc(1, frame.len + 1);
    if (payload == NULL) return ESP_ERR_NO_MEM;
    frame.payload = payload;
    err = httpd_ws_recv_frame(req, &frame, frame.len);
    if (err == ESP_OK) {
        err = transport_websocket_on_frame(req->handle, httpd_req_to_sockfd(req), payload,
                                           frame.len);
    }
    free(payload);
    return err;
}

static void on_session_close(httpd_handle_t server, int sockfd)
{
    transport_websocket_on_close(server, sockfd);
    if (sockfd >= 0) close(sockfd);
}

static const httpd_uri_t s_ws_uri = {
    .uri = "/ws",
    .method = HTTP_GET,
    .handler = ws_handler,
    .user_ctx = NULL,
    .is_websocket = true,
    .ws_post_handshake_cb = ws_post_handshake_cb,
};

esp_err_t web_server_start(void)
{
    if (s_server != NULL) return ESP_OK;
    (void)transport_websocket_init();

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.max_open_sockets = 6;
    config.stack_size = 6144;
    config.lru_purge_enable = true;
    config.close_fn = on_session_close;

    esp_err_t err = httpd_start(&s_server, &config);
    if (err != ESP_OK) {
        s_server = NULL;
        return err;
    }
    if ((err = httpd_register_uri_handler(s_server, &s_ws_uri)) != ESP_OK) {
        (void)httpd_stop(s_server);
        s_server = NULL;
        return err;
    }

    ESP_LOGI(TAG, "HTTP server ready: /ws");
    return ESP_OK;
}

bool web_server_ready(void)
{
    return s_server != NULL;
}
