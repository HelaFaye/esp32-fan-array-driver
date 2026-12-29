#include "fan_hub_spi_endpoint.h"

#include <stdio.h>
#include <string.h>

static unsigned failures;

#define CHECK(condition, label) \
    do { \
        if (!(condition)) { \
            fprintf(stderr, "FAIL: %s\n", label); \
            ++failures; \
        } \
    } while (0)

static fan_hub_spi_endpoint_config_t make_config(void)
{
    fan_hub_spi_endpoint_config_t config = {
        .channel_count = 4u,
        .session_id = UINT64_C(0x1122334455667788),
        .base_mac = {0x02u, 0x11u, 0x22u, 0x33u, 0x44u, 0x55u},
        .board_profile_id = 0u,
        .firmware_version = UINT32_C(0x00010002),
        .capabilities =
            FAN_HUB_SPI_CAP_SET_TARGETS |
            FAN_HUB_SPI_CAP_FINITE_LEASE |
            FAN_HUB_SPI_CAP_TIME_EXCHANGE |
            FAN_HUB_SPI_CAP_GET_STATUS,
        .minimum_lease_ms = 100u,
        .maximum_lease_ms = 5000u,
        .minimum_target_rpm = {500u, 500u, 500u, 500u},
        .maximum_target_rpm = {5000u, 5000u, 5000u, 5000u},
        .standalone_target_rpm = {1800u, 1900u, 2000u, 2100u}
    };
    return config;
}

static void put_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void make_request(
    uint8_t opcode,
    uint32_t sequence,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t wire[FAN_HUB_SPI_FRAME_SIZE])
{
    fan_hub_spi_frame_t request = {
        .kind = FAN_HUB_SPI_KIND_REQUEST,
        .opcode = opcode,
        .sequence = sequence,
        .payload_length = payload_length
    };
    if (payload_length != 0u) {
        memcpy(request.payload, payload, payload_length);
    }
    CHECK(
        fan_hub_spi_encode(&request, wire) == FAN_HUB_SPI_OK,
        "request encode");
}

static fan_hub_spi_status_t response_status(
    const uint8_t wire[FAN_HUB_SPI_FRAME_SIZE],
    fan_hub_spi_frame_t *decoded)
{
    CHECK(fan_hub_spi_decode(wire, decoded) == FAN_HUB_SPI_OK, "response decode");
    CHECK(decoded->kind == FAN_HUB_SPI_KIND_RESPONSE, "response kind");
    CHECK(decoded->payload_length >= 1u, "response has status");
    return (fan_hub_spi_status_t)decoded->payload[0];
}

static void hello_and_status(void)
{
    fan_hub_spi_endpoint_t endpoint;
    const fan_hub_spi_endpoint_config_t config = make_config();
    uint8_t request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t response[FAN_HUB_SPI_FRAME_SIZE];
    fan_hub_spi_frame_t decoded;
    fan_hub_spi_telemetry_t telemetry = {0};

    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "endpoint init");
    make_request(FAN_HUB_SPI_OP_HELLO, 1u, NULL, 0u, request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 1000u, 1100u, NULL, response, NULL) == 0,
        "hello dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK, "hello status");
    CHECK(decoded.sequence == 1u, "hello echoes sequence");
    CHECK(decoded.payload_length == FAN_HUB_SPI_HELLO_RESPONSE_SIZE, "hello size");
    CHECK(decoded.payload[21] == 4u, "hello channel count");
    CHECK(decoded.payload[38] == 0u, "hello no prior mutation");
    CHECK(
        decoded.payload[1] == 0x88u && decoded.payload[8] == 0x11u,
        "hello session id is little-endian");

    telemetry.channel[2].controller_state = FAN_HUB_SPI_CONTROLLER_RUNNING;
    telemetry.channel[2].validity_flags = FAN_HUB_SPI_VALID_RPM;
    telemetry.channel[2].measured_rpm = 1975u;
    telemetry.channel[2].commanded_duty_bp = 4200u;
    const uint8_t status_request[1] = {2u};
    make_request(
        FAN_HUB_SPI_OP_GET_STATUS,
        2u,
        status_request,
        sizeof(status_request),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 2000u, 2100u, &telemetry, response, NULL) == 0,
        "status dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK, "status response");
    CHECK(decoded.payload_length == FAN_HUB_SPI_STATUS_RESPONSE_SIZE, "status size");
    CHECK(decoded.payload[1] == 2u, "status channel index");
    CHECK(decoded.payload[2] == FAN_HUB_SPI_CONTROLLER_RUNNING, "status controller state");
    CHECK(decoded.payload[3] == FAN_HUB_SPI_VALID_RPM, "status validity flags");
    CHECK(decoded.payload[10] == 0xb7u && decoded.payload[11] == 0x07u,
          "status measured rpm");
    CHECK(decoded.payload[6] == 0xd0u && decoded.payload[7] == 0x07u,
          "status reports current target");
}

