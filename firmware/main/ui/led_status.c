#include "led_status.h"

#include "board_pins.h"
#include "board_power.h"
#include "esp_check.h"
#include "esp_log.h"
#include "led_strip.h"

static const char *TAG = "led_status";
static led_strip_handle_t s_strip;
static int64_t s_last_beat_us;
static int64_t s_tempo_preview_until_us;
static int64_t s_variation_preview_until_us;
static int64_t s_setting_preview_until_us;
static uint8_t s_step;
static uint8_t s_preview_variation;
static bool s_accent;
static bool s_fill_active;
static bool s_setting_active;
static led_setting_type_t s_setting_type;
static uint8_t s_setting_percent;
static uint16_t s_preview_bpm;
static uint8_t s_brightness = 100;

typedef struct {
    uint8_t r;
    uint8_t g;
    uint8_t b;
} led_rgb_t;

/*
 * Five-color flow levels use the WS2812 scale range (0-255). The moving
 * highlight remains deliberately soft; the downbeat is clearer without
 * returning to the previous glare-heavy peak.
 */
#define LED_BASE_LEVEL       6u
#define LED_FLOW_LEVEL      18u
#define LED_BEAT_BOOST      38u
#define LED_ACCENT_BOOST    66u
#define LED_ACCENT_WASH      4u
#define LED_TEMPO_LEVEL     42u
#define LED_TEMPO_DIM_LEVEL  2u
#define LED_IDLE_LEVEL       3u
#define LED_CUE_LEVEL       38u
#define LED_CUE_DIM_LEVEL    4u
#define LED_SETTING_LEVEL   48u
#define LED_SETTING_ZERO_LEVEL 8u
#define LED_SYSTEM_MIN_BRIGHTNESS_PERCENT 3u

/* One distinct, balanced color per physical pixel. */
static const led_rgb_t s_flow_palette[] = {
    {0, 190, 165},   /* turquoise */
    {0, 115, 255},   /* azure */
    {115, 55, 255},  /* violet */
    {235, 35, 155},  /* magenta */
    {255, 105, 25},  /* amber */
};

static uint8_t scale_u8(uint8_t value, uint8_t scale)
{
    return (uint8_t)(((uint16_t)value * scale) / 255u);
}

static esp_err_t set_rgb_at_brightness(uint8_t index, uint8_t r, uint8_t g, uint8_t b,
                                       uint8_t scale, uint8_t brightness, bool ensure_visible)
{
    uint16_t adjusted = (uint16_t)scale * brightness;
    adjusted = ensure_visible ? (adjusted + 99u) / 100u : adjusted / 100u;
    if (ensure_visible && scale > 0 && adjusted == 0) {
        adjusted = 1;
    }
    if (adjusted > UINT8_MAX) {
        adjusted = UINT8_MAX;
    }
    return led_strip_set_pixel(s_strip, index, scale_u8(r, adjusted), scale_u8(g, adjusted),
                               scale_u8(b, adjusted));
}

static esp_err_t set_rgb(uint8_t index, uint8_t r, uint8_t g, uint8_t b, uint8_t scale)
{
    return set_rgb_at_brightness(index, r, g, b, scale, s_brightness, false);
}

static esp_err_t set_system_rgb(uint8_t index, uint8_t r, uint8_t g, uint8_t b, uint8_t scale)
{
    const uint8_t brightness = s_brightness == 0 ? LED_SYSTEM_MIN_BRIGHTNESS_PERCENT
                                                 : s_brightness;
    return set_rgb_at_brightness(index, r, g, b, scale, brightness, true);
}

static esp_err_t set_color(uint8_t index, const led_rgb_t *color, uint8_t level)
{
    return set_rgb(index, color->r, color->g, color->b, level);
}

static uint8_t lerp_u8(uint8_t from, uint8_t to, uint8_t mix)
{
    const uint16_t keep = (uint16_t)(255u - mix);
    return (uint8_t)(((uint16_t)from * keep + (uint16_t)to * mix + 127u) / 255u);
}

static led_rgb_t blend_color(const led_rgb_t *from, const led_rgb_t *to, uint8_t mix)
{
    return (led_rgb_t){
        .r = lerp_u8(from->r, to->r, mix),
        .g = lerp_u8(from->g, to->g, mix),
        .b = lerp_u8(from->b, to->b, mix),
    };
}

static uint8_t clamp_level(uint16_t level)
{
    return (uint8_t)(level > 255u ? 255u : level);
}

/* 0 -> 1 -> 2 -> 3 -> 4 -> 3 -> 2 -> 1, then repeat. */
static uint8_t path_index(uint8_t step)
{
    const uint8_t phase = step & 0x07;
    return phase <= 4 ? phase : (uint8_t)(8 - phase);
}

