#ifndef FAN_MCPWM_H
#define FAN_MCPWM_H

#include <stdint.h>

#include "esp_err.h"
#include "fan_timing.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Initializes the optional local-hub MCPWM backend.
 *
 * Output generation is disabled by default. Enabling it requires a reviewed,
 * board-specific GPIO map, a measured fan PWM frequency, and a validated boot
 * duty profile in sdkconfig. This function does not configure fan power.
 */
esp_err_t fan_mcpwm_init(void);

/*
 * Stage and commit a complete 3- or 4-channel profile set.
 *
 * All timer phase reloads and comparator shadow values are synchronized by a
 * common GPIO sync edge. The profile period must match the configured period.
 * Duty remains a normalized control request, not an electrical safety limit.
 */
esp_err_t fan_mcpwm_apply(const fan_pwm_profile_t *profiles, uint8_t channel_count);

/* Duty-only update; each comparator commits on its timer's next zero event. */
esp_err_t fan_mcpwm_apply_duties(const uint16_t *duty_bp, uint8_t channel_count);

#ifdef __cplusplus
}
#endif

#endif
