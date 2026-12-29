#include "fan_controller.h"
#include <stdio.h>

static unsigned failures;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL: %s (line %d)\n", m, __LINE__); ++failures; } } while (0)

static fan_controller_config_t config(void)
{
    fan_controller_config_t c = {
        .target_rpm = 2400u, .maximum_rpm = 4300u, .minimum_stable_rpm = 300u,
        .tach_pulses_per_revolution = 2u,
        .startup_duty_bp = 8000u, .minimum_running_duty_bp = 2000u,
        .feed_forward_duty_bp = 5000u, .fail_safe_duty_bp = 9500u,
        .kp_duty_bp_per_full_scale_error = 4000u,
        .ki_duty_bp_per_full_scale_error_s = 1000u,
        .integral_limit_bp = 2000u,
        .phase_speed_gate_rpm = 40u,
        .startup_delay_us = 200000u, .startup_hold_us = 100000u,
        .startup_timeout_us = 1500000u, .tach_timeout_us = 250000u,
        .watchdog_timeout_us = 500000u, .recovery_hold_us = 50000u,
        .update_interval_us = 1000u, .maximum_duty_slew_bp_per_s = 10000u
    };
    return c;
}

static void test_startup_stagger_and_rpm(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    c.startup_hold_us = 20000u;
    CHECK(fan_controller_validate_config(&c) == 0, "valid profile accepted");
    CHECK(fan_controller_init(&f, &c, 1000u) == 0, "controller initializes");
    CHECK(fan_controller_step(&f, 100000u, &o) == 0, "stagger step succeeds");
    CHECK(o.status == FAN_CONTROLLER_OFF && o.commanded_duty_bp == 0u, "fan is off before its spin-up slot");
    CHECK(fan_controller_step(&f, 201000u, &o) == 0, "activation step succeeds");
    CHECK(o.status == FAN_CONTROLLER_STARTING && o.commanded_duty_bp == c.startup_duty_bp, "startup boost applied");
    CHECK(fan_controller_observe_tach_edge(&f, 100u, 210000u) == 1, "first tach edge accepted");
    CHECK(fan_controller_observe_tach_edge(&f, 102u, 235000u) == 1, "tach interval accepted");
    CHECK(f.measured_rpm_valid && f.measured_rpm == 2400u, "tach interval converted to RPM");
    CHECK(fan_controller_step(&f, 256000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_STARTING,
          "one stable RPM interval is insufficient for startup");
    CHECK(fan_controller_observe_tach_edge(&f, 104u, 260000u) == 1,
          "second stable RPM interval accepted");
    CHECK(fan_controller_step(&f, 261000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_RUNNING,
          "repeated stable RPM intervals plus hold complete startup");
}

static void test_zero_target_and_invalid_config(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    c.target_rpm = 0u;
    CHECK(fan_controller_validate_config(&c) == 0, "zero RPM is a valid off target");
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "off controller initializes");
    CHECK(fan_controller_step(&f, 1000u, &o) == 0, "off update succeeds");
    CHECK(o.status == FAN_CONTROLLER_OFF && o.commanded_duty_bp == 0u, "zero target yields zero duty");
    c = config();
    c.fail_safe_duty_bp = 10000u;
    CHECK(fan_controller_validate_config(&c) != 0, "invalid duty endpoint rejected");
    c = config();
    c.tach_timeout_us = 100000u;
    CHECK(fan_controller_validate_config(&c) != 0, "tach timeout below minimum-speed edge period rejected");
}

static void test_dropped_edges_and_stale_timestamps(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "controller initializes");
    CHECK(fan_controller_observe_tach_edge(&f, 10u, 100000u) == 1, "baseline accepted");
    CHECK(fan_controller_observe_tach_edge(&f, 14u, 150000u) == 1, "edge sequence gap accepted");
    CHECK(f.measured_rpm == 2400u, "edge-index delta compensates for dropped queue entries");
    CHECK(fan_controller_observe_tach_edge(&f, 14u, 160000u) == 0, "duplicate index rejected");
    CHECK(fan_controller_observe_tach_edge(&f, 15u, 140000u) == 0, "stale timestamp rejected");
}

