#include "fan_hub_spi_endpoint.h"

#include <string.h>

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static void write_le16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void write_le32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static void write_le64(uint8_t *p, uint64_t value)
{
    for (unsigned i = 0u; i < 8u; ++i) {
        p[i] = (uint8_t)(value >> (i * 8u));
    }
}

static uint32_t lease_remaining_ms(const fan_hub_spi_endpoint_t *endpoint, uint64_t now_us)
{
    if (!endpoint->lease_active || now_us >= endpoint->lease_expires_at_us) {
        return 0u;
    }

    const uint64_t remaining_us = endpoint->lease_expires_at_us - now_us;
    const uint64_t remaining_ms =
        remaining_us / UINT64_C(1000) +
        ((remaining_us % UINT64_C(1000)) != 0u ? UINT64_C(1) : UINT64_C(0));

    return remaining_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)remaining_ms;
}

static void effect_clear(fan_hub_spi_endpoint_effect_t *effect)
{
    if (effect != NULL) {
        memset(effect, 0, sizeof(*effect));
    }
}

static void effect_target(
    fan_hub_spi_endpoint_effect_t *effect,
    uint8_t channel,
    uint32_t target_rpm)
{
    if (effect != NULL) {
        effect->target_update_mask |= (uint8_t)(UINT8_C(1) << channel);
        effect->target_rpm[channel] = target_rpm;
    }
}

static void expire_lease(
    fan_hub_spi_endpoint_t *endpoint,
    uint64_t now_us,
    fan_hub_spi_endpoint_effect_t *effect)
{
    if (!endpoint->lease_active || now_us < endpoint->lease_expires_at_us) {
        return;
    }

    endpoint->lease_active = false;
    endpoint->lease_expires_at_us = 0u;

    for (uint8_t channel = 0u; channel < endpoint->config.channel_count; ++channel) {
        const uint8_t bit = (uint8_t)(UINT8_C(1) << channel);
        if ((endpoint->remote_override_mask & bit) != 0u) {
            endpoint->effective_target_rpm[channel] =
                endpoint->config.standalone_target_rpm[channel];
            effect_target(effect, channel, endpoint->effective_target_rpm[channel]);
        }
        endpoint->remote_target_rpm[channel] = 0u;
    }

    endpoint->remote_override_mask = 0u;
    if (effect != NULL) {
        effect->lease_state_changed = true;
        effect->lease_active = false;
        effect->lease_remaining_ms = 0u;
    }
}

static int encode_response(
    const fan_hub_spi_frame_t *request,
    const uint8_t *payload,
    uint16_t payload_length,
    uint8_t response_wire[FAN_HUB_SPI_FRAME_SIZE])
{
    fan_hub_spi_frame_t response = {
        .kind = FAN_HUB_SPI_KIND_RESPONSE,
        .opcode = request->opcode,
        .flags = 0u,
        .sequence = request->sequence,
        .payload_length = payload_length
    };

    if (payload_length > FAN_HUB_SPI_MAX_PAYLOAD ||
        (payload_length != 0u && payload == NULL)) {
        return FAN_HUB_SPI_ENDPOINT_ERR_ARGUMENT;
    }
    if (payload_length != 0u) {
        memcpy(response.payload, payload, payload_length);
    }
    return fan_hub_spi_encode(&response, response_wire) == FAN_HUB_SPI_OK
        ? FAN_HUB_SPI_ENDPOINT_OK
        : FAN_HUB_SPI_ENDPOINT_ERR_FRAME;
}

static int encode_status_only(
    const fan_hub_spi_frame_t *request,
    fan_hub_spi_status_t status,
    uint8_t response_wire[FAN_HUB_SPI_FRAME_SIZE])
{
    const uint8_t payload[1] = {(uint8_t)status};
    return encode_response(request, payload, sizeof(payload), response_wire);
}

static bool is_mutating_opcode(uint8_t opcode)
{
    return opcode == FAN_HUB_SPI_OP_SET_TARGETS ||
           opcode == FAN_HUB_SPI_OP_SET_LEASE ||
           opcode == FAN_HUB_SPI_OP_SET_PROFILE ||
           opcode == FAN_HUB_SPI_OP_COMMIT_APPLY;
}

