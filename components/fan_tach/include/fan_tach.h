#ifndef FAN_TACH_H
#define FAN_TACH_H
#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FAN_TACH_MAX_CHANNELS 4u
typedef struct {uint8_t channel;uint32_t capture_ticks;uint32_t edge_index;} fan_tach_edge_t;
typedef struct {uint8_t channel_count;int gpio_num[FAN_TACH_MAX_CHANNELS];uint32_t queue_depth;} fan_tach_config_t;
/* MCPWM group 0 supplies channels 0..2; group 1 supplies channel 3. */
esp_err_t fan_tach_init(const fan_tach_config_t *config);
bool fan_tach_read_edge(fan_tach_edge_t *edge);
uint32_t fan_tach_resolution_hz(void);
#ifdef __cplusplus
}
#endif
#endif
