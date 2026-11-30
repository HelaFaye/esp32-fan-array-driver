#ifndef FAN_LEDC_H
#define FAN_LEDC_H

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

/* Configure one independent LEDC low-speed timer/channel per fan. */
esp_err_t fan_ledc_init(const fan_ledc_config_t *config);

/* Apply 10-bit duties; each output updates on its next PWM cycle. */
esp_err_t fan_ledc_apply_duties(
    const uint16_t *duty_counts,
    uint8_t channel_count);

/* Change one fan's independent carrier frequency for later acoustic modes. */
esp_err_t fan_ledc_set_frequency(uint8_t channel, uint32_t frequency_hz);

#ifdef __cplusplus
}
#endif

#endif