static fan_hub_spi_status_t dispatch_hello(
    const fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_frame_t *request,
    uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD],
    uint16_t *payload_length)
{
    if (request->payload_length != 0u) {
        return FAN_HUB_SPI_STATUS_BAD_REQUEST;
    }

    write_le64(&payload[1], endpoint->config.session_id);
    memcpy(&payload[9], endpoint->config.base_mac, sizeof(endpoint->config.base_mac));
    write_le16(&payload[15], endpoint->config.board_profile_id);
    write_le32(&payload[17], endpoint->config.firmware_version);
    payload[21] = endpoint->config.channel_count;
    write_le32(&payload[22], endpoint->config.capabilities);
    write_le32(&payload[26], endpoint->config.minimum_lease_ms);
    write_le32(&payload[30], endpoint->config.maximum_lease_ms);
    write_le32(&payload[34], endpoint->last_mutating_sequence);
    payload[38] = endpoint->has_last_mutating_request ? 1u : 0u;
    *payload_length = FAN_HUB_SPI_HELLO_RESPONSE_SIZE;
    return FAN_HUB_SPI_STATUS_OK;
}

static fan_hub_spi_status_t dispatch_status(
    const fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_frame_t *request,
    uint64_t now_us,
    const fan_hub_spi_telemetry_t *telemetry,
    uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD],
    uint16_t *payload_length)
{
    if (request->payload_length != FAN_HUB_SPI_STATUS_REQUEST_SIZE) {
        return FAN_HUB_SPI_STATUS_BAD_REQUEST;
    }

    const uint8_t channel = request->payload[0];
    if (channel >= endpoint->config.channel_count) {
        return FAN_HUB_SPI_STATUS_OUT_OF_RANGE;
    }

    const fan_hub_spi_channel_status_t *status =
        telemetry != NULL ? &telemetry->channel[channel] : NULL;

    payload[1] = channel;
    payload[2] = status != NULL
        ? status->controller_state
        : FAN_HUB_SPI_CONTROLLER_UNKNOWN;
    payload[3] = status != NULL
        ? (uint8_t)(status->validity_flags &
                    (FAN_HUB_SPI_VALID_RPM | FAN_HUB_SPI_VALID_PHASE))
        : 0u;
    if (status != NULL) {
        write_le16(&payload[4], status->fault_flags);
        write_le32(&payload[10], status->measured_rpm);
        write_le16(&payload[14], status->commanded_duty_bp);
        write_le32(&payload[16], (uint32_t)status->phase_error_us);
    }
    write_le32(&payload[6], endpoint->effective_target_rpm[channel]);
    write_le32(&payload[20], lease_remaining_ms(endpoint, now_us));
    *payload_length = FAN_HUB_SPI_STATUS_RESPONSE_SIZE;
    return FAN_HUB_SPI_STATUS_OK;
}

