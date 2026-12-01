#ifndef FAN_HUB_SPI_ENDPOINT_H
#define FAN_HUB_SPI_ENDPOINT_H

#include <stdbool.h>
#include <stdint.h>

#include "fan_hub_spi.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FAN_HUB_SPI_CHANNELS 4u
#define FAN_HUB_SPI_HELLO_RESPONSE_SIZE 39u
#define FAN_HUB_SPI_STATUS_REQUEST_SIZE 1u
#define FAN_HUB_SPI_STATUS_RESPONSE_SIZE 24u
#define FAN_HUB_SPI_TARGETS_REQUEST_SIZE 20u
#define FAN_HUB_SPI_TARGETS_RESPONSE_SIZE 2u
#define FAN_HUB_SPI_LEASE_REQUEST_SIZE 4u
#define FAN_HUB_SPI_LEASE_RESPONSE_SIZE 6u
#define FAN_HUB_SPI_TIME_REQUEST_SIZE 8u
#define FAN_HUB_SPI_TIME_RESPONSE_SIZE 17u

#define FAN_HUB_SPI_CAP_SET_TARGETS (UINT32_C(1) << 0)
#define FAN_HUB_SPI_CAP_FINITE_LEASE (UINT32_C(1) << 1)
#define FAN_HUB_SPI_CAP_TIME_EXCHANGE (UINT32_C(1) << 2)
#define FAN_HUB_SPI_CAP_GET_STATUS (UINT32_C(1) << 3)
#define FAN_HUB_SPI_CAP_SET_PROFILE (UINT32_C(1) << 4)
#define FAN_HUB_SPI_CAP_SCHEDULED_APPLY (UINT32_C(1) << 5)
#define FAN_HUB_SPI_CAP_FAULT_LOG (UINT32_C(1) << 6)
#define FAN_HUB_SPI_CAP_IMPLEMENTED_MASK (\
    FAN_HUB_SPI_CAP_SET_TARGETS | FAN_HUB_SPI_CAP_FINITE_LEASE | \
    FAN_HUB_SPI_CAP_TIME_EXCHANGE | FAN_HUB_SPI_CAP_GET_STATUS)

#define FAN_HUB_SPI_VALID_RPM (UINT8_C(1) << 0)
#define FAN_HUB_SPI_VALID_PHASE (UINT8_C(1) << 1)
#define FAN_HUB_SPI_FAULT_TACH_TIMEOUT (UINT16_C(1) << 0)
#define FAN_HUB_SPI_FAULT_WATCHDOG (UINT16_C(1) << 1)

#define FAN_HUB_SPI_CONTROLLER_OFF 0u
#define FAN_HUB_SPI_CONTROLLER_STARTING 1u
#define FAN_HUB_SPI_CONTROLLER_RUNNING 2u
#define FAN_HUB_SPI_CONTROLLER_RECOVERING 3u
#define FAN_HUB_SPI_CONTROLLER_TACH_TIMEOUT 4u
#define FAN_HUB_SPI_CONTROLLER_WATCHDOG 5u
#define FAN_HUB_SPI_CONTROLLER_UNKNOWN UINT8_C(0xff)

typedef enum {
    FAN_HUB_SPI_ENDPOINT_OK = 0,
    FAN_HUB_SPI_ENDPOINT_ERR_ARGUMENT = -1,
    FAN_HUB_SPI_ENDPOINT_ERR_CONFIG = -2,
    FAN_HUB_SPI_ENDPOINT_ERR_FRAME = -3,
    FAN_HUB_SPI_ENDPOINT_ERR_TIME = -4
} fan_hub_spi_endpoint_result_t;

typedef struct {
    uint8_t channel_count;
    uint64_t session_id;
    uint8_t base_mac[6];
    uint16_t board_profile_id;
    uint32_t firmware_version;
    uint32_t capabilities;
    uint32_t minimum_lease_ms;
    uint32_t maximum_lease_ms;
    uint32_t minimum_target_rpm[FAN_HUB_SPI_CHANNELS];
    uint32_t maximum_target_rpm[FAN_HUB_SPI_CHANNELS];
    uint32_t standalone_target_rpm[FAN_HUB_SPI_CHANNELS];
} fan_hub_spi_endpoint_config_t;

typedef struct {
    uint8_t controller_state;
    uint8_t validity_flags;
    uint16_t fault_flags;
    uint32_t measured_rpm;
    uint16_t commanded_duty_bp;
    int32_t phase_error_us;
} fan_hub_spi_channel_status_t;

typedef struct {
    fan_hub_spi_channel_status_t channel[FAN_HUB_SPI_CHANNELS];
} fan_hub_spi_telemetry_t;

typedef struct {
    uint8_t target_update_mask;
    uint32_t target_rpm[FAN_HUB_SPI_CHANNELS];
    bool lease_state_changed;
    bool lease_active;
    uint32_t lease_remaining_ms;
} fan_hub_spi_endpoint_effect_t;

typedef struct {
    fan_hub_spi_endpoint_config_t config;
    uint32_t effective_target_rpm[FAN_HUB_SPI_CHANNELS];
    uint32_t remote_target_rpm[FAN_HUB_SPI_CHANNELS];
    uint8_t remote_override_mask;
    bool lease_active;
    uint64_t lease_expires_at_us;
    bool has_last_mutating_request;
    uint32_t last_mutating_sequence;
    uint8_t last_mutating_request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t last_mutating_response[FAN_HUB_SPI_FRAME_SIZE];
} fan_hub_spi_endpoint_t;

int fan_hub_spi_endpoint_init(
    fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_endpoint_config_t *config);

int fan_hub_spi_endpoint_process(
    fan_hub_spi_endpoint_t *endpoint,
    const uint8_t request_wire[FAN_HUB_SPI_FRAME_SIZE],
    uint64_t request_received_us,
    uint64_t response_ready_us,
    const fan_hub_spi_telemetry_t *telemetry,
    uint8_t response_wire[FAN_HUB_SPI_FRAME_SIZE],
    fan_hub_spi_endpoint_effect_t *effect);

/* Call periodically even when no SPI traffic is present so leases still expire. */
int fan_hub_spi_endpoint_tick(
    fan_hub_spi_endpoint_t *endpoint,
    uint64_t now_us,
    fan_hub_spi_endpoint_effect_t *effect);

#ifdef __cplusplus
}
#endif

#endif
