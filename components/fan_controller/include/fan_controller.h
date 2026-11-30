#ifndef FAN_CONTROLLER_H
#define FAN_CONTROLLER_H
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FAN_CONTROLLER_DUTY_MAX_BP 10000u
#define FAN_CONTROLLER_HW_DUTY_MAX_BP 9999u
typedef enum { FAN_CONTROLLER_OFF=0,FAN_CONTROLLER_STARTING,FAN_CONTROLLER_RUNNING,FAN_CONTROLLER_RECOVERING,FAN_CONTROLLER_TACH_TIMEOUT,FAN_CONTROLLER_WATCHDOG } fan_controller_status_t;
typedef struct {
 uint32_t target_rpm,maximum_rpm,minimum_stable_rpm,tach_pulses_per_revolution;
 uint16_t startup_duty_bp,minimum_running_duty_bp,feed_forward_duty_bp,fail_safe_duty_bp;
 uint32_t kp_duty_bp_per_full_scale_error,ki_duty_bp_per_full_scale_error_s;
 uint16_t integral_limit_bp;
 uint64_t startup_delay_us,startup_hold_us,startup_timeout_us,tach_timeout_us,watchdog_timeout_us,recovery_hold_us,update_interval_us;
 uint32_t maximum_duty_slew_bp_per_s;
} fan_controller_config_t;
typedef struct {
 fan_controller_config_t config;fan_controller_status_t status;
 uint32_t measured_rpm;bool measured_rpm_valid;uint16_t commanded_duty_bp;int32_t integral_duty_bp;bool output_saturated;
 uint64_t activation_time_us,last_step_time_us,last_tach_time_us,spinup_detected_time_us,recovery_started_time_us;
 uint32_t last_edge_index;bool have_tach_baseline,have_spinup_detection,watchdog_latched;
 uint64_t slew_remainder;uint32_t accepted_tach_intervals,rejected_tach_edges;
} fan_controller_t;
typedef struct {
 fan_controller_status_t status;uint32_t target_rpm,measured_rpm;bool measured_rpm_valid;int32_t rpm_error;
 uint16_t commanded_duty_bp;int32_t integral_duty_bp;bool output_saturated;uint64_t last_tach_time_us;
} fan_controller_output_t;
int fan_controller_validate_config(const fan_controller_config_t *config);
int fan_controller_init(fan_controller_t *controller,const fan_controller_config_t *config,uint64_t initial_time_us);
int fan_controller_observe_tach_edge(fan_controller_t *controller,uint32_t edge_index,uint64_t observed_time_us);
int fan_controller_step(fan_controller_t *controller,uint64_t now_us,fan_controller_output_t *output);
int fan_controller_set_target(fan_controller_t *controller,uint32_t target_rpm,uint64_t now_us);
#ifdef __cplusplus
}
#endif
#endif