static fan_hub_spi_status_t dispatch_set_targets(
    fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_frame_t *request,
    uint64_t now_us,
    uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD],
    uint16_t *payload_length,
    fan_hub_spi_endpoint_effect_t *effect)
{
    if (request->payload_length != FAN_HUB_SPI_TARGETS_REQUEST_SIZE) {
        return FAN_HUB_SPI_STATUS_BAD_REQUEST;
    }

    const uint8_t channel_mask = request->payload[0];
    const uint8_t valid_mask =
        (uint8_t)((UINT8_C(1) << endpoint->config.channel_count) - 1u);
    if (channel_mask == 0u ||
        (channel_mask & (uint8_t)~valid_mask) != 0u ||
        request->payload[1] != 0u ||
        request->payload[2] != 0u ||
        request->payload[3] != 0u) {
        return FAN_HUB_SPI_STATUS_BAD_REQUEST;
    }
    if ((endpoint->config.capabilities & FAN_HUB_SPI_CAP_SET_TARGETS) == 0u) {
        return FAN_HUB_SPI_STATUS_UNSUPPORTED;
    }
    /* Only a nonzero target needs a lease (FAN_HUB_SPI_PROTOCOL.md, SET_TARGETS).
       Releasing a channel to its standalone target is always allowed. */
    bool any_nonzero_target = false;
    for (uint8_t channel = 0u; channel < FAN_HUB_SPI_CHANNELS; ++channel) {
        if (read_le32(&request->payload[4u + (size_t)channel * 4u]) != 0u) {
            any_nonzero_target = true;
        }
    }
    if (any_nonzero_target &&
        (!endpoint->lease_active || now_us >= endpoint->lease_expires_at_us)) {
        return FAN_HUB_SPI_STATUS_NO_LEASE;
    }

    uint32_t requested[FAN_HUB_SPI_CHANNELS] = {0u};
    for (uint8_t channel = 0u; channel < FAN_HUB_SPI_CHANNELS; ++channel) {
        requested[channel] =
            read_le32(&request->payload[4u + (size_t)channel * 4u]);
        const bool selected =
            (channel_mask & (uint8_t)(UINT8_C(1) << channel)) != 0u;

        if (!selected && requested[channel] != 0u) {
            return FAN_HUB_SPI_STATUS_BAD_REQUEST;
        }
        if (selected && requested[channel] != 0u) {
            const uint32_t minimum = endpoint->config.minimum_target_rpm[channel];
            const uint32_t maximum = endpoint->config.maximum_target_rpm[channel];
            if (minimum == 0u || maximum == 0u ||
                requested[channel] < minimum || requested[channel] > maximum) {
                return FAN_HUB_SPI_STATUS_OUT_OF_RANGE;
            }
        }
    }

    for (uint8_t channel = 0u; channel < endpoint->config.channel_count; ++channel) {
        const uint8_t bit = (uint8_t)(UINT8_C(1) << channel);
        if ((channel_mask & bit) == 0u) {
            continue;
        }

        const uint32_t old_target = endpoint->effective_target_rpm[channel];
        if (requested[channel] == 0u) {
            endpoint->remote_override_mask &= (uint8_t)~bit;
            endpoint->remote_target_rpm[channel] = 0u;
            endpoint->effective_target_rpm[channel] =
                endpoint->config.standalone_target_rpm[channel];
        } else {
            endpoint->remote_override_mask |= bit;
            endpoint->remote_target_rpm[channel] = requested[channel];
            endpoint->effective_target_rpm[channel] = requested[channel];
        }
        if (old_target != endpoint->effective_target_rpm[channel]) {
            effect_target(effect, channel, endpoint->effective_target_rpm[channel]);
        }
    }

    payload[1] = channel_mask;
    *payload_length = FAN_HUB_SPI_TARGETS_RESPONSE_SIZE;
    return FAN_HUB_SPI_STATUS_OK;
}

static fan_hub_spi_status_t dispatch_set_lease(
    fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_frame_t *request,
    uint64_t now_us,
    uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD],
    uint16_t *payload_length,
    fan_hub_spi_endpoint_effect_t *effect)
{
    if (request->payload_length != FAN_HUB_SPI_LEASE_REQUEST_SIZE) {
        return FAN_HUB_SPI_STATUS_BAD_REQUEST;
    }
    if ((endpoint->config.capabilities & FAN_HUB_SPI_CAP_FINITE_LEASE) == 0u ||
        endpoint->config.minimum_lease_ms == 0u ||
        endpoint->config.maximum_lease_ms == 0u) {
        return FAN_HUB_SPI_STATUS_UNSUPPORTED;
    }

    const uint32_t duration_ms = read_le32(request->payload);
    if (duration_ms != 0u &&
        (duration_ms < endpoint->config.minimum_lease_ms ||
         duration_ms > endpoint->config.maximum_lease_ms)) {
        return FAN_HUB_SPI_STATUS_OUT_OF_RANGE;
    }

    if (duration_ms == 0u) {
        endpoint->lease_active = false;
        endpoint->lease_expires_at_us = 0u;
        for (uint8_t channel = 0u; channel < endpoint->config.channel_count; ++channel) {
            const uint8_t bit = (uint8_t)(UINT8_C(1) << channel);
            const uint32_t old_target = endpoint->effective_target_rpm[channel];
            if ((endpoint->remote_override_mask & bit) != 0u) {
                endpoint->effective_target_rpm[channel] =
                    endpoint->config.standalone_target_rpm[channel];
                if (old_target != endpoint->effective_target_rpm[channel]) {
                    effect_target(effect, channel, endpoint->effective_target_rpm[channel]);
                }
            }
            endpoint->remote_target_rpm[channel] = 0u;
        }
        endpoint->remote_override_mask = 0u;
    } else {
        const uint64_t duration_us = (uint64_t)duration_ms * UINT64_C(1000);
        if (UINT64_MAX - now_us < duration_us) {
            return FAN_HUB_SPI_STATUS_OUT_OF_RANGE;
        }
        endpoint->lease_active = true;
        endpoint->lease_expires_at_us = now_us + duration_us;
    }

    if (effect != NULL) {
        effect->lease_state_changed = true;
        effect->lease_active = endpoint->lease_active;
        effect->lease_remaining_ms = lease_remaining_ms(endpoint, now_us);
    }

    payload[1] = endpoint->lease_active ? 1u : 0u;
    write_le32(&payload[2], lease_remaining_ms(endpoint, now_us));
    *payload_length = FAN_HUB_SPI_LEASE_RESPONSE_SIZE;
    return FAN_HUB_SPI_STATUS_OK;
}

