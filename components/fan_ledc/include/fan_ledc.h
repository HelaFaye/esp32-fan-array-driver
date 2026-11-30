#ifndef FAN_LEDC_H
#define FAN_LEDC_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FAN_LEDC_CHANNELS 4u
#define FAN_LEDC_PWM_FREQUENCY_HZ 25000u
#define FAN_LEDC_DUTY_BITS 10u
#define FAN_LEDC_DUTY_MAX 1023u

typedef struct {
    uint8_t channel_count;
    int gpio_num[FAN_LEDC_CHANNELS];
    bool output_invert;
} fan_ledc_config_t;

/* One independent LEDC low-speed timer/channel per fan. */
esp_err_t fan_ledc_init(const fan_ledc_config_t *config);

/* Duty values are 10-bit counts; each channel updates on its next PWM cycle. */
esp_err_t fan_ledc_apply_duties(
    const uint16_t *duty_counts,
    uint8_t channel_count);

/* Separate per-fan carrier frequency for future motor-coil acoustic modes. */
esp_err_t fan_ledc_set_frequency(uint8_t channel, uint32_t frequency_hz);

#ifdef __cplusplus
}
#endif
#endif