static void enter_running(fan_controller_t *f, fan_controller_config_t c)
{
    fan_controller_output_t o;
    (void)fan_controller_init(f, &c, 0u);
    (void)fan_controller_step(f, 1000u, &o);
    (void)fan_controller_observe_tach_edge(f, 0u, 10000u);
    (void)fan_controller_observe_tach_edge(f, 2u, 35000u);
    (void)fan_controller_observe_tach_edge(f, 4u, 60000u);
    (void)fan_controller_step(f, 100000u, &o);
}

static void test_pi_and_anti_windup(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    c.startup_delay_us = 0u;
    c.startup_hold_us = 0u;
    c.feed_forward_duty_bp = 9900u;
    c.kp_duty_bp_per_full_scale_error = 9000u;
    c.ki_duty_bp_per_full_scale_error_s = 5000u;
    enter_running(&f, c);
    CHECK(fan_controller_step(&f, 150000u, &o) == 0, "PI step succeeds");
    CHECK(o.commanded_duty_bp <= FAN_CONTROLLER_HW_DUTY_MAX_BP, "PI output within duty bounds");
    CHECK(o.commanded_duty_bp >= c.minimum_running_duty_bp, "minimum running floor retained");
    CHECK(o.integral_duty_bp <= 0, "upper-rail anti-windup active");
}

static void test_phase_modulo_and_blade_pitch_guard(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    c.target_rpm = 3000u;
    c.blade_count = 7u;
    c.target_phase_deg_x10 = 257u;
    c.phase_kp_q16_rpm_per_us = 983u;
    CHECK(fan_controller_validate_config(&c) == 0, "7-blade half-pitch phase accepted");
    c.target_phase_deg_x10 = 258u;
    CHECK(fan_controller_validate_config(&c) != 0, "phase above 180/N rejected");
    c.target_phase_deg_x10 = 257u;
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "phase controller initializes");
    CHECK(fan_controller_observe_tach_edge(&f, 0u, 1428u) == 1, "phase baseline accepted");
    CHECK(fan_controller_observe_tach_edge(&f, 2u, 21428u) == 1, "phase interval accepted");
    CHECK(f.measured_rpm == 3000u, "phase fixture has target RPM");
    CHECK(f.phase_error_valid && f.phase_error_us >= -1 && f.phase_error_us <= 1,
          "half-blade-pitch timestamp has near-zero phase error");
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "second phase controller initializes");
    CHECK(fan_controller_observe_tach_edge(&f, 0u, 0u) == 1, "zero epoch baseline accepted");
    CHECK(fan_controller_observe_tach_edge(&f, 2u, 20000u) == 1, "wrapped phase interval accepted");
    CHECK(f.phase_error_valid && f.phase_error_us < 0,
          "180-degree tach ambiguity wraps lagging edge to negative error");
}

static void test_phase_feedback_direction(void)
{
    fan_controller_config_t c = config();
    fan_controller_t lagging;
    fan_controller_t leading;
    fan_controller_output_t lag_output;
    fan_controller_output_t lead_output;

    c.target_rpm = 3000u;
    c.blade_count = 7u;
    c.target_phase_deg_x10 = 257u;
    c.phase_speed_gate_rpm = 40u;
    c.phase_kp_q16_rpm_per_us = 65536u; /* 1 RPM correction per us, Q16 */
    c.kp_duty_bp_per_full_scale_error = 40000u;
    c.ki_duty_bp_per_full_scale_error_s = 0u;
    c.maximum_duty_slew_bp_per_s = 1000000u;
    c.startup_delay_us = 0u;
    c.startup_hold_us = 0u;

    CHECK(fan_controller_init(&lagging, &c, 100000u) == 0,
          "lagging phase controller initializes");
    CHECK(fan_controller_init(&leading, &c, 100000u) == 0,
          "leading phase controller initializes");

    lagging.status = FAN_CONTROLLER_RUNNING;
    lagging.measured_rpm = c.target_rpm;
    lagging.measured_rpm_valid = true;
    lagging.last_tach_time_us = 100000u;
    lagging.commanded_duty_bp = 5000u;
    lagging.phase_error_us = 20;
    lagging.phase_error_valid = true;

    leading.status = FAN_CONTROLLER_RUNNING;
    leading.measured_rpm = c.target_rpm;
    leading.measured_rpm_valid = true;
    leading.last_tach_time_us = 100000u;
    leading.commanded_duty_bp = 5000u;
    leading.phase_error_us = -20;
    leading.phase_error_valid = true;

    CHECK(fan_controller_step(&lagging, 200000u, &lag_output) == 0,
          "lagging phase update succeeds");
    CHECK(fan_controller_step(&leading, 200000u, &lead_output) == 0,
          "leading phase update succeeds");
    CHECK(lag_output.commanded_duty_bp > 5000u,
          "lagging fan receives positive speed correction");
    CHECK(lead_output.commanded_duty_bp < 5000u,
          "leading fan receives negative speed correction");
}

