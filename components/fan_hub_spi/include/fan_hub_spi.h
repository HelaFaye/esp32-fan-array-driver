#ifndef FAN_HUB_SPI_H
#define FAN_HUB_SPI_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FAN_HUB_SPI_FRAME_SIZE 64u
#define FAN_HUB_SPI_HEADER_SIZE 12u
#define FAN_HUB_SPI_MAX_PAYLOAD 50u
#define FAN_HUB_SPI_CRC_OFFSET 62u
#define FAN_HUB_SPI_VERSION 1u
#define FAN_HUB_SPI_KIND_REQUEST 1u
#define FAN_HUB_SPI_KIND_RESPONSE 2u
typedef enum {
 FAN_HUB_SPI_OP_NOP=0, FAN_HUB_SPI_OP_HELLO=1, FAN_HUB_SPI_OP_GET_STATUS=2,
 FAN_HUB_SPI_OP_SET_TARGETS=3, FAN_HUB_SPI_OP_SET_PROFILE=4, FAN_HUB_SPI_OP_SET_LEASE=5,
 FAN_HUB_SPI_OP_TIME_EXCHANGE=6, FAN_HUB_SPI_OP_PREPARE_APPLY=7,
 FAN_HUB_SPI_OP_COMMIT_APPLY=8, FAN_HUB_SPI_OP_GET_FAULT_LOG=9
} fan_hub_spi_opcode_t;
typedef enum {
 FAN_HUB_SPI_STATUS_OK=0, FAN_HUB_SPI_STATUS_BUSY=1, FAN_HUB_SPI_STATUS_BAD_REQUEST=2,
 FAN_HUB_SPI_STATUS_UNSUPPORTED=3, FAN_HUB_SPI_STATUS_STALE_SEQUENCE=4,
 FAN_HUB_SPI_STATUS_CONFLICT=5, FAN_HUB_SPI_STATUS_OUT_OF_RANGE=6,
 FAN_HUB_SPI_STATUS_NO_LEASE=7, FAN_HUB_SPI_STATUS_TIME_INVALID=8,
 FAN_HUB_SPI_STATUS_INTERNAL=9
} fan_hub_spi_status_t;
typedef enum {
 FAN_HUB_SPI_OK=0, FAN_HUB_SPI_ERR_ARGUMENT=-1, FAN_HUB_SPI_ERR_MAGIC=-2,
 FAN_HUB_SPI_ERR_VERSION=-3, FAN_HUB_SPI_ERR_KIND=-4, FAN_HUB_SPI_ERR_FLAGS=-5,
 FAN_HUB_SPI_ERR_LENGTH=-6, FAN_HUB_SPI_ERR_CRC=-7, FAN_HUB_SPI_ERR_PADDING=-8
} fan_hub_spi_result_t;
typedef struct {
 uint8_t kind;
 uint8_t opcode;
 uint8_t flags;
 uint32_t sequence;
 uint16_t payload_length;
 uint8_t payload[FAN_HUB_SPI_MAX_PAYLOAD];
} fan_hub_spi_frame_t;
uint16_t fan_hub_spi_crc16(const uint8_t *data, size_t length);
int fan_hub_spi_encode(const fan_hub_spi_frame_t *frame, uint8_t wire[FAN_HUB_SPI_FRAME_SIZE]);
int fan_hub_spi_decode(const uint8_t wire[FAN_HUB_SPI_FRAME_SIZE], fan_hub_spi_frame_t *frame);
int fan_hub_spi_is_poll(const uint8_t wire[FAN_HUB_SPI_FRAME_SIZE]);
#ifdef __cplusplus
}
#endif
#endif
