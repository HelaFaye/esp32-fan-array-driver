#include <stdint.h>

#include "esp_err.h"
#include "esp_log.h"
#include "fan_mcpwm.h"
#include "fan_timing.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "fan_hub";

void app_main(void)
{
    ESP_LOGI(TAG, "FAN_HUB_BOOT target=esp32s3 channels=%u", FAN_HUB_MAX_CHANNELS);

    for (uint8_t channel = 0u; channel < FAN_HUB_MAX_CHANNELS; ++channel) {
        uint16_t phase = 0u;
        if (fan_phase_stagger(FAN_HUB_MAX_CHANNELS, channel, 0u, &phase) != 0) {
            ESP_LOGE(TAG, "phase plan initialization failed channel=%u", (unsigned)channel);
            return;
        }
        ESP_LOGI(TAG, "FAN_PHASE_PLAN channel=%u phase_q16=0x%04x",
                 (unsigned)channel, (unsigned)phase);
    }

    const esp_err_t pwm_err = fan_mcpwm_init();
    if (pwm_err != ESP_OK) {
        ESP_LOGE(TAG, "FAN_MCPWM_INIT_FAILED code=%s", esp_err_to_name(pwm_err));
        return;
    }

#if CONFIG_FAN_PWM_OUTPUT_ENABLE
    ESP_LOGW(TAG,
             "FAN_HUB_READY channels=%u outputs=enabled frequency_hz=%d",
             (unsigned)CONFIG_FAN_PWM_CHANNEL_COUNT,
             CONFIG_FAN_PWM_FREQUENCY_HZ);
#else
    ESP_LOGW(TAG,
             "FAN_HUB_READY channels=%u outputs=disabled reason=hardware-profile-pending",
             FAN_HUB_MAX_CHANNELS);
#endif

    while (true) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
