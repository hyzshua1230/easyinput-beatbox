#include "device_controls.h"

#include "audio_click.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "led_status.h"

static const char *TAG = "device_controls";
static bool s_storage_ready;
static bool s_audio_ready;
static uint8_t s_fallback_volume;
static bool s_preferences_dirty;
static int64_t s_preferences_changed_us;
static device_controls_status_callback_t s_status_callback;

#define PREFERENCES_SAVE_DELAY_US 2000000LL

void device_controls_init(bool storage_ready, bool audio_ready, uint8_t fallback_volume,
                          device_controls_status_callback_t status_callback)
{
    s_storage_ready = storage_ready;
    s_audio_ready = audio_ready;
    s_fallback_volume = fallback_volume;
    s_preferences_dirty = false;
    s_preferences_changed_us = 0;
    s_status_callback = status_callback;
}

uint8_t device_controls_get_volume(void)
{
    return s_audio_ready ? audio_click_get_volume() : s_fallback_volume;
}

uint8_t device_controls_get_brightness(void)
{
    return led_status_get_brightness();
}

static void mark_preferences_dirty(void)
{
    if (!s_storage_ready) {
        return;
    }
    s_preferences_dirty = true;
    s_preferences_changed_us = esp_timer_get_time();
}

static void notify_status(void)
{
    if (s_status_callback != NULL) {
        s_status_callback();
    }
}

bool device_controls_set_volume(uint8_t volume)
{
    if (!s_audio_ready) {
        return false;
    }
    if (volume > BEATBOX_VOLUME_MAX) {
        volume = BEATBOX_VOLUME_MAX;
    }
    const uint8_t old_volume = audio_click_get_volume();
    if (audio_click_set_volume(volume) != ESP_OK) {
        return false;
    }
    if (old_volume != volume) {
        mark_preferences_dirty();
    }
    notify_status();
    return true;
}

bool device_controls_set_brightness(uint8_t brightness)
{
    if (brightness > 100u) {
        brightness = 100u;
    }
    const uint8_t old_brightness = led_status_get_brightness();
    if (led_status_set_brightness(brightness) != ESP_OK) {
        return false;
    }
    if (old_brightness != brightness) {
        mark_preferences_dirty();
    }
    notify_status();
    return true;
}

device_preferences_t device_controls_current_preferences(void)
{
    return (device_preferences_t){
        .volume = device_controls_get_volume(),
        .brightness = device_controls_get_brightness(),
    };
}

void device_controls_mark_preferences_saved(void)
{
    s_preferences_dirty = false;
}

void device_controls_flush_preferences_if_due(int64_t now_us, bool transport_running)
{
    if (!s_storage_ready || !s_preferences_dirty) {
        return;
    }
    if (transport_running) {
        /*
         * 播放期间持续延后计时，确保停止后仍完整等待 2 秒，
         * 而不是把播放中的空闲时间计入 NVS 保存窗口。
         */
        s_preferences_changed_us = now_us;
        return;
    }
    if (now_us - s_preferences_changed_us < PREFERENCES_SAVE_DELAY_US) {
        return;
    }

    const device_preferences_t preferences = device_controls_current_preferences();
    const esp_err_t err = device_storage_save_preferences(&preferences);
    if (err == ESP_OK) {
        s_preferences_dirty = false;
        ESP_LOGI(TAG, "saved device preferences");
    } else {
        s_preferences_changed_us = now_us;
        ESP_LOGW(TAG, "device preferences save failed: %s", esp_err_to_name(err));
    }
}