static void lease_targets_and_idempotency(void)
{
    fan_hub_spi_endpoint_t endpoint;
    const fan_hub_spi_endpoint_config_t config = make_config();
    uint8_t request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t request_copy[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t response[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t lease_payload[4] = {0};
    uint8_t targets_payload[FAN_HUB_SPI_TARGETS_REQUEST_SIZE] = {0};
    uint8_t conflicting_payload[FAN_HUB_SPI_TARGETS_REQUEST_SIZE] = {0};
    fan_hub_spi_frame_t decoded;
    fan_hub_spi_endpoint_effect_t effect;
    uint64_t expiry_before;

    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "lease test init");

    targets_payload[0] = 0x03u;
    put_le32(&targets_payload[4], 800u);
    put_le32(&targets_payload[8], 900u);
    make_request(
        FAN_HUB_SPI_OP_SET_TARGETS,
        1u,
        targets_payload,
        sizeof(targets_payload),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 1000u, 1100u, NULL, response, &effect) == 0,
        "target without lease dispatch");
    CHECK(
        response_status(response, &decoded) == FAN_HUB_SPI_STATUS_NO_LEASE,
        "target without lease rejected");

    put_le32(lease_payload, 500u);
    make_request(
        FAN_HUB_SPI_OP_SET_LEASE,
        2u,
        lease_payload,
        sizeof(lease_payload),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 2000u, 2100u, NULL, response, &effect) == 0,
        "lease create dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK, "lease accepted");
    CHECK(decoded.payload_length == FAN_HUB_SPI_LEASE_RESPONSE_SIZE, "lease response size");
    CHECK(decoded.payload[1] == 1u, "lease active response");
    CHECK(endpoint.lease_active, "lease active state");

    make_request(
        FAN_HUB_SPI_OP_SET_TARGETS,
        3u,
        targets_payload,
        sizeof(targets_payload),
        request);
    memcpy(request_copy, request, sizeof(request_copy));
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 3000u, 3100u, NULL, response, &effect) == 0,
        "target dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK, "targets accepted");
    CHECK(decoded.payload[1] == 0x03u, "target accepted mask");
    CHECK(endpoint.effective_target_rpm[0] == 800u, "channel zero target");
    CHECK(endpoint.effective_target_rpm[1] == 900u, "channel one target");
    CHECK(effect.target_update_mask == 0x03u, "target update mask");
    CHECK(effect.target_rpm[0] == 800u && effect.target_rpm[1] == 900u,
          "target effect values");
    expiry_before = endpoint.lease_expires_at_us;

    memset(&effect, 0xa5, sizeof(effect));
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request_copy, 4000u, 4100u, NULL, response, &effect) == 0,
        "duplicate target dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK,
          "duplicate cached status");
    CHECK(effect.target_update_mask == 0u, "duplicate does not reapply");
    CHECK(endpoint.lease_expires_at_us == expiry_before,
          "duplicate does not renew lease");

    conflicting_payload[0] = 0x03u;
    put_le32(&conflicting_payload[4], 801u);
    put_le32(&conflicting_payload[8], 900u);
    make_request(
        FAN_HUB_SPI_OP_SET_TARGETS,
        3u,
        conflicting_payload,
        sizeof(conflicting_payload),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 5000u, 5100u, NULL, response, &effect) == 0,
        "sequence conflict dispatch");
    CHECK(
        response_status(response, &decoded) == FAN_HUB_SPI_STATUS_CONFLICT,
        "same sequence with different bytes conflicts");
    CHECK(endpoint.effective_target_rpm[0] == 800u, "conflict does not mutate");

    make_request(
        FAN_HUB_SPI_OP_SET_TARGETS,
        2u,
        targets_payload,
        sizeof(targets_payload),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 6000u, 6100u, NULL, response, &effect) == 0,
        "stale sequence dispatch");
    CHECK(
        response_status(response, &decoded) == FAN_HUB_SPI_STATUS_STALE_SEQUENCE,
        "older mutating sequence rejected");
}

