#include "fan_tach.h"
#include "fan_tach_count.h"

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/pulse_cnt.h"
#include "esp_attr.h"
#include "esp_intr_alloc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/queue.h"
#include "soc/soc_caps.h"

#if !SOC_PCNT_SUPPORTED
#error "fan_tach requires an SoC with PCNT support"
#endif

static QueueHandle_t s_edge_queue;
static pcnt_unit_handle_t s_units[FAN_TACH_MAX_CHANNELS];
static pcnt_channel_handle_t s_channels[FAN_TACH_MAX_CHANNELS];
static uint32_t s_edge_indices[FAN_TACH_MAX_CHANNELS];
static int32_t s_last_counts[FAN_TACH_MAX_CHANNELS];
static uint64_t s_last_edge_us[FAN_TACH_MAX_CHANNELS];
static bool s_have_last_edge[FAN_TACH_MAX_CHANNELS];
static uint32_t s_minimum_edge_interval_us;
static portMUX_TYPE s_edge_mux = portMUX_INITIALIZER_UNLOCKED;
static uint8_t s_channel_count;
static bool s_initialized;

static void IRAM_ATTR tach_falling_edge_isr(void *context)
{
    const uint8_t channel = (uint8_t)(uintptr_t)context;
    if (channel >= FAN_TACH_MAX_CHANNELS || s_edge_queue == NULL) {
        return;
    }

    const uint64_t now_us = (uint64_t)esp_timer_get_time();
    fan_tach_edge_t edge;
    BaseType_t higher_priority_task_woken = pdFALSE;

    portENTER_CRITICAL_ISR(&s_edge_mux);
    if (s_have_last_edge[channel] &&
        now_us - s_last_edge_us[channel] < s_minimum_edge_interval_us) {
        portEXIT_CRITICAL_ISR(&s_edge_mux);
        return;
    }
    s_have_last_edge[channel] = true;
    s_last_edge_us[channel] = now_us;
    edge.edge_index = ++s_edge_indices[channel];
    portEXIT_CRITICAL_ISR(&s_edge_mux);

    edge.channel = channel;
    edge.timestamp_us = now_us;

    /* Advance the sequence even if the queue is full; the next record's
       edge_index delta accounts for the missing timestamp records. */
    (void)xQueueSendFromISR(
        s_edge_queue,
        &edge,
        &higher_priority_task_woken);

    if (higher_priority_task_woken == pdTRUE) {
        portYIELD_FROM_ISR();
    }
}

esp_err_t fan_tach_init(const fan_tach_config_t *config)
{
    if (s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (config == NULL ||
        config->channel_count != FAN_TACH_MAX_CHANNELS ||
        config->queue_depth == 0u ||
        config->glitch_filter_ns == 0u ||
        config->minimum_edge_interval_us == 0u) {
        return ESP_ERR_INVALID_ARG;
    }
    if (SOC_PCNT_UNITS_PER_GROUP < FAN_TACH_MAX_CHANNELS) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    uint64_t pin_mask = 0u;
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
        pin_mask |= (UINT64_C(1) << gpio);
    }

    s_edge_queue = xQueueCreate(
        config->queue_depth,
        sizeof(fan_tach_edge_t));
    if (s_edge_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }

    const gpio_config_t gpio_configure = {
        .pin_bit_mask = pin_mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_NEGEDGE
    };
    esp_err_t error = gpio_config(&gpio_configure);
    if (error != ESP_OK) {
        return error;
    }

    for (uint8_t channel = 0; channel < config->channel_count; ++channel) {
        const pcnt_unit_config_t unit_config = {
            .low_limit = -1,
            .high_limit = FAN_TACH_PCNT_HIGH_LIMIT,
            .intr_priority = 0,
            .flags = {.accum_count = 0}
        };
        error = pcnt_new_unit(
            &unit_config,
            &s_units[channel]);
        if (error != ESP_OK) {
            return error;
        }

        const pcnt_glitch_filter_config_t filter = {
            .max_glitch_ns = config->glitch_filter_ns
        };
        error = pcnt_unit_set_glitch_filter(
            s_units[channel],
            &filter);
        if (error != ESP_OK) {
            return error;
        }

        const pcnt_chan_config_t channel_config = {
            .edge_gpio_num = config->gpio_num[channel],
            .level_gpio_num = -1
        };
        error = pcnt_new_channel(
            s_units[channel],
            &channel_config,
            &s_channels[channel]);
        if (error != ESP_OK) {
            return error;
        }

        error = pcnt_channel_set_edge_action(
            s_channels[channel],
            PCNT_CHANNEL_EDGE_ACTION_HOLD,
            PCNT_CHANNEL_EDGE_ACTION_INCREASE);
        if (error != ESP_OK) {
            return error;
        }

        error = pcnt_unit_enable(s_units[channel]);
        if (error != ESP_OK) {
            return error;
        }
        error = pcnt_unit_clear_count(s_units[channel]);
        if (error != ESP_OK) {
            return error;
        }
        error = pcnt_unit_start(s_units[channel]);
        if (error != ESP_OK) {
            return error;
        }
    }

    s_minimum_edge_interval_us = config->minimum_edge_interval_us;

    /*
     * Install from the Core 1 task so the GPIO interrupt service is allocated
     * to the real-time core, not app_main/Core 0. Level 3 and IRAM keep the
     * edge timestamp path short and independent of normal flash execution.
     */
    error = gpio_install_isr_service(
        ESP_INTR_FLAG_IRAM | ESP_INTR_FLAG_LEVEL3);
    if (error != ESP_OK) {
        return error;
    }

    for (uint8_t channel = 0; channel < config->channel_count; ++channel) {
        error = gpio_isr_handler_add(
            config->gpio_num[channel],
            tach_falling_edge_isr,
            (void *)(uintptr_t)channel);
        if (error != ESP_OK) {
            return error;
        }
    }

    s_channel_count = config->channel_count;
    s_initialized = true;
    return ESP_OK;
}

bool fan_tach_read_edge(fan_tach_edge_t *edge)
{
    return s_initialized &&
        edge != NULL &&
        xQueueReceive(s_edge_queue, edge, 0) == pdTRUE;
}

esp_err_t fan_tach_read_counts(
    int32_t counts[FAN_TACH_MAX_CHANNELS])
{
    if (!s_initialized) {
        return ESP_ERR_INVALID_STATE;
    }
    if (counts == NULL) {
        return ESP_ERR_INVALID_ARG;
    }

    for (uint8_t channel = 0; channel < s_channel_count; ++channel) {
        int count = 0;
        esp_err_t error =
            pcnt_unit_get_count(s_units[channel], &count);
        if (error != ESP_OK) {
            return error;
        }
        /* Never clear the counter here: pulses arriving between a read and a
           clear would be lost. Report the change since the previous read;
           the hardware counter wraps to zero at its high limit. */
        counts[channel] = fan_tach_count_delta(
            (int32_t)count, s_last_counts[channel], FAN_TACH_PCNT_HIGH_LIMIT);
        s_last_counts[channel] = (int32_t)count;
    }
    return ESP_OK;
}
