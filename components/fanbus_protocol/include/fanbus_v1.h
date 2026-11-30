#ifndef FANBUS_V1_H
#define FANBUS_V1_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FANBUS_PROTOCOL_VERSION 1u
#define FANBUS_MASTER_ADDRESS 0u
#define FANBUS_BROADCAST_ADDRESS 255u
#define FANBUS_MAX_NODE_ADDRESS 254u
#define FANBUS_MAX_PAYLOAD 32u
#define FANBUS_HEADER_SIZE 7u
#define FANBUS_CRC_SIZE 2u
#define FANBUS_MAX_DECODED_SIZE (FANBUS_HEADER_SIZE + FANBUS_MAX_PAYLOAD + FANBUS_CRC_SIZE)
#define FANBUS_MAX_COBS_SIZE (FANBUS_MAX_DECODED_SIZE + 1u)
#define FANBUS_MAX_WIRE_SIZE (FANBUS_MAX_COBS_SIZE + 1u)

enum fanbus_message_type {
    FANBUS_MSG_PING = 0x01,
    FANBUS_MSG_SET_PWM = 0x02,
    FANBUS_MSG_GET_STATUS = 0x03,
    FANBUS_MSG_HEARTBEAT = 0x04,
    FANBUS_MSG_PONG = 0x81,
    FANBUS_MSG_SET_PWM_ACK = 0x82,
    FANBUS_MSG_STATUS = 0x83,
    FANBUS_MSG_HEARTBEAT_ACK = 0x84,
    FANBUS_MSG_ERROR = 0xFF
};

enum fanbus_status_flag {
    FANBUS_STATUS_WATCHDOG_FALLBACK = 1u << 0
};

typedef struct {
    uint8_t version;
    uint8_t type;
    uint8_t source;
    uint8_t destination;
    uint16_t sequence;
    uint8_t payload_length;
    uint8_t payload[FANBUS_MAX_PAYLOAD];
} fanbus_frame_t;

/* Encode one frame; the returned length includes the 0x00 stream delimiter.
 * Returns a positive byte count or a negative error code. */
int fanbus_encode(const fanbus_frame_t *frame, uint8_t *wire, size_t wire_capacity);

/* Decode one COBS body without its trailing 0x00 delimiter.
 * Returns 0 on success or a negative error code. */
int fanbus_decode(const uint8_t *encoded, size_t encoded_length, fanbus_frame_t *frame);

uint16_t fanbus_crc16(const uint8_t *data, size_t length);

#ifdef __cplusplus
}
#endif

#endif
