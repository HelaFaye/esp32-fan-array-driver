#include "fan_tach_count.h"

#include <stdio.h>

static unsigned failures;
#define CHECK(c, m) do { if (!(c)) { fprintf(stderr, "FAIL: %s (line %d)\n", m, __LINE__); ++failures; } } while (0)

int main(void)
{
    const int32_t m = FAN_TACH_PCNT_HIGH_LIMIT;

    CHECK(fan_tach_count_delta(0, 0, m) == 0, "no pulses");
    CHECK(fan_tach_count_delta(123, 100, m) == 23, "pulses without wrap");
    CHECK(fan_tach_count_delta(m - 1, 0, m) == m - 1, "largest delta without wrap");
    CHECK(fan_tach_count_delta(5, m - 7, m) == 12, "pulses across the wrap to zero");
    CHECK(fan_tach_count_delta(0, m - 1, m) == 1, "single pulse that wraps to zero");
    CHECK(fan_tach_count_delta(m, 0, m) == 0, "reading at the limit is rejected");
    CHECK(fan_tach_count_delta(-1, 0, m) == 0, "negative reading is rejected");
    CHECK(fan_tach_count_delta(1, 0, 0) == 0, "non-positive modulus is rejected");

    /* Repeated reads without clearing lose nothing: the deltas of a counter
       that runs through several wraps sum to the pulses applied. */
    int32_t counter = 0;
    int32_t last = 0;
    int64_t applied = 0;
    int64_t reported = 0;
    for (int step = 0; step < 1000; ++step) {
        const int32_t pulses = (step * 37) % 900;
        counter = (int32_t)((counter + pulses) % m);
        applied += pulses;
        reported += fan_tach_count_delta(counter, last, m);
        last = counter;
    }
    CHECK(reported == applied, "deltas across many wraps sum to all applied pulses");

    if (failures != 0u) {
        fprintf(stderr, "%u tach count tests failed\n", failures);
        return 1;
    }
    puts("all tach count tests passed");
    return 0;
}
