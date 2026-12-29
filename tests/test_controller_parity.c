/* Replays the MI50 digital twin's controller parity trace into fan_controller_*.
 *
 * The trace (tests/fixtures/twin/fan_controller_v1_parity.json, SHA-256 pinned
 * in tests/gen_controller_parity.py) follows this firmware's behaviour: status,
 * target, measurement validity, saturation and last tach time must match
 * exactly; RPM, duty and integral within the tolerances below.
 *
 * Tolerances: the firmware rounds RPM to whole RPM (the trace's intervals give
 * whole RPM, so 0.5 RPM is ample). Duty and integral differ only by the
 * firmware's fixed-point truncation of the normalized error (Q16) and the
 * proportional term, each under 1 bp per step; PARITY_DUTY_TOL_BP bounds the
 * accumulated difference over the trace.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "controller_parity_trace.h"
#include "fan_controller.h"

#define PARITY_RPM_TOL 0.5
#define PARITY_DUTY_TOL_BP 2.0

static unsigned failures;

#define CHECK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL: " __VA_ARGS__); fputc('\n', stderr); ++failures; } } while (0)

int main(void)
{
    fan_controller_t f;
    fan_controller_output_t o;
    const size_t action_count = sizeof(PARITY_ACTIONS) / sizeof(PARITY_ACTIONS[0]);
    const size_t expected_count = sizeof(PARITY_EXPECTED) / sizeof(PARITY_EXPECTED[0]);
    size_t row = 0;
    double max_duty = 0.0, max_integral = 0.0;

    CHECK(fan_controller_validate_config(&PARITY_CONFIG) == 0, "parity config accepted");
    CHECK(fan_controller_init(&f, &PARITY_CONFIG, 0u) == 0, "controller initializes");

    for (size_t i = 0; i < action_count; ++i) {
        const parity_action_t *a = &PARITY_ACTIONS[i];
        switch (a->kind) {
        case PARITY_EDGE:
            (void)fan_controller_observe_tach_edge(&f, a->value, a->time_us);
            break;
        case PARITY_SET_TARGET:
            CHECK(fan_controller_set_target(&f, a->value, a->time_us) == 0,
                  "set_target(%u) at %llu us", (unsigned)a->value, (unsigned long long)a->time_us);
            break;
        case PARITY_RESET:
            CHECK(fan_controller_clear_watchdog(&f, a->time_us) >= 0,
                  "clear_watchdog at %llu us", (unsigned long long)a->time_us);
            break;
        case PARITY_STEP: {
            CHECK(row < expected_count, "more steps than expected rows");
            if (row >= expected_count) {
                break;
            }
            const parity_expected_t *e = &PARITY_EXPECTED[row++];
            const double t = (double)a->time_us / 1e6;
            CHECK(fan_controller_step(&f, a->time_us, &o) == 0, "step at %.2f s", t);
            CHECK(e->time_us == a->time_us, "row time %.2f s", t);
            CHECK(o.status == e->status, "status at %.2f s: %d, twin %d", t, o.status, e->status);
            CHECK(o.target_rpm == e->target_rpm, "target at %.2f s: %u, twin %u",
                  t, (unsigned)o.target_rpm, (unsigned)e->target_rpm);
            CHECK(o.measured_rpm_valid == e->measured_valid, "measurement validity at %.2f s", t);
            if (e->measured_valid) {
                CHECK(fabs((double)o.measured_rpm - e->measured_rpm) <= PARITY_RPM_TOL,
                      "RPM at %.2f s: %u, twin %.3f", t, (unsigned)o.measured_rpm, e->measured_rpm);
                const double twin_error = (double)e->target_rpm - e->measured_rpm;
                CHECK(fabs((double)o.rpm_error - twin_error) <= PARITY_RPM_TOL,
                      "RPM error at %.2f s: %d, twin %.3f", t, (int)o.rpm_error, twin_error);
            }
            const double duty_diff = fabs((double)o.commanded_duty_bp - e->commanded_duty_bp);
            const double integral_diff = fabs((double)o.integral_duty_bp - e->integral_duty_bp);
            if (duty_diff > max_duty) max_duty = duty_diff;
            if (integral_diff > max_integral) max_integral = integral_diff;
            CHECK(duty_diff <= PARITY_DUTY_TOL_BP, "duty at %.2f s: %u bp, twin %.3f bp",
                  t, (unsigned)o.commanded_duty_bp, e->commanded_duty_bp);
            CHECK(integral_diff <= PARITY_DUTY_TOL_BP, "integral at %.2f s: %d bp, twin %.3f bp",
                  t, (int)o.integral_duty_bp, e->integral_duty_bp);
            CHECK(o.output_saturated == e->output_saturated, "saturation at %.2f s", t);
            if (e->have_last_tach) {
                CHECK(o.last_tach_time_us == e->last_tach_us, "last tach at %.2f s", t);
            } else {
                CHECK(o.last_tach_time_us == 0u, "no last tach at %.2f s", t);
            }
            break;
        }
        }
    }
    CHECK(row == expected_count, "replayed %zu of %zu expected rows", row, expected_count);

    printf("twin parity: %zu rows; max |duty diff| %.3f bp, max |integral diff| %.3f bp "
           "(tolerance %.1f bp)\n", row, max_duty, max_integral, PARITY_DUTY_TOL_BP);
    if (failures != 0u) {
        fprintf(stderr, "%u controller parity checks failed\n", failures);
        return 1;
    }
    puts("controller matches the twin parity trace");
    return 0;
}
