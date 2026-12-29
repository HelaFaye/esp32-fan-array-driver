#include "fan_controller.h"

#include <limits.h>
#include <string.h>

#define Q16_ONE INT64_C(65536)
#define US_PER_SECOND UINT64_C(1000000)
#define US_PER_MINUTE UINT64_C(60000000)

/* Elapsed time that saturates at zero. Tach timestamps come from an ISR and
   can be newer than the now_us a caller samples before draining its queue;
   plain unsigned subtraction would wrap and fake an enormous age. */
static uint64_t elapsed_since(uint64_t now_us, uint64_t then_us)
{
    return now_us > then_us ? now_us - then_us : 0u;
}

static bool duty_ok(uint16_t duty)
{
    return duty > 0u && duty <= FAN_CONTROLLER_HW_DUTY_MAX_BP;
}

int fan_controller_validate_config(const fan_controller_config_t *config)
{
    if (config == NULL ||
        config->maximum_rpm == 0u ||
        config->minimum_stable_rpm == 0u ||
        config->minimum_stable_rpm > config->maximum_rpm ||
        (config->target_rpm != 0u &&
         config->target_rpm < config->minimum_stable_rpm) ||
        config->target_rpm > config->maximum_rpm ||
        config->tach_pulses_per_revolution == 0u) {
        return -1;
    }

    if (!duty_ok(config->startup_duty_bp) ||
        !duty_ok(config->minimum_running_duty_bp) ||
        !duty_ok(config->feed_forward_duty_bp) ||
        !duty_ok(config->fail_safe_duty_bp) ||
        config->startup_duty_bp < config->minimum_running_duty_bp ||
        config->feed_forward_duty_bp < config->minimum_running_duty_bp ||
        config->fail_safe_duty_bp < config->minimum_running_duty_bp) {
        return -1;
    }

    if (config->kp_duty_bp_per_full_scale_error == 0u &&
        config->ki_duty_bp_per_full_scale_error_s == 0u) {
        return -1;
    }

    if (config->startup_timeout_us == 0u ||
        config->tach_timeout_us == 0u ||
        config->update_interval_us == 0u ||
        config->watchdog_timeout_us <= config->update_interval_us ||
        config->startup_timeout_us < config->startup_hold_us ||
        config->integral_limit_bp > INT16_MAX ||
        config->maximum_duty_slew_bp_per_s == 0u ||
        (config->watchdog_recovery_hold_us == 0u) !=
            (config->watchdog_max_auto_recoveries == 0u)) {
        return -1;
    }

    const uint64_t minimum_tach_interval_us =
        (US_PER_MINUTE /
         ((uint64_t)config->minimum_stable_rpm *
          config->tach_pulses_per_revolution));
    if (config->tach_timeout_us <= minimum_tach_interval_us) {
        return -1;
    }

    if (config->blade_count == 0u) {
        if (config->target_phase_deg_x10 != 0u ||
            config->phase_kp_q16_rpm_per_us != 0u) {
            return -1;
        }
    } else {
        if (config->blade_count < 2u ||
            config->target_phase_deg_x10 >
                (uint16_t)(1800u / config->blade_count)) {
            return -1;
        }
        if (config->phase_kp_q16_rpm_per_us != 0u &&
            config->phase_speed_gate_rpm == 0u) {
            return -1;
        }
    }

    /* Reject gains whose worst-case fixed-point products in run_pi() would
       overflow. run_pi() clamps the speed error to one full scale (Q16_ONE),
       adds at most the phase term, and runs only for steps no longer than
       watchdog_timeout_us. The phase error is at most half a tach period at
       the lowest allowed target (minimum_stable_rpm). */
    const uint64_t max_phase_error_us =
        (US_PER_MINUTE /
         ((uint64_t)config->minimum_stable_rpm *
          config->tach_pulses_per_revolution)) / 2u;
    const uint64_t max_error_q16 =
        (uint64_t)Q16_ONE +
        ((uint64_t)config->phase_kp_q16_rpm_per_us * max_phase_error_us) /
            config->maximum_rpm;
    if ((config->kp_duty_bp_per_full_scale_error != 0u &&
         max_error_q16 > (uint64_t)INT64_MAX / config->kp_duty_bp_per_full_scale_error) ||
        (config->ki_duty_bp_per_full_scale_error_s != 0u &&
         (max_error_q16 > (uint64_t)INT64_MAX / config->ki_duty_bp_per_full_scale_error_s ||
          (uint64_t)config->ki_duty_bp_per_full_scale_error_s * max_error_q16 >
              (uint64_t)INT64_MAX / config->watchdog_timeout_us)) ||
        (uint64_t)config->maximum_duty_slew_bp_per_s >
            (UINT64_MAX - US_PER_SECOND) / config->watchdog_timeout_us) {
        return -1;
    }

    return 0;
}

