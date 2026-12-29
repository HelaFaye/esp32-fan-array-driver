#ifndef FAN_TACH_H
#define FAN_TACH_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FAN_TACH_MAX_CHANNELS 4u

typedef struct {
    uint8_t channel;
    uint32_t edge_index;
    uint64_t timestamp_us;
} fan_tach_edge_t;

typedef struct {
    uint8_t channel_count;
    int gpio_num[FAN_TACH_MAX_CHANNELS];
    uint32_t queue_depth;
    uint32_t glitch_filter_ns;
    uint32_t minimum_edge_interval_us;
} fan_tach_config_t;

/*
 * Four PCNT units count falling edges with the hardware glitch filter.
 * Core 1 GPIO ISRs timestamp qualified falling edges and queue events for
 * the controller. A separate minimum-edge-interval guard rejects implausible
 * pulses (default 2 ms, corresponding to 15,000 RPM at 2 PPR).
 */
esp_err_t fan_tach_init(const fan_tach_config_t *config);
bool fan_tach_read_edge(fan_tach_edge_t *edge);
/* Falling edges per channel since the previous call (or since init). The
   PCNT counters are never cleared after init, so no pulse is lost between
   calls; exact while fewer than FAN_TACH_PCNT_HIGH_LIMIT pulses arrive between
   calls. Not reentrant: call from one task only. */
esp_err_t fan_tach_read_counts(int32_t counts[FAN_TACH_MAX_CHANNELS]);

#ifdef __cplusplus
}
#endif

#endif
