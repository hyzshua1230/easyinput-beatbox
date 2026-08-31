#include "wifi_manager.h"

#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_wifi.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "wifi";
static const char *WIFI_AP_PASSWORD = "EasyInput123!";
static bool s_ready;
static char s_ssid[33];

esp_err_t wifi_manager_start(void)
{
    if (s_ready) return ESP_OK;

    esp_err_t err = esp_netif_init();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
    err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();
    err = esp_wifi_init(&init_config);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    uint8_t mac[6] = {0};
    err = esp_read_mac(mac, ESP_MAC_WIFI_STA);
    if (err != ESP_OK) return err;
    snprintf(s_ssid, sizeof(s_ssid), "EasyInput-%02X%02X", mac[4], mac[5]);

    if (esp_netif_create_default_wifi_ap() == NULL) return ESP_ERR_NO_MEM;

    wifi_config_t ap_config = {0};
    memcpy(ap_config.ap.ssid, s_ssid, strlen(s_ssid));
    ap_config.ap.ssid_len = strlen(s_ssid);
    memcpy(ap_config.ap.password, WIFI_AP_PASSWORD, strlen(WIFI_AP_PASSWORD));
    ap_config.ap.channel = 1;
    ap_config.ap.max_connection = 4;
    ap_config.ap.authmode = WIFI_AUTH_WPA2_PSK;
    ap_config.ap.pmf_cfg.required = false;

    if ((err = esp_wifi_set_mode(WIFI_MODE_AP)) != ESP_OK) return err;
    if ((err = esp_wifi_set_config(WIFI_IF_AP, &ap_config)) != ESP_OK) return err;
    if ((err = esp_wifi_start()) != ESP_OK) return err;

    s_ready = true;
    ESP_LOGI(TAG, "SoftAP ready: %s (WebSocket at 192.168.4.1/ws)", s_ssid);
    return ESP_OK;
}

bool wifi_manager_ready(void)
{
    return s_ready;
}

const char *wifi_manager_get_ssid(void)
{
    return s_ready ? s_ssid : NULL;
}
