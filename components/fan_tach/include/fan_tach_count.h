#ifndef FAN_TACH_COUNT_H
#define FAN_TACH_COUNT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* PCNT high limit used for each tach unit. ESP-IDF clears the hardware
   counter to zero when it reaches this value, so readings run 0..limit-1. */
#define FAN_TACH_PCNT_HIGH_LIMIT 32767

/* Pulses counted between two readings of a counter that wraps from
   modulus-1 back to 0. Exact while fewer than `modulus` pulses arrive between
   the readings. Readings outside 0..modulus-1 or a modulus <= 0 return 0. */
static inline int32_t fan_tach_count_delta(int32_t now, int32_t last, int32_t modulus)
{
    if (modulus <= 0 || now < 0 || last < 0 || now >= modulus || last >= modulus) {
        return 0;
    }
    return now >= last ? now - last : now + (modulus - last);
}

#ifdef __cplusplus
}
#endif

#endif
