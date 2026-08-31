#include "board_keys.h"

#include "board_pins.h"
#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_timer.h"

static const char *TAG = "board_keys";

static const int s_key_gpios[8] = {
    BOARD_GPIO_S1, BOARD_GPIO_S2, BOARD_GPIO_S3, BOARD_GPIO_S4,
    BOARD_GPIO_S5, BOARD_GPIO_S6, BOARD_GPIO_S7, BOARD_GPIO_S8,
};

static pcnt_unit_handle_t s_encoder_unit;
static int s_encoder_consumed_count;

/* 编码器按压与 S8 分别消抖，避免两个物理输入互相触发。 */
static bool s_enc_raw = false;
static bool s_enc_stable = false;
static bool s_enc_long_sent = false;
static int64_t s_enc_change_us = 0;
static int64_t s_enc_down_us = 0;

static bool s_s8_raw = false;
static bool s_s8_stable = false;
static int64_t s_s8_change_us = 0;

#define BUTTON_DEBOUNCE_US 25000LL
#define ENC_LONG_PRESS_US  800000LL

#define ENCODER_COUNTS_PER_DETENT 4

static esp_err_t encoder_pcnt_init(void)
{
    /*
     * Espressif's official EC11 PCNT topology: two channels perform 4X
     * quadrature decoding in hardware. One physical detent is exactly four
     * counts; partial/bouncing transitions never escape as product steps.
     */
    const pcnt_unit_config_t unit_config = {
        .high_limit = 32767,
        .low_limit = -32768,
    };
    ESP_RETURN_ON_ERROR(pcnt_new_unit(&unit_config, &s_encoder_unit), TAG, "pcnt unit");

    const pcnt_glitch_filter_config_t filter_config = {
        .max_glitch_ns = 1000,
    };
    ESP_RETURN_ON_ERROR(pcnt_unit_set_glitch_filter(s_encoder_unit, &filter_config), TAG,
                        "pcnt filter");

    const pcnt_chan_config_t channel_a_config = {
        .edge_gpio_num = BOARD_GPIO_ENC_A,
        .level_gpio_num = BOARD_GPIO_ENC_B,
    };
    const pcnt_chan_config_t channel_b_config = {
        .edge_gpio_num = BOARD_GPIO_ENC_B,
        .level_gpio_num = BOARD_GPIO_ENC_A,
    };
    pcnt_channel_handle_t channel_a = NULL;
    pcnt_channel_handle_t channel_b = NULL;
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_encoder_unit, &channel_a_config, &channel_a), TAG,
                        "pcnt channel A");
    ESP_RETURN_ON_ERROR(pcnt_new_channel(s_encoder_unit, &channel_b_config, &channel_b), TAG,
                        "pcnt channel B");

    ESP_RETURN_ON_ERROR(
        pcnt_channel_set_edge_action(channel_a, PCNT_CHANNEL_EDGE_ACTION_DECREASE,
                                     PCNT_CHANNEL_EDGE_ACTION_INCREASE),
        TAG, "pcnt A edge");
    ESP_RETURN_ON_ERROR(
        pcnt_channel_set_level_action(channel_a, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                      PCNT_CHANNEL_LEVEL_ACTION_INVERSE),
        TAG, "pcnt A level");
    ESP_RETURN_ON_ERROR(
        pcnt_channel_set_edge_action(channel_b, PCNT_CHANNEL_EDGE_ACTION_INCREASE,
                                     PCNT_CHANNEL_EDGE_ACTION_DECREASE),
        TAG, "pcnt B edge");
    ESP_RETURN_ON_ERROR(
        pcnt_channel_set_level_action(channel_b, PCNT_CHANNEL_LEVEL_ACTION_KEEP,
                                      PCNT_CHANNEL_LEVEL_ACTION_INVERSE),
        TAG, "pcnt B level");

    ESP_RETURN_ON_ERROR(pcnt_unit_enable(s_encoder_unit), TAG, "pcnt enable");
    ESP_RETURN_ON_ERROR(pcnt_unit_clear_count(s_encoder_unit), TAG, "pcnt clear");
    ESP_RETURN_ON_ERROR(pcnt_unit_start(s_encoder_unit), TAG, "pcnt start");
    s_encoder_consumed_count = 0;
    return ESP_OK;
}

