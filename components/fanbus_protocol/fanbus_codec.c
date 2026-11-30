#include "fanbus_v1.h"

#include <string.h>

#define FANBUS_COBS_BODY_CAPACITY (FANBUS_MAX_WIRE_SIZE - 1u)

uint16_t fanbus_crc16(const uint8_t *data, size_t length)
{
    uint16_t crc = 0xFFFFu;

    if (data == NULL && length != 0u) {
        return 0u;
    }

    for (size_t i = 0; i < length; ++i) {
        crc ^= (uint16_t)((uint16_t)data[i] << 8);
        for (unsigned bit = 0; bit < 8u; ++bit) {
            crc = (crc & 0x8000u) != 0u
                ? (uint16_t)((uint16_t)(crc << 1) ^ 0x1021u)
                : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

static int cobs_encode(const uint8_t *input, size_t input_length,
                       uint8_t *output, size_t output_capacity)
{
    size_t read_index = 0u;
    size_t write_index = 1u;
    size_t code_index = 0u;
    uint8_t code = 1u;

    if (input == NULL || output == NULL || output_capacity == 0u) {
        return -1;
    }

    while (read_index < input_length) {
        const uint8_t value = input[read_index++];
        if (value == 0u) {
            if (code_index >= output_capacity || write_index >= output_capacity) {
                return -2;
            }
            output[code_index] = code;
            code_index = write_index++;
            code = 1u;
        } else {
            if (write_index >= output_capacity) {
                return -2;
            }
            output[write_index++] = value;
            ++code;
            if (code == 0xFFu) {
                output[code_index] = code;
                code_index = write_index;
                if (write_index >= output_capacity) {
                    return -2;
                }
                ++write_index;
                code = 1u;
            }
        }
    }

    if (code_index >= output_capacity) {
        return -2;
    }
    output[code_index] = code;
    return (int)write_index;
}

static int cobs_decode(const uint8_t *input, size_t input_length,
                       uint8_t *output, size_t output_capacity)
{
    size_t read_index = 0u;
    size_t write_index = 0u;

    if (input == NULL || output == NULL || input_length == 0u) {
        return -1;
    }

    while (read_index < input_length) {
        const uint8_t code = input[read_index++];
        if (code == 0u) {
            return -3;
        }

        const size_t copy_count = (size_t)code - 1u;
        if (copy_count > input_length - read_index) {
            return -3;
        }
        if (copy_count > output_capacity - write_index) {
            return -2;
        }
        if (copy_count != 0u) {
            memcpy(output + write_index, input + read_index, copy_count);
            read_index += copy_count;
            write_index += copy_count;
        }

        if (code != 0xFFu && read_index < input_length) {
            if (write_index >= output_capacity) {
                return -2;
            }
            output[write_index++] = 0u;
        }
    }

    return (int)write_index;
}

int fanbus_encode(const fanbus_frame_t *frame, uint8_t *wire, size_t wire_capacity)
{
    uint8_t decoded[FANBUS_MAX_DECODED_SIZE];
    uint8_t encoded[FANBUS_COBS_BODY_CAPACITY];
    size_t decoded_length;
    int encoded_length;

    if (frame == NULL || wire == NULL) {
        return -1;
    }
    if (frame->version != FANBUS_PROTOCOL_VERSION ||
        frame->payload_length > FANBUS_MAX_PAYLOAD) {
        return -3;
    }

    decoded[0] = frame->version;
    decoded[1] = frame->type;
    decoded[2] = frame->source;
    decoded[3] = frame->destination;
    decoded[4] = (uint8_t)(frame->sequence & 0xFFu);
    decoded[5] = (uint8_t)(frame->sequence >> 8);
    decoded[6] = frame->payload_length;
    if (frame->payload_length != 0u) {
        memcpy(decoded + FANBUS_HEADER_SIZE, frame->payload, frame->payload_length);
    }

    decoded_length = FANBUS_HEADER_SIZE + frame->payload_length;
    const uint16_t crc = fanbus_crc16(decoded, decoded_length);
    decoded[decoded_length++] = (uint8_t)(crc & 0xFFu);
    decoded[decoded_length++] = (uint8_t)(crc >> 8);

    encoded_length = cobs_encode(decoded, decoded_length, encoded, sizeof(encoded));
    if (encoded_length < 0) {
        return encoded_length;
    }
    if ((size_t)encoded_length + 1u > wire_capacity) {
        return -2;
    }

    memcpy(wire, encoded, (size_t)encoded_length);
    wire[encoded_length] = 0u;
    return encoded_length + 1;
}

int fanbus_decode(const uint8_t *encoded, size_t encoded_length, fanbus_frame_t *frame)
{
    uint8_t decoded[FANBUS_MAX_DECODED_SIZE];
    int decoded_length;
    uint8_t payload_length;
    uint16_t stored_crc;
    uint16_t computed_crc;

    if (encoded == NULL || frame == NULL || encoded_length == 0u) {
        return -1;
    }
    if (encoded_length > FANBUS_COBS_BODY_CAPACITY) {
        return -2;
    }

    decoded_length = cobs_decode(encoded, encoded_length, decoded, sizeof(decoded));
    if (decoded_length < 0) {
        return decoded_length;
    }
    if ((size_t)decoded_length < FANBUS_HEADER_SIZE + FANBUS_CRC_SIZE) {
        return -3;
    }

    payload_length = decoded[6];
    if (payload_length > FANBUS_MAX_PAYLOAD ||
        (size_t)decoded_length != FANBUS_HEADER_SIZE + payload_length + FANBUS_CRC_SIZE) {
        return -4;
    }
    if (decoded[0] != FANBUS_PROTOCOL_VERSION) {
        return -5;
    }

    stored_crc = (uint16_t)decoded[decoded_length - 2] |
                 (uint16_t)((uint16_t)decoded[decoded_length - 1] << 8);
    computed_crc = fanbus_crc16(decoded, (size_t)decoded_length - FANBUS_CRC_SIZE);
    if (stored_crc != computed_crc) {
        return -6;
    }

    frame->version = decoded[0];
    frame->type = decoded[1];
    frame->source = decoded[2];
    frame->destination = decoded[3];
    frame->sequence = (uint16_t)decoded[4] | (uint16_t)((uint16_t)decoded[5] << 8);
    frame->payload_length = payload_length;
    if (payload_length != 0u) {
        memcpy(frame->payload, decoded + FANBUS_HEADER_SIZE, payload_length);
    }
    return 0;
}
