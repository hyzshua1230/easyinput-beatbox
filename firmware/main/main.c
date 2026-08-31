#include "audio_click.h"
#include "board_battery.h"
#include "board_keys.h"
#include "board_power.h"
#include "clock.h"
#include "quick_settings.h"
#include "device_storage.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host_link.h"
#include "led_status.h"
#include "nvs.h"
#include "web_server.h"
#include "wifi_manager.h"
#include "pattern.h"
#include "tempo.h"

static const char *TAG = "beatbox";
static bool s_audio_ready;
static uint8_t s_last_beat_in_bar;
static uint8_t s_last_step;
static uint32_t s_last_bar;
static uint16_t s_last_tick;
static uint32_t s_quarter_count;
static bool s_prev_keys[8];
static bool s_fill_held;
/* Power-on product mode is the standalone P1 metronome. */
static bool s_drum_mode;
/* Host UI overdub: lock S7 / S8 / encoder press while armed. */
static bool s_record_armed;
static device_storage_snapshot_t s_startup_project = {
    .bpm = 120,
    .swing = 50,
    .volume = 100,
    .brightness = 100,
    .click = true,
    .drum_mode = false,
};
static bool s_storage_ready;
static bool s_preferences_dirty;
static int64_t s_preferences_changed_us;

#define QUICK_SETTINGS_VALUE_STEP 5
#define PREFERENCES_SAVE_DELAY_US 2000000LL

static void send_status(void)
{
    const uint8_t volume = s_audio_ready ? audio_click_get_volume() : 100;
    board_battery_status_t battery = {0};
    board_battery_get_status(&battery);
    const uint32_t uptime_s = (uint32_t)(esp_timer_get_time() / 1000000LL);
    host_link_send_status(tempo_get_bpm(), tempo_is_running(), s_last_beat_in_bar, s_last_step,
                          s_last_bar, s_last_tick, s_drum_mode, volume,
                          led_status_get_brightness(), battery.valid, battery.millivolts,
                          battery.percent, battery.external_power, battery.charging, uptime_s);
}

static void apply_encoder_bpm(int8_t delta)
{
    if (delta == 0) {
        return;
    }
    const int64_t now = esp_timer_get_time();
    tempo_set_bpm((uint16_t)((int)tempo_get_bpm() + (int)delta));
    if (s_audio_ready) {
        (void)audio_click_set_bpm(tempo_get_bpm());
    }
    led_status_show_tempo(tempo_get_bpm(), now);
    send_status();
    ESP_LOGI(TAG, "BPM -> %u", tempo_get_bpm());
}

static uint8_t volume_to_percent(uint8_t volume)
{
    return (uint8_t)(((uint16_t)volume * 100u + (BEATBOX_VOLUME_MAX / 2u)) /
                      BEATBOX_VOLUME_MAX);
}

static void show_quick_settings_feedback(int64_t now_us)
{
    switch (quick_settings_mode()) {
    case QUICK_SETTINGS_VOLUME:
        led_status_show_setting(
            LED_SETTING_VOLUME,
            volume_to_percent(s_audio_ready ? audio_click_get_volume() : s_startup_project.volume),
            now_us);
        break;
    case QUICK_SETTINGS_BRIGHTNESS:
        led_status_show_setting(LED_SETTING_BRIGHTNESS, led_status_get_brightness(), now_us);
        break;
    case QUICK_SETTINGS_NORMAL:
    default:
        led_status_hide_setting();
        break;
    }
}

static void mark_preferences_dirty(void)
{
    if (!s_storage_ready) {
        return;
    }
    s_preferences_dirty = true;
    s_preferences_changed_us = esp_timer_get_time();
}

static bool set_device_volume(uint8_t volume)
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
    send_status();
    return true;
}

static bool set_device_brightness(uint8_t brightness)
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
    send_status();
    return true;
}

static device_preferences_t current_device_preferences(void)
{
    return (device_preferences_t){
        .volume = s_audio_ready ? audio_click_get_volume() : s_startup_project.volume,
        .brightness = led_status_get_brightness(),
    };
}

