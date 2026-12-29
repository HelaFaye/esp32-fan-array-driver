#ifndef FAN_CONTROLLER_H
#define FAN_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FAN_CONTROLLER_DUTY_MAX_BP 10000u
#define FAN_CONTROLLER_HW_DUTY_MAX_BP 9999u

typedef enum {
    FAN_CONTROLLER_OFF = 0,
    FAN_CONTROLLER_STARTING,
    FAN_CONTROLLER_RUNNING,
    FAN_CONTROLLER_RECOVERING,
    FAN_CONTROLLER_TACH_TIMEOUT,
    FAN_CONTROLLER_WATCHDOG
} fan_controller_status_t;

typedef struct {
    uint32_t target_rpm;
    uint32_t maximum_rpm;
    uint32_t minimum_stable_rpm;
    uint32_t tach_pulses_per_revolution;

    uint16_t startup_duty_bp;
    uint16_t minimum_running_duty_bp;
    uint16_t feed_forward_duty_bp;
    uint16_t fail_safe_duty_bp;

    /* PI gains use normalized RPM error, Q0.16 fixed-point arithmetic. */
    uint32_t kp_duty_bp_per_full_scale_error;
    uint32_t ki_duty_bp_per_full_scale_error_s;
    uint16_t integral_limit_bp;

    /* Optional mechanical phase loop. Gain is Q16 RPM correction per us. */
    uint8_t blade_count;
    uint16_t target_phase_deg_x10;
    uint32_t phase_speed_gate_rpm;
    uint32_t phase_kp_q16_rpm_per_us;

    uint64_t startup_delay_us;
    uint64_t startup_hold_us;
    uint64_t startup_timeout_us;
    uint64_t tach_timeout_us;
    uint64_t watchdog_timeout_us;
    uint64_t recovery_hold_us;
    uint64_t update_interval_us;
    uint32_t maximum_duty_slew_bp_per_s;

    /* Optional automatic recovery from a latched controller watchdog. After
     * the step has run on schedule (no update gap above watchdog_timeout_us)
     * for watchdog_recovery_hold_us, the latch clears and startup restarts,
     * at most watchdog_max_auto_recoveries times per controller init. Both
     * zero keeps the latch until a local clear or reset; set both or neither. */
    uint64_t watchdog_recovery_hold_us;
    uint32_t watchdog_max_auto_recoveries;
} fan_controller_config_t;

typedef struct {
    fan_controller_config_t config;
    fan_controller_status_t status;

    uint32_t measured_rpm;
    bool measured_rpm_valid;
    uint16_t commanded_duty_bp;
    int32_t integral_duty_bp;
    bool output_saturated;

    int32_t phase_error_us;
    bool phase_error_valid;

    uint64_t activation_time_us;
    uint64_t last_step_time_us;
    uint64_t last_tach_time_us;
    uint64_t spinup_detected_time_us;
    uint64_t recovery_started_time_us;
    uint32_t last_edge_index;
    bool have_tach_baseline;
    bool have_spinup_detection;
    uint32_t stable_tach_intervals;
    bool watchdog_latched;
    uint64_t watchdog_on_time_since_us;
    uint32_t watchdog_auto_recoveries;
    uint64_t slew_remainder;
    /* Integral increment carried between steps, in units of
     * 1 / (Q16_ONE * US_PER_SECOND) bp, so increments under 1 bp per step
     * (a 1 ms loop) accumulate instead of truncating to zero. */
    int64_t integral_remainder;
    uint32_t accepted_tach_intervals;
    uint32_t rejected_tach_edges;
} fan_controller_t;

typedef struct {
    fan_controller_status_t status;
    uint32_t target_rpm;
    uint32_t measured_rpm;
    bool measured_rpm_valid;
    int32_t rpm_error;
    uint16_t commanded_duty_bp;
    int32_t integral_duty_bp;
    bool output_saturated;
    int32_t phase_error_us;
    bool phase_error_valid;
    uint64_t last_tach_time_us;
} fan_controller_output_t;

int fan_controller_validate_config(const fan_controller_config_t *config);
int fan_controller_init(
    fan_controller_t *controller,
    const fan_controller_config_t *config,
    uint64_t initial_time_us);
int fan_controller_observe_tach_edge(
    fan_controller_t *controller,
    uint32_t edge_index,
    uint64_t observed_time_us);
int fan_controller_step(
    fan_controller_t *controller,
    uint64_t now_us,
    fan_controller_output_t *output);
int fan_controller_set_target(
    fan_controller_t *controller,
    uint32_t target_rpm,
    uint64_t now_us);
/* Local-only recovery from a latched controller watchdog. Returns 1 when a
 * latch was cleared and the startup sequence restarted, 0 when no latch was
 * set, and -1 on invalid input. Remote command paths must not call this. */
int fan_controller_clear_watchdog(
    fan_controller_t *controller,
    uint64_t now_us);

#ifdef __cplusplus
}
#endif

#endif