esp_err_t led_status_init(void)
{
    ESP_RETURN_ON_FALSE(board_power_peripherals_enabled(), ESP_ERR_INVALID_STATE, TAG,
                        "enable GPIO8 before LEDs");

    led_strip_config_t strip_config = {
        .strip_gpio_num = BOARD_GPIO_LED_DIN,
        .max_leds = BOARD_WS2812_COUNT,
        .led_model = LED_MODEL_WS2812,
        .flags.invert_out = false,
    };
    led_strip_rmt_config_t rmt_config = {
        .resolution_hz = 10 * 1000 * 1000,
        .flags.with_dma = false,
    };

    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_config, &rmt_config, &s_strip), TAG,
                        "led_strip_new_rmt_device failed");
    ESP_RETURN_ON_ERROR(led_strip_clear(s_strip), TAG, "clear failed");
    ESP_LOGI(TAG, "WS2812 ready (%d pixels, soft five-color flow)", BOARD_WS2812_COUNT);
    return ESP_OK;
}

esp_err_t led_status_set_solid_rgb(uint8_t r, uint8_t g, uint8_t b)
{
    ESP_RETURN_ON_FALSE(s_strip != NULL, ESP_ERR_INVALID_STATE, TAG, "not inited");
    for (int i = 0; i < BOARD_WS2812_COUNT; ++i) {
        ESP_RETURN_ON_ERROR(set_rgb((uint8_t)i, r, g, b, 255u), TAG, "set_pixel");
    }
    return led_strip_refresh(s_strip);
}

esp_err_t led_status_set_brightness(uint8_t percent)
{
    s_brightness = percent > 100u ? 100u : percent;
    return ESP_OK;
}

uint8_t led_status_get_brightness(void)
{
    return s_brightness;
}

esp_err_t led_status_clear(void)
{
    ESP_RETURN_ON_FALSE(s_strip != NULL, ESP_ERR_INVALID_STATE, TAG, "not inited");
    return led_strip_clear(s_strip);
}

void led_status_on_beat(uint8_t step, bool is_accent, int64_t now_us)
{
    s_step = step;
    s_accent = is_accent;
    s_last_beat_us = now_us;
}

void led_status_show_tempo(uint16_t bpm, int64_t now_us)
{
    s_preview_bpm = bpm;
    s_tempo_preview_until_us = now_us + 450000;
}

void led_status_show_variation(uint8_t variation, int64_t now_us)
{
    s_preview_variation = variation ? 1 : 0;
    s_variation_preview_until_us = now_us + 520000;
}

void led_status_show_setting(led_setting_type_t type, uint8_t percent, int64_t now_us)
{
    s_setting_type = type;
    s_setting_percent = percent > 100u ? 100u : percent;
    s_setting_active = true;
    s_setting_preview_until_us = now_us + 3000000LL;
}

void led_status_hide_setting(void)
{
    s_setting_active = false;
    s_setting_preview_until_us = 0;
}

void led_status_set_fill(bool active)
{
    s_fill_active = active;
}