esp_err_t board_keys_init(void)
{
    uint64_t mask = 0;
    for (int i = 0; i < 8; ++i) {
        mask |= 1ULL << s_key_gpios[i];
    }
    mask |= 1ULL << BOARD_GPIO_ENC_A;
    mask |= 1ULL << BOARD_GPIO_ENC_B;
    mask |= 1ULL << BOARD_GPIO_ENC_PRESS;

    gpio_config_t cfg = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&cfg), TAG, "gpio_config failed");

    ESP_RETURN_ON_ERROR(encoder_pcnt_init(), TAG, "encoder PCNT init");
    const int64_t now = esp_timer_get_time();
    s_enc_raw = false;
    s_enc_stable = false;
    s_enc_long_sent = false;
    s_enc_change_us = now;
    s_enc_down_us = 0;
    s_s8_raw = false;
    s_s8_stable = false;
    s_s8_change_us = now;
    ESP_LOGI(TAG, "keys + encoder ready");
    return ESP_OK;
}

esp_err_t board_keys_poll(board_input_snapshot_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    for (int i = 0; i < 8; ++i) {
        out->s[i] = gpio_get_level(s_key_gpios[i]) == 0;
    }

    const int64_t now = esp_timer_get_time();

    out->enc_down = s_enc_stable;
    out->enc_short_press = false;
    out->enc_long_press = false;
    out->s8_press = false;

    const bool enc_raw = gpio_get_level(BOARD_GPIO_ENC_PRESS) == 0;
    if (enc_raw != s_enc_raw) {
        s_enc_raw = enc_raw;
        s_enc_change_us = now;
    } else if ((now - s_enc_change_us) >= BUTTON_DEBOUNCE_US && enc_raw != s_enc_stable) {
        s_enc_stable = enc_raw;
        if (s_enc_stable) {
            s_enc_down_us = now;
            s_enc_long_sent = false;
        } else if (!s_enc_long_sent) {
            /* 短按在稳定释放时上报，长按释放不再产生短按。 */
            out->enc_short_press = true;
        }
    }

    if (s_enc_stable && !s_enc_long_sent && (now - s_enc_down_us) >= ENC_LONG_PRESS_US) {
        s_enc_long_sent = true;
        out->enc_long_press = true;
    }
    out->enc_down = s_enc_stable;

    /* S8 保持独立的稳定按下沿事件。 */
    const bool s8_raw = out->s[7];
    if (s8_raw != s_s8_raw) {
        s_s8_raw = s8_raw;
        s_s8_change_us = now;
    } else if ((now - s_s8_change_us) >= BUTTON_DEBOUNCE_US && s8_raw != s_s8_stable) {
        s_s8_stable = s8_raw;
        if (s_s8_stable) {
            out->s8_press = true;
        }
    }

    out->enc_delta = 0;

    int raw_count = 0;
    ESP_RETURN_ON_ERROR(pcnt_unit_get_count(s_encoder_unit, &raw_count), TAG, "pcnt read");
    const int pending_counts = raw_count - s_encoder_consumed_count;
    const int detents = pending_counts / ENCODER_COUNTS_PER_DETENT;
    if (s_enc_stable || s_enc_raw) {
        /* 编码器按住期间消费旋转量，释放后不回放这段移动。 */
        s_encoder_consumed_count = raw_count;
    } else if (detents != 0) {
        int bounded = detents;
        if (bounded > INT8_MAX) {
            bounded = INT8_MAX;
        } else if (bounded < INT8_MIN) {
            bounded = INT8_MIN;
        }
        out->enc_delta = (int8_t)bounded;
        s_encoder_consumed_count += bounded * ENCODER_COUNTS_PER_DETENT;
    }
    return ESP_OK;
}