int fan_controller_init(
    fan_controller_t *controller,
    const fan_controller_config_t *config,
    uint64_t initial_time_us)
{
    if (controller == NULL ||
        fan_controller_validate_config(config) != 0 ||
        UINT64_MAX - initial_time_us < config->startup_delay_us) {
        return -1;
    }

    memset(controller, 0, sizeof(*controller));
    controller->config = *config;
    controller->status = FAN_CONTROLLER_OFF;
    controller->activation_time_us =
        initial_time_us + config->startup_delay_us;
    controller->last_step_time_us = initial_time_us;
    return 0;
}

static void update_phase_error(
    fan_controller_t *controller,
    uint64_t observed_time_us)
{
    const fan_controller_config_t *config = &controller->config;

    controller->phase_error_valid = false;
    controller->phase_error_us = 0;

    if (config->blade_count < 2u ||
        config->target_rpm == 0u ||
        config->phase_kp_q16_rpm_per_us == 0u) {
        return;
    }

    const uint64_t revolution_period_us =
        US_PER_MINUTE / config->target_rpm;
    const uint64_t tach_period_us =
        revolution_period_us / config->tach_pulses_per_revolution;
    if (tach_period_us < 2u || tach_period_us > INT32_MAX) {
        return;
    }

    const uint64_t target_offset_us =
        (revolution_period_us * config->target_phase_deg_x10) / 3600u;
    const uint64_t phase_time =
        (observed_time_us % tach_period_us);
    const uint64_t target_time =
        (target_offset_us % tach_period_us);
    const uint64_t wrapped =
        (phase_time + tach_period_us - target_time) % tach_period_us;

    int64_t signed_error = (int64_t)wrapped;
    if (wrapped > tach_period_us / 2u) {
        signed_error -= (int64_t)tach_period_us;
    }

    controller->phase_error_us = (int32_t)signed_error;
    controller->phase_error_valid = true;
}