static void atomicity_and_local_release(void)
{
    fan_hub_spi_endpoint_t endpoint;
    const fan_hub_spi_endpoint_config_t config = make_config();
    uint8_t request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t response[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t lease[4] = {0};
    uint8_t targets[FAN_HUB_SPI_TARGETS_REQUEST_SIZE] = {0};
    fan_hub_spi_frame_t decoded;
    fan_hub_spi_endpoint_effect_t effect;

    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "atomicity init");
    put_le32(lease, 500u);
    make_request(FAN_HUB_SPI_OP_SET_LEASE, 1u, lease, sizeof(lease), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 1000u, 1100u, NULL, response, NULL) == 0,
        "atomicity lease set");

    targets[0] = 0x03u;
    put_le32(&targets[4], 800u);
    put_le32(&targets[8], 5001u);
    make_request(FAN_HUB_SPI_OP_SET_TARGETS, 2u, targets, sizeof(targets), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 2000u, 2100u, NULL, response, &effect) == 0,
        "out-of-range target dispatch");
    CHECK(
        response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OUT_OF_RANGE,
        "out-of-range channel rejected");
    CHECK(endpoint.effective_target_rpm[0] == 1800u &&
          endpoint.effective_target_rpm[1] == 1900u,
          "multi-channel write is atomic");

    memset(targets, 0, sizeof(targets));
    targets[0] = 0x01u;
    make_request(FAN_HUB_SPI_OP_SET_TARGETS, 2u, targets, sizeof(targets), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 3000u, 3100u, NULL, response, &effect) == 0,
        "local target release dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK,
          "local target release accepted");
    CHECK(endpoint.effective_target_rpm[0] == 1800u,
          "zero target releases to standalone policy");
    CHECK(effect.target_update_mask == 0u,
          "unchanged local target generates no cross-core update");
}

static void expiry_and_revoke(void)
{
    fan_hub_spi_endpoint_t endpoint;
    const fan_hub_spi_endpoint_config_t config = make_config();
    uint8_t request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t response[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t lease[4] = {0};
    uint8_t targets[FAN_HUB_SPI_TARGETS_REQUEST_SIZE] = {0};
    fan_hub_spi_endpoint_effect_t effect;
    fan_hub_spi_frame_t decoded;

    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "expiry init");
    put_le32(lease, 500u);
    make_request(FAN_HUB_SPI_OP_SET_LEASE, 1u, lease, sizeof(lease), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 1000u, 1100u, NULL, response, &effect) == 0,
        "expiry lease set");

    targets[0] = 0x0fu;
    for (uint8_t channel = 0u; channel < FAN_HUB_SPI_CHANNELS; ++channel) {
        put_le32(&targets[4u + (size_t)channel * 4u], 1500u + (uint32_t)channel * 100u);
    }
    make_request(FAN_HUB_SPI_OP_SET_TARGETS, 2u, targets, sizeof(targets), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 2000u, 2100u, NULL, response, &effect) == 0,
        "expiry target set");
    CHECK(endpoint.remote_override_mask == 0x0fu, "four remote overrides active");

    CHECK(
        fan_hub_spi_endpoint_tick(&endpoint, UINT64_C(1500000), &effect) == 0,
        "lease expiry tick");
    CHECK(!endpoint.lease_active, "lease expired");
    CHECK(endpoint.remote_override_mask == 0u, "lease expiry clears overrides");
    CHECK(effect.target_update_mask == 0x0fu, "expiry restores all channels");
    CHECK(effect.target_rpm[0] == 1800u && effect.target_rpm[3] == 2100u,
          "expiry restores standalone targets");
    CHECK(effect.lease_state_changed, "expiry is reported to transport");

    /* Per the protocol spec only a nonzero target needs a lease; releasing a
       channel to its standalone target does not. */
    memset(targets, 0, sizeof(targets));
    targets[0] = 0x01u;
    make_request(FAN_HUB_SPI_OP_SET_TARGETS, 3u, targets, sizeof(targets), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, UINT64_C(1600000), UINT64_C(1600100),
            NULL, response, &effect) == 0,
        "release without lease dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK,
          "zero-target release accepted without a lease");
    CHECK(effect.target_update_mask == 0u && endpoint.effective_target_rpm[0] == 1800u,
          "release without lease keeps the standalone target");

    targets[0] = 0x03u;
    put_le32(&targets[8], 1600u);
    make_request(FAN_HUB_SPI_OP_SET_TARGETS, 4u, targets, sizeof(targets), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, UINT64_C(1700000), UINT64_C(1700100),
            NULL, response, &effect) == 0,
        "mixed release and target without lease dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_NO_LEASE,
          "any nonzero target still requires a lease");
    CHECK(effect.target_update_mask == 0u && endpoint.remote_override_mask == 0u,
          "rejected mixed request changes nothing");

    memset(lease, 0, sizeof(lease));
    make_request(FAN_HUB_SPI_OP_SET_LEASE, 5u, lease, sizeof(lease), request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, UINT64_C(2000000), UINT64_C(2000100),
            NULL, response, &effect) == 0,
        "lease revoke dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK,
          "lease revoke accepted");
    CHECK(!endpoint.lease_active, "revoked lease inactive");
}