static void apply_quick_settings_rotation(int8_t delta, int64_t now_us)
{
    if (!quick_settings_rotate(delta, now_us)) {
        return;
    }

    switch (quick_settings_mode()) {
    case QUICK_SETTINGS_VOLUME: {
        int value = (int)audio_click_get_volume() + (int)delta * QUICK_SETTINGS_VALUE_STEP;
        if (value < 0) {
            value = 0;
        } else if (value > BEATBOX_VOLUME_MAX) {
            value = BEATBOX_VOLUME_MAX;
        }
        (void)set_device_volume((uint8_t)value);
        break;
    }
    case QUICK_SETTINGS_BRIGHTNESS: {
        int value = (int)led_status_get_brightness() + (int)delta * QUICK_SETTINGS_VALUE_STEP;
        if (value < 0) {
            value = 0;
        } else if (value > 100) {
            value = 100;
        }
        (void)set_device_brightness((uint8_t)value);
        break;
    }
    case QUICK_SETTINGS_NORMAL:
    default:
        return;
    }
    show_quick_settings_feedback(now_us);
}

static void flush_preferences_if_due(int64_t now_us)
{
    if (!s_storage_ready || !s_preferences_dirty) {
        return;
    }
    if (tempo_is_running()) {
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

    const device_preferences_t prefs = current_device_preferences();
    const esp_err_t err = device_storage_save_preferences(&prefs);
    if (err == ESP_OK) {
        s_preferences_dirty = false;
        ESP_LOGI(TAG, "saved device preferences");
    } else {
        s_preferences_changed_us = now_us;
        ESP_LOGW(TAG, "device preferences save failed: %s", esp_err_to_name(err));
    }
}

static void render_event(const audio_beat_event_t *event, int64_t now_us)
{
    s_last_beat_in_bar = event->beat_in_bar;
    s_last_step = event->step;
    s_last_bar = event->bar;
    s_last_tick = event->tick;

    if (event->is_quarter) {
        led_status_on_beat((uint8_t)(s_quarter_count & 0xff), event->accent, now_us);
        host_link_send_beat(event->accent, event->beat_in_bar, event->step);
        s_quarter_count++;
    }
    if (event->is_step) {
        host_link_send_position(event->bar, event->step, event->beat_in_bar, event->tick,
                                event->accent);
    }
}

static void transport_set(bool running, bool restart, bool from_host)
{
    if (running) {
        if (tempo_is_running() && !restart) {
            return;
        }
        tempo_set_running(true);
        if (restart) {
            s_last_beat_in_bar = 0;
            s_last_step = 0;
            s_last_bar = 0;
            s_last_tick = 0;
            s_quarter_count = 0;
        }
        if (s_audio_ready) {
            (void)audio_click_set_bpm(tempo_get_bpm());
            (void)audio_click_set_running(true, restart);
        }
        ESP_LOGI(TAG, "%s @ %u BPM", restart ? "PLAY" : "CONTINUE", tempo_get_bpm());
        if (!from_host) {
            if (restart) {
                host_link_send_start();
            } else {
                host_link_send_continue();
            }
        }
        send_status();
        return;
    }

    if (!tempo_is_running()) {
        return;
    }
    tempo_set_running(false);
    if (s_audio_ready) {
        (void)audio_click_stop();
    }
    if (s_audio_ready) {
        audio_click_get_position(&s_last_bar, &s_last_step, &s_last_beat_in_bar, &s_last_tick);
    }
    ESP_LOGI(TAG, "STOP");
    if (!from_host) {
        host_link_send_stop();
    }
    send_status();
}

static void on_host_transport(bool start, bool restart)
{
    transport_set(start, restart, true);
}

static void on_host_bpm(uint16_t bpm)
{
    tempo_set_bpm(beatbox_clamp_bpm(bpm));
    if (s_audio_ready) {
        (void)audio_click_set_bpm(tempo_get_bpm());
    }
    send_status();
    ESP_LOGI(TAG, "BPM from host -> %u", tempo_get_bpm());
}

static void on_host_swing(uint8_t swing)
{
    pattern_set_swing(swing);
    send_status();
}

static void on_host_variation(uint8_t var)
{
    if (tempo_is_running()) {
        pattern_request_variation(var);
    } else {
        pattern_set_variation_immediate(var);
    }
    led_status_show_variation(var, esp_timer_get_time());
    send_status();
}

static void on_host_fill(bool held)
{
    s_fill_held = held;
    pattern_set_fill(held);
    led_status_set_fill(held);
    send_status();
}

static void on_host_note(uint8_t note, uint8_t velocity)
{
    if (s_audio_ready) {
        (void)audio_click_play_note(note, velocity ? velocity : 127);
    }
    host_link_send_note(note, velocity ? velocity : 127);
}

static void on_host_click(bool enabled)
{
    pattern_set_click(enabled);
    if (s_audio_ready) {
        (void)audio_click_set_metronome(enabled);
    }
    send_status();
}

static void on_host_mode(bool drum_mode)
{
    /* `mode` enables the drum layer; metronome click stays an independent switch. */
    s_drum_mode = drum_mode;
    if (s_audio_ready) {
        (void)audio_click_set_mode(drum_mode ? AUDIO_MODE_DRUM : AUDIO_MODE_METRONOME);
    }
    send_status();
}

static void on_host_volume(uint8_t volume)
{
    (void)set_device_volume(volume);
}

static void on_host_brightness(uint8_t brightness)
{
    (void)set_device_brightness(brightness);
}

static void on_host_pattern_set(uint8_t bank, uint32_t rev, const uint8_t *bytes)
{
    const esp_err_t err = pattern_set_bank(bank, rev, bytes);
    if (err == ESP_OK) {
        host_link_send_ack("pattern_set", true, pattern_revision());
        send_status();
    } else {
        host_link_send_error("pattern_set", "bad_bank");
        host_link_send_ack("pattern_set", false, pattern_revision());
    }
}

static void on_host_save(void)
{
    if (tempo_is_running()) {
        host_link_send_ack("save", false, pattern_revision());
        host_link_send_error("save", "transport_running");
        return;
    }

    device_storage_snapshot_t snapshot = {
        .revision = pattern_revision(),
        .bpm = tempo_get_bpm(),
        .swing = pattern_swing(),
        .volume = s_audio_ready ? audio_click_get_volume() : 100,
        .brightness = led_status_get_brightness(),
        .click = pattern_click_enabled(),
        .drum_mode = s_drum_mode,
    };
    pattern_copy_all(snapshot.banks);
    esp_err_t err =
        s_storage_ready ? device_storage_save(&snapshot) : ESP_ERR_INVALID_STATE;
    if (err == ESP_OK) {
        const device_preferences_t preferences = current_device_preferences();
        err = device_storage_save_preferences(&preferences);
        if (err == ESP_OK) {
            s_preferences_dirty = false;
        }
    }
    host_link_send_ack("save", err == ESP_OK, pattern_revision());
    if (err != ESP_OK) {
        host_link_send_error("save", esp_err_to_name(err));
    }
}

static void on_host_ping(void)
{
    host_link_send_pattern_dump();
    send_status();
}

static void on_host_record(bool armed)
{
    s_record_armed = armed;
    if (armed && s_fill_held) {
        on_host_fill(false);
    }
}

static void handle_pads(const board_input_snapshot_t *in)
{
    /*
     * Hardware 4×2 performance map (finger-drumming / MPC style):
     *   S1 CHH  S2 OHH  S3 Clap S4 Rim
     *   S5 Kick S6 Snare S7 A/B|Fill S8 Play
     * Foundation Kick+Snare sit on the bottom row; hats/perc above.
     */
    static const uint8_t pad_notes[6] = {
        BEATBOX_NOTE_CHH, BEATBOX_NOTE_OHH, BEATBOX_NOTE_CLAP, BEATBOX_NOTE_RIM,
        BEATBOX_NOTE_KICK, BEATBOX_NOTE_SNARE,
    };
    static int64_t s7_down_us;
    static bool s7_armed;
    static bool s7_fill_from_hold;
    const int64_t now = esp_timer_get_time();
    const int64_t fill_hold_us = 280000;

    for (int i = 0; i < 8; ++i) {
        if (in->s[i] != s_prev_keys[i]) {
            host_link_send_key((uint8_t)i, in->s[i]);
        }
    }

    for (int i = 0; i < 6; ++i) {
        if (in->s[i] && !s_prev_keys[i]) {
            on_host_note(pad_notes[i], 127);
        }
    }

    if (s_record_armed) {
        /* Recording: ignore S7 A/B|Fill and clear any pending hold state. */
        if (!in->s[6] && s_prev_keys[6]) {
            if (s7_fill_from_hold && s_fill_held) {
                on_host_fill(false);
            }
            s7_armed = false;
            s7_fill_from_hold = false;
        } else if (!in->s[6]) {
            s7_armed = false;
            s7_fill_from_hold = false;
        }
    } else {
        /* S7: hold engages Fill; short tap toggles A/B. */
        if (in->s[6] && !s_prev_keys[6]) {
            s7_down_us = now;
            s7_armed = true;
            s7_fill_from_hold = false;
        }
        if (in->s[6] && s7_armed && !s7_fill_from_hold && (now - s7_down_us) >= fill_hold_us) {
            s7_fill_from_hold = true;
            if (!s_fill_held) {
                on_host_fill(true);
            }
        }
        if (!in->s[6] && s_prev_keys[6]) {
            if (s7_fill_from_hold) {
                if (s_fill_held) {
                    on_host_fill(false);
                }
            } else if (s7_armed) {
                on_host_variation(pattern_variation() ? 0 : 1);
            }
            s7_armed = false;
            s7_fill_from_hold = false;
        }
    }

    for (int i = 0; i < 8; ++i) {
        s_prev_keys[i] = in->s[i];
    }
}

void app_main(void)
{
    ESP_ERROR_CHECK(board_keys_init());
    ESP_ERROR_CHECK(board_battery_init());
    (void)board_battery_poll(esp_timer_get_time());
    ESP_ERROR_CHECK(board_power_enable_peripherals());
    ESP_ERROR_CHECK(pattern_init());
    const esp_err_t storage_init_error = device_storage_init();
    if (storage_init_error == ESP_OK) {
        s_storage_ready = true;
        const esp_err_t load_error = device_storage_load(&s_startup_project);
        if (load_error == ESP_OK) {
            (void)pattern_restore_all(s_startup_project.banks, s_startup_project.revision,
                                      s_startup_project.swing, s_startup_project.click);
            s_drum_mode = s_startup_project.drum_mode;
            ESP_LOGI(TAG, "restored saved project");
        } else if (load_error != ESP_ERR_NVS_NOT_FOUND &&
                   load_error != ESP_ERR_NVS_NOT_INITIALIZED) {
            ESP_LOGW(TAG, "saved project unavailable: %s", esp_err_to_name(load_error));
        }
    } else {
        ESP_LOGW(TAG, "NVS unavailable: %s", esp_err_to_name(storage_init_error));
    }

    if (s_storage_ready) {
        device_preferences_t preferences = {
            .volume = s_startup_project.volume,
            .brightness = s_startup_project.brightness,
        };
        const esp_err_t preferences_error = device_storage_load_preferences(&preferences);
        if (preferences_error == ESP_OK) {
            s_startup_project.volume = preferences.volume;
            s_startup_project.brightness = preferences.brightness;
            ESP_LOGI(TAG, "restored device preferences");
        } else if (preferences_error != ESP_ERR_NVS_NOT_FOUND &&
                   preferences_error != ESP_ERR_NVS_NOT_INITIALIZED) {
            ESP_LOGW(TAG, "device preferences unavailable: %s",
                     esp_err_to_name(preferences_error));
        }
    }
    ESP_ERROR_CHECK(host_link_init());

    const host_link_handlers_t handlers = {
        .on_transport = on_host_transport,
        .on_bpm = on_host_bpm,
        .on_swing = on_host_swing,
        .on_variation = on_host_variation,
        .on_fill = on_host_fill,
        .on_note = on_host_note,
        .on_click = on_host_click,
        .on_mode = on_host_mode,
        .on_volume = on_host_volume,
        .on_brightness = on_host_brightness,
        .on_pattern_set = on_host_pattern_set,
        .on_save = on_host_save,
        .on_ping = on_host_ping,
        .on_record = on_host_record,
    };
    host_link_set_handlers(&handlers);

    ESP_ERROR_CHECK(led_status_init());
    ESP_ERROR_CHECK(led_status_set_brightness(s_startup_project.brightness));
    quick_settings_init();
    const esp_err_t audio_err = audio_click_init();
    if (audio_err != ESP_OK) {
        ESP_LOGW(TAG, "audio init failed (%s); LEDs/keys still run", esp_err_to_name(audio_err));
    } else {
        s_audio_ready = true;
    }
    ESP_ERROR_CHECK(tempo_init(s_startup_project.bpm));
    if (s_audio_ready) {
        ESP_ERROR_CHECK(audio_click_set_volume(s_startup_project.volume));
        ESP_ERROR_CHECK(audio_click_set_bpm(tempo_get_bpm()));
        ESP_ERROR_CHECK(audio_click_set_metronome(pattern_click_enabled()));
        ESP_ERROR_CHECK(audio_click_set_mode(s_drum_mode ? AUDIO_MODE_DRUM
                                                        : AUDIO_MODE_METRONOME));
    }

    const esp_err_t wifi_err = wifi_manager_start();
    if (wifi_err == ESP_OK) {
        const esp_err_t web_err = web_server_start();
        if (web_err != ESP_OK) {
            ESP_LOGW(TAG, "WebSocket server unavailable: %s", esp_err_to_name(web_err));
        }
    } else {
        ESP_LOGW(TAG, "SoftAP unavailable: %s", esp_err_to_name(wifi_err));
    }

    ESP_ERROR_CHECK(led_status_set_solid_rgb(0, 18, 0));
    vTaskDelay(pdMS_TO_TICKS(300));
    ESP_ERROR_CHECK(led_status_clear());

    host_link_send_hello();
    host_link_send_pattern_dump();
    send_status();
    ESP_LOGI(TAG, "Ready. Pads=S1-6, S7=A/B|Fill-hold, Play=enc/S8, USB=Serial v2, Wi-Fi=/ws");

    int64_t last_status_us = 0;
    int64_t last_hello_us = 0;
    int64_t last_led_frame_us = 0;

    while (true) {
        board_input_snapshot_t in = {0};
        ESP_ERROR_CHECK(board_keys_poll(&in));

        const int64_t input_now_us = esp_timer_get_time();
        if (in.enc_long_press) {
            quick_settings_cycle(input_now_us);
            show_quick_settings_feedback(input_now_us);
        }

        if (in.enc_delta != 0) {
            if (quick_settings_active()) {
                apply_quick_settings_rotation(in.enc_delta, input_now_us);
            } else {
                apply_encoder_bpm(in.enc_delta);
            }
        }

        if (in.enc_short_press && quick_settings_active()) {
            quick_settings_touch(input_now_us);
            show_quick_settings_feedback(input_now_us);
        }

        /* S8 / encoder short press: Play-Stop — locked out while host REC is armed. */
        if ((in.enc_short_press || in.s8_press) && !s_record_armed) {
            /* Encoder click mirrors S8 in the host pad matrix when S8 wasn't the source. */
            if (in.enc_short_press && !in.s[7]) {
                host_link_send_key(7, true);
            }
            if (tempo_is_running()) {
                transport_set(false, false, false);
            } else {
                /* Resume from saved position; Start only when already at zero. */
                const bool at_zero =
                    s_last_bar == 0 && s_last_step == 0 && s_last_tick == 0;
                transport_set(true, at_zero, false);
            }
        }

        handle_pads(&in);
        host_link_poll_rx();

        const int64_t now = esp_timer_get_time();
        if (quick_settings_update(now)) {
            led_status_hide_setting();
        }
        (void)board_battery_poll(now);

        audio_beat_event_t beat_event;
        while (s_audio_ready && audio_click_poll_beat(&beat_event)) {
            render_event(&beat_event, now);
        }

        if (now - last_led_frame_us >= 20000) {
            last_led_frame_us = now;
            (void)led_status_update(now, tempo_get_bpm(), tempo_is_running());
        }

        if (now - last_status_us > 500000) {
            last_status_us = now;
            if (s_audio_ready && tempo_is_running()) {
                audio_click_get_position(&s_last_bar, &s_last_step, &s_last_beat_in_bar,
                                         &s_last_tick);
            }
            send_status();
        }
        if (now - last_hello_us > 5000000) {
            last_hello_us = now;
            host_link_send_hello();
        }

        flush_preferences_if_due(now);

        vTaskDelay(1);
    }
}