int fan_controller_observe_tach_edge(
    fan_controller_t *controller,
    uint32_t edge_index,
    uint64_t observed_time_us)
{
    if (controller == NULL) {
        return -1;
    }

    if (controller->status == FAN_CONTROLLER_TACH_TIMEOUT) {
        controller->last_edge_index = edge_index;
        controller->last_tach_time_us = observed_time_us;
        controller->have_tach_baseline = true;
        controller->measured_rpm_valid = false;
        controller->phase_error_valid = false;
        controller->have_spinup_detection = false;
        controller->spinup_detected_time_us = 0u;
        controller->stable_tach_intervals = 0u;
        controller->recovery_started_time_us = observed_time_us;
        controller->status = FAN_CONTROLLER_RECOVERING;
        return 1;
    }

    if (!controller->have_tach_baseline) {
        controller->last_edge_index = edge_index;
        controller->last_tach_time_us = observed_time_us;
        controller->have_tach_baseline = true;
        return 1;
    }

    const uint32_t pulse_count =
        edge_index - controller->last_edge_index;
    if (pulse_count == 0u ||
        observed_time_us <= controller->last_tach_time_us) {
        ++controller->rejected_tach_edges;
        return 0;
    }

    const uint64_t elapsed_us =
        observed_time_us - controller->last_tach_time_us;
    const uint64_t numerator =
        US_PER_MINUTE * (uint64_t)pulse_count;
    const uint64_t denominator =
        (uint64_t)controller->config.tach_pulses_per_revolution *
        elapsed_us;
    if (denominator == 0u) {
        ++controller->rejected_tach_edges;
        return 0;
    }

    const uint64_t rpm =
        (numerator + denominator / 2u) / denominator;
    if (rpm > UINT32_MAX) {
        ++controller->rejected_tach_edges;
        return 0;
    }

    controller->last_edge_index = edge_index;
    controller->last_tach_time_us = observed_time_us;
    controller->measured_rpm = (uint32_t)rpm;
    controller->measured_rpm_valid = true;
    ++controller->accepted_tach_intervals;

    update_phase_error(controller, observed_time_us);

    if (controller->status == FAN_CONTROLLER_STARTING ||
        controller->status == FAN_CONTROLLER_RECOVERING) {
        if (controller->measured_rpm >=
            controller->config.minimum_stable_rpm) {
            if (!controller->have_spinup_detection) {
                controller->spinup_detected_time_us = observed_time_us;
                controller->have_spinup_detection = true;
                controller->stable_tach_intervals = 1u;
            } else if (controller->stable_tach_intervals < UINT32_MAX) {
                ++controller->stable_tach_intervals;
            }
        } else {
            /* Restart qualification if measured speed drops below the floor. */
            controller->have_spinup_detection = false;
            controller->spinup_detected_time_us = 0u;
            controller->stable_tach_intervals = 0u;
        }
    }

    return 1;
}

static void set_fail_safe(
    fan_controller_t *controller,
    fan_controller_status_t status)
{
    controller->status = status;
    controller->commanded_duty_bp =
        controller->config.fail_safe_duty_bp;
    controller->output_saturated = false;
    controller->phase_error_valid = false;
}

static void fill_output(
    const fan_controller_t *controller,
    fan_controller_output_t *output)
{
    output->status = controller->status;
    output->target_rpm = controller->config.target_rpm;
    output->measured_rpm = controller->measured_rpm;
    output->measured_rpm_valid = controller->measured_rpm_valid;
    output->rpm_error = controller->measured_rpm_valid
        ? (int32_t)controller->config.target_rpm -
          (int32_t)controller->measured_rpm
        : 0;
    output->commanded_duty_bp = controller->commanded_duty_bp;
    output->integral_duty_bp = controller->integral_duty_bp;
    output->output_saturated = controller->output_saturated;
    output->phase_error_us = controller->phase_error_us;
    output->phase_error_valid = controller->phase_error_valid;
    output->last_tach_time_us = controller->last_tach_time_us;
}