static void time_malformed_and_unsupported(void)
{
    fan_hub_spi_endpoint_t endpoint;
    fan_hub_spi_endpoint_config_t config = make_config();
    uint8_t request[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t response[FAN_HUB_SPI_FRAME_SIZE];
    uint8_t time_request[8] = {0};
    fan_hub_spi_frame_t decoded;

    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "time init");
    make_request(
        FAN_HUB_SPI_OP_TIME_EXCHANGE,
        1u,
        time_request,
        sizeof(time_request),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 123456u, 123789u, NULL, response, NULL) == 0,
        "time exchange dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_OK,
          "time exchange status");
    CHECK(decoded.payload_length == FAN_HUB_SPI_TIME_RESPONSE_SIZE,
          "time exchange response size");
    CHECK(decoded.payload[1] == 0x40u && decoded.payload[2] == 0xe2u,
          "hub receive timestamp");
    CHECK(decoded.payload[9] == 0x8du && decoded.payload[10] == 0xe3u,
          "hub response-ready timestamp");

    request[20] ^= 1u;
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 124000u, 124100u, NULL, response, NULL) ==
            FAN_HUB_SPI_ENDPOINT_ERR_FRAME,
        "malformed frame rejected");

    config.capabilities &= ~FAN_HUB_SPI_CAP_TIME_EXCHANGE;
    CHECK(fan_hub_spi_endpoint_init(&endpoint, &config) == 0, "no-time-cap init");
    make_request(
        FAN_HUB_SPI_OP_TIME_EXCHANGE,
        2u,
        time_request,
        sizeof(time_request),
        request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 125000u, 125100u, NULL, response, NULL) == 0,
        "unsupported time exchange dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_UNSUPPORTED,
          "time exchange capability enforced");

    make_request(FAN_HUB_SPI_OP_SET_PROFILE, 1u, NULL, 0u, request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 126000u, 126100u, NULL, response, NULL) == 0,
        "profile dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_UNSUPPORTED,
          "unimplemented profile reports unsupported");
    make_request(0xf0u, 2u, NULL, 0u, request);
    CHECK(
        fan_hub_spi_endpoint_process(
            &endpoint, request, 127000u, 127100u, NULL, response, NULL) == 0,
        "unknown opcode dispatch");
    CHECK(response_status(response, &decoded) == FAN_HUB_SPI_STATUS_UNSUPPORTED,
          "unknown opcode reports unsupported");
}

static void invalid_configuration(void)
{
    fan_hub_spi_endpoint_t endpoint;
    fan_hub_spi_endpoint_config_t config = make_config();

    config.minimum_lease_ms = 6000u;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "inverted lease bounds rejected");
    config = make_config();
    config.standalone_target_rpm[0] = 7000u;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "standalone target range checked");
    config = make_config();
    config.capabilities &= ~FAN_HUB_SPI_CAP_FINITE_LEASE;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "remote targets cannot be advertised without finite leases");
    config = make_config();
    config.channel_count = 5u;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "channel count bounded");
    config = make_config();
    config.capabilities |= FAN_HUB_SPI_CAP_SET_PROFILE;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "unimplemented profile capability cannot be advertised");
    config = make_config();
    config.minimum_target_rpm[2] = 0u;
    config.maximum_target_rpm[2] = 0u;
    config.standalone_target_rpm[2] = 0u;
    CHECK(
        fan_hub_spi_endpoint_init(&endpoint, &config) ==
            FAN_HUB_SPI_ENDPOINT_ERR_CONFIG,
        "target capability requires characterized bounds on every channel");
}

int main(void)
{
    hello_and_status();
    lease_targets_and_idempotency();
    atomicity_and_local_release();
    expiry_and_revoke();
    time_malformed_and_unsupported();
    invalid_configuration();

    if (failures != 0u) {
        fprintf(stderr, "%u fan-hub SPI endpoint test(s) failed\n", failures);
        return 1;
    }
    puts("all fan-hub SPI endpoint tests passed");
    return 0;
}