int fan_hub_spi_endpoint_init(
    fan_hub_spi_endpoint_t *endpoint,
    const fan_hub_spi_endpoint_config_t *config)
{
    if (endpoint == NULL || config == NULL) {
        return FAN_HUB_SPI_ENDPOINT_ERR_ARGUMENT;
    }
    if (config->channel_count == 0u ||
        config->channel_count > FAN_HUB_SPI_CHANNELS ||
        (config->capabilities & ~FAN_HUB_SPI_CAP_IMPLEMENTED_MASK) != 0u) {
        return FAN_HUB_SPI_ENDPOINT_ERR_CONFIG;
    }
    if ((config->minimum_lease_ms == 0u) != (config->maximum_lease_ms == 0u) ||
        config->minimum_lease_ms > config->maximum_lease_ms) {
        return FAN_HUB_SPI_ENDPOINT_ERR_CONFIG;
    }
    if ((config->capabilities & FAN_HUB_SPI_CAP_SET_TARGETS) != 0u &&
        ((config->capabilities & FAN_HUB_SPI_CAP_FINITE_LEASE) == 0u ||
         config->minimum_lease_ms == 0u ||
         config->maximum_lease_ms == 0u)) {
        return FAN_HUB_SPI_ENDPOINT_ERR_CONFIG;
    }
    if ((config->capabilities & FAN_HUB_SPI_CAP_FINITE_LEASE) != 0u &&
        (config->minimum_lease_ms == 0u || config->maximum_lease_ms == 0u)) {
        return FAN_HUB_SPI_ENDPOINT_ERR_CONFIG;
    }

    for (uint8_t channel = 0u; channel < config->channel_count; ++channel) {
        const uint32_t minimum = config->minimum_target_rpm[channel];
        const uint32_t maximum = config->maximum_target_rpm[channel];
        const uint32_t standalone = config->standalone_target_rpm[channel];

        if ((minimum == 0u) != (maximum == 0u) ||
            (maximum != 0u && minimum > maximum) ||
            (maximum == 0u && standalone != 0u) ||
            (standalone != 0u &&
             (standalone < minimum || standalone > maximum)) ||
            ((config->capabilities & FAN_HUB_SPI_CAP_SET_TARGETS) != 0u &&
             (minimum == 0u || maximum == 0u))) {
            return FAN_HUB_SPI_ENDPOINT_ERR_CONFIG;
        }
    }

    memset(endpoint, 0, sizeof(*endpoint));
    endpoint->config = *config;
    for (uint8_t channel = 0u; channel < config->channel_count; ++channel) {
        endpoint->effective_target_rpm[channel] =
            config->standalone_target_rpm[channel];
    }
    return FAN_HUB_SPI_ENDPOINT_OK;
}

int fan_hub_spi_endpoint_tick(
    fan_hub_spi_endpoint_t *endpoint,
    uint64_t now_us,
    fan_hub_spi_endpoint_effect_t *effect)
{
    if (endpoint == NULL) {
        return FAN_HUB_SPI_ENDPOINT_ERR_ARGUMENT;
    }
    effect_clear(effect);
    expire_lease(endpoint, now_us, effect);
    return FAN_HUB_SPI_ENDPOINT_OK;
}

