#include "fanbus_v1.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(condition, message) do { \
    if (!(condition)) { \
        fprintf(stderr, "FAIL: %s\n", message); \
        ++failures; \
    } \
} while (0)

static void test_known_crc(void)
{
    static const uint8_t sample[] = "123456789";
    CHECK(fanbus_crc16(sample, sizeof(sample) - 1u) == 0x29B1u,
          "CRC-16/CCITT-FALSE known vector");
}

static void test_round_trip(void)
{
    fanbus_frame_t input = {
        .version = FANBUS_PROTOCOL_VERSION,
        .type = FANBUS_MSG_SET_PWM,
        .source = FANBUS_MASTER_ADDRESS,
        .destination = 7u,
        .sequence = 0x1234u,
        .payload_length = 3u,
        .payload = {0u, 0x10u, 0x27u}
    };
    fanbus_frame_t output;
    uint8_t wire[FANBUS_MAX_WIRE_SIZE];
    const int length = fanbus_encode(&input, wire, sizeof(wire));
    CHECK(length > 1, "encode succeeds");
    CHECK(wire[length - 1] == 0u, "wire frame has delimiter");
    CHECK(memchr(wire, 0, (size_t)length - 1u) == NULL, "COBS body has no zero");
    CHECK(fanbus_decode(wire, (size_t)length - 1u, &output) == 0, "decode succeeds");
    CHECK(output.version == input.version, "version round trip");
    CHECK(output.type == input.type, "type round trip");
    CHECK(output.source == input.source, "source round trip");
    CHECK(output.destination == input.destination, "destination round trip");
    CHECK(output.sequence == input.sequence, "sequence round trip");
    CHECK(output.payload_length == input.payload_length, "payload length round trip");
    CHECK(memcmp(output.payload, input.payload, input.payload_length) == 0,
          "payload round trip");
}

static void test_max_payload(void)
{
    fanbus_frame_t input = {
        .version = FANBUS_PROTOCOL_VERSION,
        .type = FANBUS_MSG_PING,
        .source = 0u,
        .destination = 254u,
        .sequence = 65535u,
        .payload_length = FANBUS_MAX_PAYLOAD
    };
    fanbus_frame_t output;
    uint8_t wire[FANBUS_MAX_WIRE_SIZE];
    for (size_t i = 0; i < FANBUS_MAX_PAYLOAD; ++i) {
        input.payload[i] = (uint8_t)(i % 4u);
    }
    const int length = fanbus_encode(&input, wire, sizeof(wire));
    CHECK(length > 1, "maximum payload encodes");
    CHECK(fanbus_decode(wire, (size_t)length - 1u, &output) == 0,
          "maximum payload decodes");
    CHECK(output.payload_length == FANBUS_MAX_PAYLOAD, "maximum payload length preserved");
    CHECK(memcmp(output.payload, input.payload, FANBUS_MAX_PAYLOAD) == 0,
          "maximum payload preserved");
}

static void test_bad_crc_rejected(void)
{
    fanbus_frame_t input = {
        .version = FANBUS_PROTOCOL_VERSION,
        .type = FANBUS_MSG_PING,
        .source = 0u,
        .destination = 1u,
        .sequence = 9u,
        .payload_length = 0u
    };
    fanbus_frame_t output;
    uint8_t wire[FANBUS_MAX_WIRE_SIZE];
    const int length = fanbus_encode(&input, wire, sizeof(wire));
    CHECK(length > 1, "test frame encodes");
    wire[length - 2] ^= 0x40u;
    CHECK(fanbus_decode(wire, (size_t)length - 1u, &output) != 0,
          "corrupted frame rejected");
}

static void test_truncated_and_invalid_inputs(void)
{
    fanbus_frame_t output;
    const uint8_t truncated[] = {2u, 1u};
    CHECK(fanbus_decode(truncated, sizeof(truncated), &output) != 0,
          "truncated frame rejected");
    CHECK(fanbus_decode(NULL, 0u, &output) != 0, "null/empty input rejected");
}

int main(void)
{
    test_known_crc();
    test_round_trip();
    test_max_payload();
    test_bad_crc_rejected();
    test_truncated_and_invalid_inputs();
    if (failures != 0) {
        fprintf(stderr, "%d codec test(s) failed\n", failures);
        return 1;
    }
    puts("all fanbus C codec tests passed");
    return 0;
}