static void run_pi(
    fan_controller_t *controller,
    uint64_t elapsed_us)
{
    const int64_t rpm_error =
        (int64_t)controller->config.target_rpm -
        (int64_t)controller->measured_rpm;

    int64_t error_q16 =
        (rpm_error * Q16_ONE) /
        (int64_t)controller->config.maximum_rpm;
    /* An overspeed beyond full scale (e.g. a tach glitch reading millions of
       RPM) is treated as full scale. The output is already pinned at the
       running minimum there; without the clamp the PI products below could
       overflow. The positive side is bounded because target <= maximum_rpm. */
    if (error_q16 < -Q16_ONE) {
        error_q16 = -Q16_ONE;
    }

    const bool phase_loop_active =
        controller->phase_error_valid &&
        controller->config.phase_kp_q16_rpm_per_us != 0u &&
        (rpm_error <= (int64_t)controller->config.phase_speed_gate_rpm) &&
        (rpm_error >= -(int64_t)controller->config.phase_speed_gate_rpm);

    if (phase_loop_active) {
        const int64_t phase_adjust_q16 =
            ((int64_t)controller->config.phase_kp_q16_rpm_per_us *
             controller->phase_error_us) /
            (int64_t)controller->config.maximum_rpm;
        /* Positive error means lagging; increase speed. Negative means leading. */
        error_q16 += phase_adjust_q16;
    }

    const int64_t integral_delta =
        ((int64_t)controller->config.ki_duty_bp_per_full_scale_error_s *
         error_q16 * (int64_t)elapsed_us) /
        (Q16_ONE * (int64_t)US_PER_SECOND);
    const int64_t integral_limit =
        controller->config.integral_limit_bp;
    int64_t proposed_integral =
        (int64_t)controller->integral_duty_bp + integral_delta;
    const int64_t proportional =
        ((int64_t)controller->config.kp_duty_bp_per_full_scale_error *
         error_q16) / Q16_ONE;
    int64_t raw_duty;

    if (proposed_integral > integral_limit) {
        proposed_integral = integral_limit;
    } else if (proposed_integral < -integral_limit) {
        proposed_integral = -integral_limit;
    }

    raw_duty =
        (int64_t)controller->config.feed_forward_duty_bp +
        proportional + proposed_integral;

    /* Conditional integration prevents windup into either duty rail. */
    if ((raw_duty > FAN_CONTROLLER_HW_DUTY_MAX_BP && error_q16 > 0) ||
        (raw_duty < controller->config.minimum_running_duty_bp &&
         error_q16 < 0)) {
        proposed_integral = controller->integral_duty_bp;
        raw_duty =
            (int64_t)controller->config.feed_forward_duty_bp +
            proportional + proposed_integral;
    }

    controller->integral_duty_bp = (int32_t)proposed_integral;
    controller->output_saturated =
        raw_duty > FAN_CONTROLLER_HW_DUTY_MAX_BP ||
        raw_duty < controller->config.minimum_running_duty_bp;

    if (raw_duty < controller->config.minimum_running_duty_bp) {
        raw_duty = controller->config.minimum_running_duty_bp;
    } else if (raw_duty > FAN_CONTROLLER_HW_DUTY_MAX_BP) {
        raw_duty = FAN_CONTROLLER_HW_DUTY_MAX_BP;
    }

    const uint64_t slew_numerator =
        (uint64_t)controller->config.maximum_duty_slew_bp_per_s *
        elapsed_us + controller->slew_remainder;
    const uint64_t maximum_change =
        slew_numerator / US_PER_SECOND;
    controller->slew_remainder =
        slew_numerator % US_PER_SECOND;

    if (raw_duty > controller->commanded_duty_bp &&
        (uint64_t)(raw_duty - controller->commanded_duty_bp) >
            maximum_change) {
        raw_duty =
            (int64_t)controller->commanded_duty_bp +
            (int64_t)maximum_change;
    } else if (raw_duty < controller->commanded_duty_bp &&
               (uint64_t)(controller->commanded_duty_bp - raw_duty) >
                   maximum_change) {
        raw_duty =
            (int64_t)controller->commanded_duty_bp -
            (int64_t)maximum_change;
    }

    if (raw_duty < controller->config.minimum_running_duty_bp) {
        raw_duty = controller->config.minimum_running_duty_bp;
    } else if (raw_duty > FAN_CONTROLLER_HW_DUTY_MAX_BP) {
        raw_duty = FAN_CONTROLLER_HW_DUTY_MAX_BP;
    }

    controller->commanded_duty_bp = (uint16_t)raw_duty;
}

static void restart_controller(fan_controller_t *controller, uint64_t now_us);

/* Called on each step while the watchdog is latched. Returns true when the
 * latch was cleared automatically and the controller restarted. */
static bool watchdog_auto_recovered(
    fan_controller_t *controller,
    uint64_t now_us,
    uint64_t elapsed_us)
{
    const fan_controller_config_t *config = &controller->config;

    if (elapsed_us > config->watchdog_timeout_us) {
        /* Still missing deadlines: the on-schedule hold starts over. */
        controller->watchdog_on_time_since_us = now_us;
        return false;
    }
    if (config->watchdog_recovery_hold_us == 0u ||
        controller->watchdog_auto_recoveries >=
            config->watchdog_max_auto_recoveries ||
        elapsed_since(now_us, controller->watchdog_on_time_since_us) <
            config->watchdog_recovery_hold_us) {
        return false;
    }

    ++controller->watchdog_auto_recoveries;
    controller->watchdog_latched = false;
    restart_controller(controller, now_us);
    /* The fan is already spinning at the fallback duty, so skip the startup
     * stagger slot: waiting in it would drop the output to 0%. */
    controller->activation_time_us = now_us;
    return true;
}