int fan_hub_spi_endpoint_process(
    fan_hub_spi_endpoint_t *endpoint,
    const uint8_t request_wire[FAN_HUB_SPI_FRAME_SIZE],
    uint64_t request_received_us,
    uint64_t response_ready_us,
    const fan_hub_spi_telemetry_t *telemetry,
    uint8_t response_wire[FAN_HUB_SPI_FRAME_SIZE],
    fan_hub_spi_endpoint_effect_t *effect)
{
    fan_hub_spi_frame_t request;
    uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD] = {0u};
    uint16_t payload_length = 1u;
    fan_hub_spi_status_t status = FAN_HUB_SPI_STATUS_UNSUPPORTED;

    if (endpoint == NULL || request_wire == NULL || response_wire == NULL) {
        return FAN_HUB_SPI_ENDPOINT_ERR_ARGUMENT;
    }
    effect_clear(effect);
    memset(response_wire, 0, FAN_HUB_SPI_FRAME_SIZE);

    if (response_ready_us < request_received_us) {
        return FAN_HUB_SPI_ENDPOINT_ERR_TIME;
    }
    if (fan_hub_spi_decode(request_wire, &request) != FAN_HUB_SPI_OK ||
        request.kind != FAN_HUB_SPI_KIND_REQUEST) {
        return FAN_HUB_SPI_ENDPOINT_ERR_FRAME;
    }

    expire_lease(endpoint, response_ready_us, effect);

    if (is_mutating_opcode(request.opcode) && endpoint->has_last_mutating_request) {
        if (request.sequence == endpoint->last_mutating_sequence) {
            if (memcmp(
                    request_wire,
                    endpoint->last_mutating_request,
                    FAN_HUB_SPI_FRAME_SIZE) == 0) {
                memcpy(
                    response_wire,
                    endpoint->last_mutating_response,
                    FAN_HUB_SPI_FRAME_SIZE);
                return FAN_HUB_SPI_ENDPOINT_OK;
            }
            return encode_status_only(
                &request,
                FAN_HUB_SPI_STATUS_CONFLICT,
                response_wire);
        }
        if (request.sequence < endpoint->last_mutating_sequence) {
            return encode_status_only(
                &request,
                FAN_HUB_SPI_STATUS_STALE_SEQUENCE,
                response_wire);
        }
    }

    switch (request.opcode) {
    case FAN_HUB_SPI_OP_NOP:
        status = request.payload_length == 0u
            ? FAN_HUB_SPI_STATUS_OK
            : FAN_HUB_SPI_STATUS_BAD_REQUEST;
        break;
    case FAN_HUB_SPI_OP_HELLO:
        status = dispatch_hello(
            endpoint, &request, payload, &payload_length);
        break;
    case FAN_HUB_SPI_OP_GET_STATUS:
        if ((endpoint->config.capabilities & FAN_HUB_SPI_CAP_GET_STATUS) == 0u) {
            status = FAN_HUB_SPI_STATUS_UNSUPPORTED;
        } else {
            status = dispatch_status(
                endpoint,
                &request,
                response_ready_us,
                telemetry,
                payload,
                &payload_length);
        }
        break;
    case FAN_HUB_SPI_OP_SET_TARGETS:
        status = dispatch_set_targets(
            endpoint,
            &request,
            response_ready_us,
            payload,
            &payload_length,
            effect);
        break;
    case FAN_HUB_SPI_OP_SET_LEASE:
        status = dispatch_set_lease(
            endpoint,
            &request,
            response_ready_us,
            payload,
            &payload_length,
            effect);
        break;
    case FAN_HUB_SPI_OP_TIME_EXCHANGE:
        if ((endpoint->config.capabilities & FAN_HUB_SPI_CAP_TIME_EXCHANGE) == 0u) {
            status = FAN_HUB_SPI_STATUS_UNSUPPORTED;
        } else if (request.payload_length != FAN_HUB_SPI_TIME_REQUEST_SIZE) {
            status = FAN_HUB_SPI_STATUS_BAD_REQUEST;
        } else {
            write_le64(&payload[1], request_received_us);
            write_le64(&payload[9], response_ready_us);
            payload_length = FAN_HUB_SPI_TIME_RESPONSE_SIZE;
            status = FAN_HUB_SPI_STATUS_OK;
        }
        break;
    default:
        status = FAN_HUB_SPI_STATUS_UNSUPPORTED;
        break;
    }

    payload[0] = (uint8_t)status;
    if (encode_response(&request, payload, payload_length, response_wire) !=
        FAN_HUB_SPI_ENDPOINT_OK) {
        return FAN_HUB_SPI_ENDPOINT_ERR_FRAME;
    }

    if (is_mutating_opcode(request.opcode) && status == FAN_HUB_SPI_STATUS_OK) {
        endpoint->has_last_mutating_request = true;
        endpoint->last_mutating_sequence = request.sequence;
        memcpy(
            endpoint->last_mutating_request,
            request_wire,
            FAN_HUB_SPI_FRAME_SIZE);
        memcpy(
            endpoint->last_mutating_response,
            response_wire,
            FAN_HUB_SPI_FRAME_SIZE);
    }

    if (effect != NULL) {
        effect->lease_active = endpoint->lease_active;
        effect->lease_remaining_ms =
            lease_remaining_ms(endpoint, response_ready_us);
    }
    return FAN_HUB_SPI_ENDPOINT_OK;
}