static void test_tach_timeout_recovery_and_watchdog(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    c.startup_delay_us = 0u;
    c.startup_hold_us = 0u;
    enter_running(&f, c);
    CHECK(fan_controller_step(&f, 400000u, &o) == 0, "tach timeout check succeeds");
    CHECK(o.status == FAN_CONTROLLER_TACH_TIMEOUT && o.commanded_duty_bp == c.fail_safe_duty_bp,
          "tach timeout uses configured fallback");
    CHECK(fan_controller_observe_tach_edge(&f, 10u, 410000u) == 1, "recovery baseline accepted");
    CHECK(fan_controller_step(&f, 420000u, &o) == 0 && o.status == FAN_CONTROLLER_RECOVERING,
          "recovery boost entered");
    CHECK(fan_controller_observe_tach_edge(&f, 12u, 435000u) == 1, "recovery interval accepted");
    CHECK(fan_controller_step(&f, 490000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_RECOVERING,
          "one recovered interval is insufficient for recovery");
    CHECK(fan_controller_observe_tach_edge(&f, 14u, 510000u) == 1,
          "second recovery RPM interval accepted");
    CHECK(fan_controller_step(&f, 511000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_RUNNING,
          "repeated stable recovery intervals plus hold complete recovery");
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "watchdog controller initializes");
    CHECK(fan_controller_step(&f, 50000u, &o) == 0, "normal step");
    CHECK(fan_controller_step(&f, 700000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "update-gap watchdog latches");
    CHECK(fan_controller_step(&f, 750000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "watchdog remains latched");
    CHECK(fan_controller_set_target(&f, 2500u, 750000u) == 0, "setpoint accepted while latched");
    CHECK(fan_controller_step(&f, 760000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "new setpoint does not clear the watchdog latch");
    CHECK(f.config.target_rpm == 2500u, "setpoint stored while latched");
    CHECK(fan_controller_clear_watchdog(&f, 770000u) == 1, "local clear releases the latch");
    CHECK(fan_controller_step(&f, 800000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING,
          "controller restarts after local clear");
    CHECK(fan_controller_clear_watchdog(&f, 810000u) == 0, "clear without a latch is a no-op");
    CHECK(fan_controller_clear_watchdog(&f, 1000u) == -1, "clear rejects time regression");
    CHECK(fan_controller_clear_watchdog(NULL, 820000u) == -1, "clear rejects NULL");
}

static void test_gain_bounds_and_overspeed_glitch(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;

    /* Gains whose worst-case fixed-point products in the PI step overflow
       64 bits are rejected. */
    c.ki_duty_bp_per_full_scale_error_s = UINT32_MAX;
    c.watchdog_timeout_us = 60000000u;
    CHECK(fan_controller_validate_config(&c) != 0,
          "integral gain that overflows over a watchdog-length step is rejected");
    c = config();
    c.blade_count = 7u;
    c.phase_kp_q16_rpm_per_us = UINT32_MAX;
    CHECK(fan_controller_validate_config(&c) != 0,
          "phase gain that overflows the PI products is rejected");
    c = config();
    c.maximum_duty_slew_bp_per_s = UINT32_MAX;
    c.watchdog_timeout_us = UINT64_C(1) << 40;
    CHECK(fan_controller_validate_config(&c) != 0,
          "slew limit that overflows over a watchdog-length step is rejected");

    /* The Kconfig maxima of the speed-loop gains, slew and watchdog stay valid. */
    c = config();
    c.kp_duty_bp_per_full_scale_error = 1000000u;
    c.ki_duty_bp_per_full_scale_error_s = 1000000u;
    c.maximum_duty_slew_bp_per_s = 1000000u;
    c.watchdog_timeout_us = 60000000u;
    CHECK(fan_controller_validate_config(&c) == 0, "Kconfig-maximum speed-loop settings accepted");

    /* A tach glitch (two edges 1 us apart) reads as ~60,000,000 RPM. With
       those gains and a step gap just under the watchdog, the unclamped
       integral term overflowed int64. */
    c.startup_delay_us = 0u;
    c.startup_hold_us = 0u;
    enter_running(&f, c);
    CHECK(f.status == FAN_CONTROLLER_RUNNING, "glitch test fan is running");
    CHECK(fan_controller_observe_tach_edge(&f, 6u, 59099000u) == 1, "edge before glitch");
    CHECK(fan_controller_observe_tach_edge(&f, 8u, 59099001u) == 1, "glitch edge 1 us later");
    CHECK(f.measured_rpm > 1000000u, "glitch reads as a huge RPM");
    CHECK(fan_controller_step(&f, 59100000u, &o) == 0 && o.status == FAN_CONTROLLER_RUNNING,
          "step after the glitch runs the PI loop");
    CHECK(o.commanded_duty_bp == c.minimum_running_duty_bp,
          "overspeed glitch drives duty to the running minimum");
    CHECK(o.integral_duty_bp >= -(int32_t)c.integral_limit_bp &&
          o.integral_duty_bp <= (int32_t)c.integral_limit_bp,
          "integral stays within its limit after the glitch");
}

static void test_watchdog_auto_recovery(void)
{
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    bool stayed_latched = true;

    c.watchdog_recovery_hold_us = 100000u;
    c.watchdog_max_auto_recoveries = 0u;
    CHECK(fan_controller_validate_config(&c) != 0,
          "recovery hold without a recovery budget is rejected");
    c.watchdog_recovery_hold_us = 0u;
    c.watchdog_max_auto_recoveries = 1u;
    CHECK(fan_controller_validate_config(&c) != 0,
          "recovery budget without a hold is rejected");

    /* Default 0/0 keeps the latch until a local clear or reset. */
    c = config();
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "default watchdog controller initializes");
    CHECK(fan_controller_step(&f, 50000u, &o) == 0, "default normal step");
    CHECK(fan_controller_step(&f, 700000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "default watchdog latches");
    for (uint64_t t = 701000u; t <= 3000000u; t += 1000u) {
        if (fan_controller_step(&f, t, &o) != 0 || o.status != FAN_CONTROLLER_WATCHDOG) {
            stayed_latched = false;
        }
    }
    CHECK(stayed_latched, "default configuration keeps the watchdog latch permanent");

    /* Opt-in recovery after an on-schedule hold, bounded by a budget. */
    c.watchdog_recovery_hold_us = 100000u;
    c.watchdog_max_auto_recoveries = 1u;
    CHECK(fan_controller_validate_config(&c) == 0, "matched recovery hold and budget accepted");
    CHECK(fan_controller_init(&f, &c, 0u) == 0, "recovering watchdog controller initializes");
    CHECK(fan_controller_step(&f, 50000u, &o) == 0, "recovering normal step");
    CHECK(fan_controller_step(&f, 700000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "update-gap watchdog latches with recovery enabled");
    CHECK(fan_controller_step(&f, 750000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG &&
          o.commanded_duty_bp == c.fail_safe_duty_bp,
          "latch and fallback hold until the on-schedule hold elapses");
    CHECK(fan_controller_step(&f, 1300000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "a late step while latched keeps the latch");
    CHECK(fan_controller_step(&f, 1350000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "a late step restarts the on-schedule hold");
    CHECK(fan_controller_step(&f, 1400000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING,
          "latch clears after a full on-schedule hold");
    CHECK(o.commanded_duty_bp == c.startup_duty_bp,
          "automatic recovery goes straight to startup duty without a 0% stagger gap");
    CHECK(f.watchdog_auto_recoveries == 1u, "automatic recovery is counted");
    CHECK(fan_controller_step(&f, 2000000u, &o) == 0 && o.status == FAN_CONTROLLER_WATCHDOG,
          "a second update gap latches again");
    CHECK(fan_controller_step(&f, 2100000u, &o) == 0 &&
          fan_controller_step(&f, 2200000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_WATCHDOG,
          "an exhausted recovery budget keeps the latch");
    CHECK(fan_controller_clear_watchdog(&f, 2200000u) == 1,
          "local clear still releases a latch after the budget is exhausted");
}


static void test_edge_newer_than_step_time_is_not_a_timeout(void)
{
    /* The firmware loop samples now_us before draining tach edges that an ISR
       timestamps later; an edge newer than now_us must not wrap the unsigned
       tach age into a spurious timeout. */
    fan_controller_config_t c = config();
    fan_controller_t f;
    fan_controller_output_t o;
    c.startup_hold_us = 20000u;
    CHECK(fan_controller_init(&f, &c, 1000u) == 0, "controller initializes");
    CHECK(fan_controller_step(&f, 201000u, &o) == 0, "activation step");
    CHECK(fan_controller_observe_tach_edge(&f, 100u, 210000u) == 1, "baseline edge");
    CHECK(fan_controller_observe_tach_edge(&f, 102u, 235000u) == 1, "first interval");
    CHECK(fan_controller_observe_tach_edge(&f, 104u, 260000u) == 1, "second interval");
    CHECK(fan_controller_step(&f, 261000u, &o) == 0 && o.status == FAN_CONTROLLER_RUNNING, "running");
    CHECK(fan_controller_observe_tach_edge(&f, 106u, 285005u) == 1, "edge timestamped after the next step time");
    CHECK(fan_controller_step(&f, 285000u, &o) == 0, "step with older now_us succeeds");
    CHECK(o.status == FAN_CONTROLLER_RUNNING, "running fan is not declared tach-timed-out");

    fan_controller_t s;
    CHECK(fan_controller_init(&s, &c, 1000u) == 0, "second controller initializes");
    CHECK(fan_controller_step(&s, 201000u, &o) == 0, "second activation step");
    CHECK(fan_controller_observe_tach_edge(&s, 100u, 210000u) == 1, "starting baseline edge");
    CHECK(fan_controller_observe_tach_edge(&s, 102u, 235010u) == 1, "starting interval newer than step");
    CHECK(fan_controller_step(&s, 235000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING,
          "starting fan is not declared tach-timed-out");
}

static void running_fan(fan_controller_t *f, fan_controller_output_t *o)
{
    fan_controller_config_t c = config();
    c.startup_hold_us = 20000u;
    (void)fan_controller_init(f, &c, 1000u);
    (void)fan_controller_step(f, 201000u, o);
    (void)fan_controller_observe_tach_edge(f, 100u, 210000u);
    (void)fan_controller_observe_tach_edge(f, 102u, 235000u);
    (void)fan_controller_observe_tach_edge(f, 104u, 260000u);
    (void)fan_controller_step(f, 261000u, o);
}

static void test_retarget_is_bumpless(void)
{
    fan_controller_t f;
    fan_controller_output_t o;

    running_fan(&f, &o);
    CHECK(o.status == FAN_CONTROLLER_RUNNING, "fixture fan is running");
    (void)fan_controller_observe_tach_edge(&f, 106u, 285000u);
    CHECK(fan_controller_step(&f, 286000u, &o) == 0 && o.status == FAN_CONTROLLER_RUNNING,
          "running PI step");
    const uint16_t duty_before = o.commanded_duty_bp;
    const int32_t integral_before = f.integral_duty_bp;
    fan_controller_t unchanged = f;
    fan_controller_output_t unchanged_o;
    CHECK(fan_controller_set_target(&f, 2600u, 287000u) == 0, "running fan accepts new target");
    CHECK(f.status == FAN_CONTROLLER_RUNNING && f.commanded_duty_bp == duty_before &&
          f.integral_duty_bp == integral_before && f.have_tach_baseline,
          "retarget keeps running state, duty, integral and tach baseline");
    CHECK(fan_controller_step(&f, 288000u, &o) == 0 && o.status == FAN_CONTROLLER_RUNNING &&
          o.target_rpm == 2600u, "next step stays running at the new target");
    CHECK(fan_controller_step(&unchanged, 288000u, &unchanged_o) == 0 &&
          o.commanded_duty_bp >= unchanged_o.commanded_duty_bp,
          "higher target commands at least the duty of an unchanged controller");
    CHECK(o.commanded_duty_bp + 20u >= duty_before && o.commanded_duty_bp <= duty_before + 20u,
          "duty change across the retarget is slew limited");
    CHECK(fan_controller_observe_tach_edge(&f, 108u, 310000u) == 1 && f.measured_rpm == 2400u,
          "tach baseline survives retarget");

    running_fan(&f, &o);
    CHECK(fan_controller_set_target(&f, 0u, 262000u) == 0 &&
          fan_controller_step(&f, 263000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_OFF && o.commanded_duty_bp == 0u,
          "zero target still turns the fan off");
    CHECK(fan_controller_set_target(&f, 2400u, 264000u) == 0 &&
          fan_controller_step(&f, 265000u, &o) == 0 && o.status == FAN_CONTROLLER_OFF,
          "start from zero waits out the startup delay");
    CHECK(fan_controller_step(&f, 465000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING,
          "start from zero repeats startup qualification");

    fan_controller_config_t c = config();
    CHECK(fan_controller_init(&f, &c, 0u) == 0 &&
          fan_controller_step(&f, 210000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING,
          "fan starting");
    CHECK(fan_controller_set_target(&f, 2000u, 220000u) == 0 &&
          fan_controller_step(&f, 221000u, &o) == 0 && o.status == FAN_CONTROLLER_STARTING &&
          o.commanded_duty_bp == c.startup_duty_bp,
          "retarget during startup keeps the startup boost");
    for (uint64_t t = 300000u; t <= 1800000u; t += 100000u) {
        (void)fan_controller_step(&f, t, &o);
    }
    CHECK(o.status == FAN_CONTROLLER_TACH_TIMEOUT, "startup without tach times out");
    CHECK(fan_controller_set_target(&f, 2400u, 1801000u) == 0 &&
          fan_controller_step(&f, 1802000u, &o) == 0 &&
          o.status == FAN_CONTROLLER_TACH_TIMEOUT && o.commanded_duty_bp == c.fail_safe_duty_bp,
          "new setpoint does not clear a tach timeout");
    CHECK(fan_controller_set_target(&f, 200u, 1803000u) == -1, "below-minimum target rejected");
}

int main(void)
{
    test_startup_stagger_and_rpm();
    test_zero_target_and_invalid_config();
    test_dropped_edges_and_stale_timestamps();
    test_pi_and_anti_windup();
    test_phase_modulo_and_blade_pitch_guard();
    test_phase_feedback_direction();
    test_tach_timeout_recovery_and_watchdog();
    test_watchdog_auto_recovery();
    test_gain_bounds_and_overspeed_glitch();
    test_retarget_is_bumpless();
    test_edge_newer_than_step_time_is_not_a_timeout();
    if (failures != 0u) {
        fprintf(stderr, "%u controller tests failed\n", failures);
        return 1;
    }
    puts("all fan controller tests passed");
    return 0;
}
