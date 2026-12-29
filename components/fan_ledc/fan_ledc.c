#include "fan_ledc.h"

#include <stdbool.h>
#include <stddef.h>

#include "driver/ledc.h"
#include "soc/soc_caps.h"

#if !SOC_LEDC_SUPPORTED
#error "fan_ledc requires an SoC with LEDC support"
#endif

static bool s_initialized;
static uint8_t s_channel_count;

esp_err_t fan_ledc_init(const fan_ledc_config_t *config)
{
#if !CONFIG_FAN_LEDC_OUTPUT_ENABLE
    (void)config;
    return ESP_ERR_INVALID_STATE;
#else
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (config == NULL || config->channel_count != FAN_LEDC_CHANNELS) {
        return ESP_ERR_INVALID_ARG;
    }

    for (uint8_t channel = 0; channel < config->channel_count; ++channel) {
        const int gpio = config->gpio_num[channel];
        if (gpio < 0 || gpio > 48) {
            return ESP_ERR_INVALID_ARG;
        }
        for (uint8_t other = 0; other < channel; ++other) {
            if (gpio == config->gpio_num[other]) {
                return ESP_ERR_INVALID_ARG;
            }
        }
    }

    /*
     * ESP32-S3 has four LEDC timers and eight channels. V1 assigns one timer
     * and one channel to each fan so later motor-coil acoustic modes can alter
     * one carrier without disturbing the other three.
     */
    for (uint8_t channel = 0; channel < config->channel_count; ++channel) {
        const ledc_timer_config_t timer = {
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .timer_num = (ledc_timer_t)channel,
            .duty_resolution = LEDC_TIMER_10_BIT,
            .freq_hz = FAN_LEDC_PWM_FREQUENCY_HZ,
            .clk_cfg = LEDC_USE_APB_CLK
        };
        esp_err_t error = ledc_timer_config(&timer);
        if (error != ESP_OK) {
            return error;
        }
    }

    for (uint8_t channel = 0; channel < config->channel_count; ++channel) {
        const ledc_channel_config_t output = {
            .gpio_num = config->gpio_num[channel],
            .speed_mode = LEDC_LOW_SPEED_MODE,
            .channel = (ledc_channel_t)channel,
            .intr_type = LEDC_INTR_DISABLE,
            .timer_sel = (ledc_timer_t)channel,
            .duty = 0u,
            .hpoint = 0,
            .flags = {.output_invert = config->output_invert ? 1u : 0u}
        };
        esp_err_t error = ledc_channel_config(&output);
        if (error != ESP_OK) {
            return error;
        }
    }

    s_channel_count = config->channel_count;
    s_initialized = true;
    return ESP_OK;
#endif
}

esp_err_t fan_ledc_apply_duties(
    const uint16_t *duty_counts,
    uint8_t channel_count)
{
#if !CONFIG_FAN_LEDC_OUTPUT_ENABLE
    (void)duty_counts;
    (void)channel_count;
    return ESP_ERR_INVALID_STATE;
#else
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (duty_counts == NULL || channel_count != s_channel_count) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Validate all channels before updating any one of them. */
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        if (duty_counts[channel] > FAN_LEDC_DUTY_MAX) {
            return ESP_ERR_INVALID_ARG;
        }
    }

    /*
     * ledc_set_duty_and_update() needs the LEDC fade service, which this
     * driver does not install. The Core 1 control task is the only caller,
     * so the non-thread-safe set/update pair is sufficient.
     */
    for (uint8_t channel = 0; channel < channel_count; ++channel) {
        esp_err_t error = ledc_set_duty(
            LEDC_LOW_SPEED_MODE,
            (ledc_channel_t)channel,
            duty_counts[channel]);
        if (error == ESP_OK) {
            error = ledc_update_duty(
                LEDC_LOW_SPEED_MODE,
                (ledc_channel_t)channel);
        }
        if (error != ESP_OK) {
            return error;
        }
    }
    return ESP_OK;
#endif
}

esp_err_t fan_ledc_set_frequency(
    uint8_t channel,
    uint32_t frequency_hz)
{
#if !CONFIG_FAN_LEDC_OUTPUT_ENABLE
    (void)channel;
    (void)frequency_hz;
    return ESP_ERR_INVALID_STATE;
#else
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (channel >= s_channel_count ||
        frequency_hz < 60u ||
        frequency_hz > FAN_LEDC_PWM_FREQUENCY_HZ) {
        return ESP_ERR_INVALID_ARG;
    }
    /* ledc_set_freq() returns esp_err_t (ESP_OK == 0), not the applied
       frequency; an unreachable divider is reported as an error. */
    return ledc_set_freq(
        LEDC_LOW_SPEED_MODE,
        (ledc_timer_t)channel,
        frequency_hz);
#endif
}
