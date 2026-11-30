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
} fan_tach_config_t;

/*
 * Four independent PCNT units count falling edges. Core-local GPIO ISRs
 * timestamp each accepted falling edge with esp_timer_get_time(), 1 us
 * resolution, and enqueue it for the Core 1 controller task.
 */
esp_err_t fan_tach_init(const fan_tach_config_t *config);
bool fan_tach_read_edge(fan_tach_edge_t *edge);
esp_err_t fan_tach_read_counts(int32_t counts[FAN_TACH_MAX_CHANNELS]);

#ifdef __cplusplus
}
#endif

#endif
