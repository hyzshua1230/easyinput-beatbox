#include "board_battery.h"

#include "board_pins.h"
#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stddef.h>

static const char *TAG = "board_battery";

#define BATTERY_SAMPLE_INTERVAL_US 10000000LL
#define BATTERY_SAMPLE_COUNT       16

static adc_oneshot_unit_handle_t s_adc;
static adc_cali_handle_t s_cali;
static adc_channel_t s_channel;
static board_battery_status_t s_status;
static int64_t s_last_sample_us = -BATTERY_SAMPLE_INTERVAL_US;

static uint8_t estimate_percent(uint16_t millivolts)
{
    static const struct {
        uint16_t millivolts;
        uint8_t percent;
    } curve[] = {
        {3300, 0}, {3500, 5}, {3600, 15}, {3700, 30}, {3800, 50},
        {3900, 65}, {4000, 80}, {4100, 90}, {4200, 100},
    };

    if (millivolts <= curve[0].millivolts) {
        return curve[0].percent;
    }
    const size_t count = sizeof(curve) / sizeof(curve[0]);
    if (millivolts >= curve[count - 1].millivolts) {
        return curve[count - 1].percent;
    }
    for (size_t i = 1; i < count; ++i) {
        if (millivolts <= curve[i].millivolts) {
            const uint16_t span_mv = curve[i].millivolts - curve[i - 1].millivolts;
            const uint16_t offset_mv = millivolts - curve[i - 1].millivolts;
            const uint16_t span_pct = curve[i].percent - curve[i - 1].percent;
            return (uint8_t)(curve[i - 1].percent +
                             ((uint32_t)offset_mv * span_pct + span_mv / 2u) / span_mv);
        }
    }
    return 0;
}

esp_err_t board_battery_init(void)
{
    gpio_config_t enable = {
        .pin_bit_mask = 1ULL << BOARD_GPIO_SEN_EN,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&enable), TAG, "SEN_EN config");
    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_GPIO_SEN_EN, 0), TAG, "SEN_EN low");

    gpio_config_t inputs = {
        .pin_bit_mask = (1ULL << BOARD_GPIO_SEN_VIN) | (1ULL << BOARD_GPIO_SEN_CHRG),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_RETURN_ON_ERROR(gpio_config(&inputs), TAG, "power status inputs");

    adc_unit_t unit = ADC_UNIT_1;
    ESP_RETURN_ON_ERROR(adc_oneshot_io_to_channel(BOARD_GPIO_SEN_VBAT, &unit, &s_channel), TAG,
                        "VBAT ADC mapping");
    ESP_RETURN_ON_FALSE(unit == ADC_UNIT_1, ESP_ERR_INVALID_STATE, TAG, "VBAT not on ADC1");

    const adc_oneshot_unit_init_cfg_t unit_config = {
        .unit_id = ADC_UNIT_1,
        .clk_src = ADC_RTC_CLK_SRC_DEFAULT,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_new_unit(&unit_config, &s_adc), TAG, "ADC unit");

    const adc_oneshot_chan_cfg_t channel_config = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_RETURN_ON_ERROR(adc_oneshot_config_channel(s_adc, s_channel, &channel_config), TAG,
                        "VBAT channel");

#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    const adc_cali_curve_fitting_config_t cali_config = {
        .unit_id = ADC_UNIT_1,
        .chan = s_channel,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    const esp_err_t cali_error = adc_cali_create_scheme_curve_fitting(&cali_config, &s_cali);
    if (cali_error != ESP_OK) {
        ESP_LOGW(TAG, "ADC calibration unavailable: %s", esp_err_to_name(cali_error));
        s_cali = NULL;
    }
#endif

    s_status = (board_battery_status_t){0};
    s_last_sample_us = -BATTERY_SAMPLE_INTERVAL_US;
    ESP_LOGI(TAG, "battery telemetry ready");
    return ESP_OK;
}

esp_err_t board_battery_poll(int64_t now_us)
{
    s_status.external_power = gpio_get_level(BOARD_GPIO_SEN_VIN) == 0;
    s_status.charging =
        s_status.external_power && gpio_get_level(BOARD_GPIO_SEN_CHRG) != 0;

    if (now_us - s_last_sample_us < BATTERY_SAMPLE_INTERVAL_US) {
        return ESP_OK;
    }
    s_last_sample_us = now_us;

    if (s_adc == NULL || s_cali == NULL) {
        s_status.valid = false;
        return ESP_OK;
    }

    ESP_RETURN_ON_ERROR(gpio_set_level(BOARD_GPIO_SEN_EN, 1), TAG, "SEN_EN high");
    /* Project-qualified settling choice; not a board-wide electrical minimum. */
    vTaskDelay(pdMS_TO_TICKS(BOARD_BATTERY_SETTLE_MS));

    int64_t raw_sum = 0;
    esp_err_t read_error = ESP_OK;
    for (int i = 0; i < BATTERY_SAMPLE_COUNT; ++i) {
        int raw = 0;
        read_error = adc_oneshot_read(s_adc, s_channel, &raw);
        if (read_error != ESP_OK) {
            break;
        }
        raw_sum += raw;
    }
    const esp_err_t disable_error = gpio_set_level(BOARD_GPIO_SEN_EN, 0);
    if (read_error != ESP_OK) {
        s_status.valid = false;
        return read_error;
    }
    ESP_RETURN_ON_ERROR(disable_error, TAG, "SEN_EN low");

    const int average_raw = (int)(raw_sum / BATTERY_SAMPLE_COUNT);
    int divider_mv = 0;
    const esp_err_t calibration_error =
        adc_cali_raw_to_voltage(s_cali, average_raw, &divider_mv);
    if (calibration_error != ESP_OK) {
        s_status.valid = false;
        return calibration_error;
    }

    /* Board divider is approximately VBAT/2; final ratio is qualified on hardware. */
    const int battery_mv = divider_mv * 2;
    if (battery_mv < 2500 || battery_mv > 5000) {
        s_status.valid = false;
        return ESP_OK;
    }
    s_status.valid = true;
    s_status.millivolts = (uint16_t)battery_mv;
    s_status.percent = estimate_percent(s_status.millivolts);
    return ESP_OK;
}

void board_battery_get_status(board_battery_status_t *out)
{
    if (out != NULL) {
        *out = s_status;
    }
}