int fan_controller_step(
    fan_controller_t *controller,
    uint64_t now_us,
    fan_controller_output_t *output)
{
    if (controller == NULL ||
        output == NULL ||
        now_us < controller->last_step_time_us) {
        return -1;
    }

    const uint64_t elapsed_us =
        now_us - controller->last_step_time_us;
    controller->last_step_time_us = now_us;

    if (controller->watchdog_latched &&
        !watchdog_auto_recovered(controller, now_us, elapsed_us)) {
        set_fail_safe(controller, FAN_CONTROLLER_WATCHDOG);
        fill_output(controller, output);
        return 0;
    }

    if (elapsed_us > controller->config.watchdog_timeout_us) {
        controller->watchdog_latched = true;
        controller->watchdog_on_time_since_us = now_us;
        set_fail_safe(controller, FAN_CONTROLLER_WATCHDOG);
        fill_output(controller, output);
        return 0;
    }

    if (controller->config.target_rpm == 0u) {
        controller->status = FAN_CONTROLLER_OFF;
        controller->commanded_duty_bp = 0u;
        controller->integral_duty_bp = 0;
        controller->measured_rpm_valid = false;
        controller->phase_error_valid = false;
        controller->output_saturated = false;
        fill_output(controller, output);
        return 0;
    }

    if (now_us < controller->activation_time_us) {
        /* A staggered start is genuinely off until its activation deadline. */
        controller->status = FAN_CONTROLLER_OFF;
        controller->commanded_duty_bp = 0u;
        controller->output_saturated = false;
        controller->phase_error_valid = false;
        fill_output(controller, output);
        return 0;
    }

    const uint64_t activation_elapsed_us =
        now_us - controller->activation_time_us;

    if (controller->status == FAN_CONTROLLER_OFF) {
        controller->status = FAN_CONTROLLER_STARTING;
        controller->have_spinup_detection = false;
    }

    if (controller->status == FAN_CONTROLLER_TACH_TIMEOUT) {
        set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
        fill_output(controller, output);
        return 0;
    }

    if (controller->status == FAN_CONTROLLER_RECOVERING) {
        const bool recovered =
            controller->measured_rpm_valid &&
            controller->measured_rpm >=
                controller->config.minimum_stable_rpm &&
            controller->have_spinup_detection &&
            controller->stable_tach_intervals >= 2u &&
            elapsed_since(now_us, controller->spinup_detected_time_us) >=
                controller->config.recovery_hold_us;

        if (controller->have_tach_baseline &&
            elapsed_since(now_us, controller->last_tach_time_us) >
                controller->config.tach_timeout_us) {
            set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
            fill_output(controller, output);
            return 0;
        } else if (recovered) {
            controller->status = FAN_CONTROLLER_RUNNING;
            controller->integral_duty_bp = 0;
            controller->slew_remainder = 0u;
        } else if (elapsed_since(now_us, controller->recovery_started_time_us) >
                   controller->config.startup_timeout_us) {
            set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
            fill_output(controller, output);
            return 0;
        } else {
            controller->commanded_duty_bp =
                controller->config.startup_duty_bp;
            fill_output(controller, output);
            return 0;
        }
    }

    if (controller->status == FAN_CONTROLLER_STARTING) {
        const bool started =
            controller->measured_rpm_valid &&
            controller->measured_rpm >=
                controller->config.minimum_stable_rpm &&
            controller->have_spinup_detection &&
            controller->stable_tach_intervals >= 2u &&
            elapsed_since(now_us, controller->spinup_detected_time_us) >=
                controller->config.startup_hold_us;

        if (controller->have_spinup_detection &&
            elapsed_since(now_us, controller->last_tach_time_us) >
                controller->config.tach_timeout_us) {
            set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
            fill_output(controller, output);
            return 0;
        } else if (started) {
            controller->status = FAN_CONTROLLER_RUNNING;
            controller->integral_duty_bp = 0;
            controller->slew_remainder = 0u;
        } else if (activation_elapsed_us >
                   controller->config.startup_timeout_us) {
            set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
            fill_output(controller, output);
            return 0;
        } else {
            controller->commanded_duty_bp =
                controller->config.startup_duty_bp;
            fill_output(controller, output);
            return 0;
        }
    }

    if (controller->status == FAN_CONTROLLER_RUNNING) {
        if (!controller->measured_rpm_valid ||
            elapsed_since(now_us, controller->last_tach_time_us) >
                controller->config.tach_timeout_us) {
            set_fail_safe(controller, FAN_CONTROLLER_TACH_TIMEOUT);
            fill_output(controller, output);
            return 0;
        }

        run_pi(controller, elapsed_us);
    }

    fill_output(controller, output);
    return 0;
}