esp_err_t led_status_update(int64_t now_us, uint16_t bpm, bool running)
{
    ESP_RETURN_ON_FALSE(s_strip != NULL, ESP_ERR_INVALID_STATE, TAG, "not inited");
    ESP_RETURN_ON_ERROR(led_strip_clear(s_strip), TAG, "clear");

    /* ---- Fill: warm/magenta alternating pulse, visible in stopped state too. ---- */
    if (s_fill_active) {
        const uint8_t phase = (uint8_t)((now_us / 70000) % 6);
        for (uint8_t i = 0; i < BOARD_WS2812_COUNT; ++i) {
            const bool hot = ((i + phase) & 1u) == 0;
            const led_rgb_t color = hot ? (led_rgb_t){255, 70, 18}
                                        : (led_rgb_t){220, 24, 145};
            ESP_RETURN_ON_ERROR(set_color(i, &color, hot ? 42u : 18u), TAG, "fill cue");
        }
        return led_strip_refresh(s_strip);
    }

    /* ---- A/B: directional hand-off cue after S7 or host selection. ---- */
    if (now_us < s_variation_preview_until_us) {
        const int64_t remaining = s_variation_preview_until_us - now_us;
        const uint8_t phase = (uint8_t)((520000 - remaining) / 90000);
        const uint8_t focus = s_preview_variation ? (uint8_t)(phase % BOARD_WS2812_COUNT)
                                                  : (uint8_t)(4u - phase % BOARD_WS2812_COUNT);
        const led_rgb_t cue = s_preview_variation ? (led_rgb_t){220, 35, 165}
                                                  : (led_rgb_t){0, 175, 165};
        for (uint8_t i = 0; i < BOARD_WS2812_COUNT; ++i) {
            ESP_RETURN_ON_ERROR(
                set_color(i, &cue, i == focus ? LED_CUE_LEVEL : LED_CUE_DIM_LEVEL),
                TAG, "variation cue");
        }
        return led_strip_refresh(s_strip);
    }

    /* ---- Quick Settings: five-pixel volume/brightness level meter. ---- */
    if (s_setting_active && now_us < s_setting_preview_until_us) {
        static const led_rgb_t volume_palette[BOARD_WS2812_COUNT] = {
            {0, 135, 255}, {35, 95, 255}, {105, 55, 255}, {180, 45, 225}, {225, 45, 180},
        };
        static const led_rgb_t brightness_palette[BOARD_WS2812_COUNT] = {
            {255, 72, 10}, {255, 125, 15}, {255, 175, 25}, {255, 220, 55}, {255, 245, 145},
        };
        const led_rgb_t *palette = s_setting_type == LED_SETTING_BRIGHTNESS
                                       ? brightness_palette
                                       : volume_palette;
        const uint8_t lit = s_setting_percent == 0
                                ? 0
                                : (uint8_t)((s_setting_percent + 19u) / 20u);
        for (uint8_t i = 0; i < BOARD_WS2812_COUNT; ++i) {
            uint8_t level = i < lit ? LED_SETTING_LEVEL : 0u;
            if (s_setting_percent == 0 && i == 0) {
                /* 0% 仍保留极低提示，同时不改变用户设置的零值。 */
                level = LED_SETTING_ZERO_LEVEL;
            }
            ESP_RETURN_ON_ERROR(
                set_system_rgb(i, palette[i].r, palette[i].g, palette[i].b, level), TAG,
                "setting led");
        }
        return led_strip_refresh(s_strip);
    }

    /* ---- BPM preview: speed controls how many colors are emphasized ---- */
    if (now_us < s_tempo_preview_until_us) {
        uint16_t norm = s_preview_bpm > 60u ? (uint16_t)(s_preview_bpm - 60u) : 0u;
        if (norm > 180u) norm = 180u;
        const uint8_t lit = (uint8_t)(1u + (norm * 4u) / 180u);  /* 1..5 LEDs */
        const uint8_t palette_size =
            (uint8_t)(sizeof(s_flow_palette) / sizeof(s_flow_palette[0]));
        const uint8_t offset = (uint8_t)((norm / 36u) % palette_size);
        for (uint8_t i = 0; i < BOARD_WS2812_COUNT; ++i) {
            const led_rgb_t *color = &s_flow_palette[(uint8_t)(i + offset) % palette_size];
            const uint8_t level = i < lit ? LED_TEMPO_LEVEL : LED_TEMPO_DIM_LEVEL;
            ESP_RETURN_ON_ERROR(set_color(i, color, level), TAG, "bpm led");
        }
        return led_strip_refresh(s_strip);
    }

    /* ---- Stopped: near-off cool blue — instrument is "ready", not dead ---- */
    if (!running) {
        for (int i = 0; i < BOARD_WS2812_COUNT; ++i) {
            /* hue 220 = cool blue, faint glow */
            const uint8_t value = s_brightness == 0
                                      ? 1u
                                      : (uint8_t)(((uint16_t)LED_IDLE_LEVEL * s_brightness) /
                                                   100u);
            ESP_RETURN_ON_ERROR(
                led_strip_set_pixel_hsv(s_strip, (uint32_t)i, 220u, 180u, value), TAG,
                "idle pixel");
        }
        return led_strip_refresh(s_strip);
    }

    /* ---- Running: five colors morph while a soft highlight travels ---- */
    const int64_t period_us = 60000000LL / (bpm < 60 ? 60 : bpm);
    int64_t elapsed = now_us - s_last_beat_us;
    if (elapsed < 0) elapsed = 0;
    if (elapsed > period_us) elapsed = period_us;

    const float phase = (float)elapsed / (float)period_us;

    /* Quadratic decay keeps the beat readable without a hard flash. */
    const float d = 1.0f - phase;
    const float decay = d * d;

    /* The highlight follows the existing 0->4->0 instrument path. */
    const uint8_t from = path_index(s_step);
    const uint8_t to   = path_index((uint8_t)(s_step + 1u));

    /* Smoothstep drives both spatial movement and color morphing. */
    const float transfer = phase * phase * (3.0f - 2.0f * phase);
    const uint8_t color_mix = (uint8_t)(transfer * 255.0f);

    const uint8_t palette_size =
        (uint8_t)(sizeof(s_flow_palette) / sizeof(s_flow_palette[0]));
    const uint8_t boost = s_accent ? LED_ACCENT_BOOST : LED_BEAT_BOOST;
    const uint8_t moving_level = (uint8_t)(LED_FLOW_LEVEL + (float)boost * decay);
    const uint8_t wash =
        s_accent ? (uint8_t)((float)LED_ACCENT_WASH * decay) : 0u;

    for (uint8_t i = 0; i < BOARD_WS2812_COUNT; ++i) {
        const led_rgb_t *current =
            &s_flow_palette[(uint8_t)(i + s_step) % palette_size];
        const led_rgb_t *next =
            &s_flow_palette[(uint8_t)(i + s_step + 1u) % palette_size];
        const led_rgb_t color = blend_color(current, next, color_mix);

        uint16_t level = (uint16_t)LED_BASE_LEVEL + wash;
        if (i == from) {
            level += (uint16_t)((float)moving_level * (1.0f - transfer));
        } else if (i == to) {
            level += (uint16_t)((float)moving_level * transfer);
        }
        ESP_RETURN_ON_ERROR(set_color(i, &color, clamp_level(level)), TAG, "flow pixel");
    }
    return led_strip_refresh(s_strip);
}