static void restart_controller(fan_controller_t *controller, uint64_t now_us)
{
    controller->status = FAN_CONTROLLER_OFF;
    controller->commanded_duty_bp = 0u;
    controller->integral_duty_bp = 0;
    controller->measured_rpm = 0u;
    controller->measured_rpm_valid = false;
    controller->phase_error_us = 0;
    controller->phase_error_valid = false;
    controller->have_tach_baseline = false;
    controller->have_spinup_detection = false;
    controller->stable_tach_intervals = 0u;
    controller->output_saturated = false;
    controller->slew_remainder = 0u;
    controller->activation_time_us =
        now_us + controller->config.startup_delay_us;
    controller->last_step_time_us = now_us;
    controller->last_tach_time_us = 0u;
    controller->spinup_detected_time_us = 0u;
    controller->recovery_started_time_us = 0u;
    controller->last_edge_index = 0u;
}

int fan_controller_set_target(
    fan_controller_t *controller,
    uint32_t target_rpm,
    uint64_t now_us)
{
    if (controller == NULL ||
        now_us < controller->last_step_time_us ||
        (target_rpm != 0u &&
         target_rpm < controller->config.minimum_stable_rpm) ||
        target_rpm > controller->config.maximum_rpm ||
        UINT64_MAX - now_us < controller->config.startup_delay_us) {
        return -1;
    }

    const uint32_t previous_target_rpm = controller->config.target_rpm;
    controller->config.target_rpm = target_rpm;

    /* A latched watchdog is a local fault: a new setpoint is stored but must
     * not clear the latch or leave the fail-safe output. */
    if (controller->watchdog_latched) {
        return 0;
    }

    /* Retargeting an active fan is bumpless: state, duty, integral, tach
     * baseline, startup qualification and any pending stagger slot are kept,
     * and the PI loop with its slew limit moves to the new target. A tach
     * timeout is likewise not cleared by a setpoint; it recovers on tach
     * edges. The phase error is relative to the old target period, so it is
     * invalidated until the next edge. Only a change from or to zero
     * restarts the startup sequence. */
    if (previous_target_rpm != 0u && target_rpm != 0u) {
        if (target_rpm != previous_target_rpm) {
            controller->phase_error_valid = false;
            controller->phase_error_us = 0;
        }
        return 0;
    }

    restart_controller(controller, now_us);
    return 0;
}

int fan_controller_clear_watchdog(
    fan_controller_t *controller,
    uint64_t now_us)
{
    if (controller == NULL ||
        now_us < controller->last_step_time_us ||
        UINT64_MAX - now_us < controller->config.startup_delay_us) {
        return -1;
    }
    if (!controller->watchdog_latched) {
        return 0;
    }

    controller->watchdog_latched = false;
    restart_controller(controller, now_us);
    return 1;
}
