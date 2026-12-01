#include "fan_hub_spi.h"
#include <string.h>
static uint16_t read_le16(const uint8_t *p){return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8));}
static uint32_t read_le32(const uint8_t *p){return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);}
static void write_le16(uint8_t *p,uint16_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);}
static void write_le32(uint8_t *p,uint32_t v){p[0]=(uint8_t)v;p[1]=(uint8_t)(v>>8);p[2]=(uint8_t)(v>>16);p[3]=(uint8_t)(v>>24);}
uint16_t fan_hub_spi_crc16(const uint8_t *data,size_t length){
 uint16_t crc=0xffffu;
 if(data==NULL&&length!=0u)return 0u;
 for(size_t i=0u;i<length;++i){crc^=(uint16_t)((uint16_t)data[i]<<8);
  for(unsigned bit=0u;bit<8u;++bit)crc=(crc&0x8000u)!=0u?(uint16_t)((uint16_t)(crc<<1)^0x1021u):(uint16_t)(crc<<1);
 }
 return crc;
}
int fan_hub_spi_encode(const fan_hub_spi_frame_t *f,uint8_t wire[FAN_HUB_SPI_FRAME_SIZE]){
 if(f==NULL||wire==NULL||f->payload_length>FAN_HUB_SPI_MAX_PAYLOAD||
    (f->kind!=FAN_HUB_SPI_KIND_REQUEST&&f->kind!=FAN_HUB_SPI_KIND_RESPONSE)||f->flags!=0u)return FAN_HUB_SPI_ERR_ARGUMENT;
 memset(wire,0,FAN_HUB_SPI_FRAME_SIZE);wire[0]=0x46u;wire[1]=0x48u;wire[2]=FAN_HUB_SPI_VERSION;
 wire[3]=f->kind;wire[4]=f->opcode;wire[5]=f->flags;write_le32(&wire[6],f->sequence);
 write_le16(&wire[10],f->payload_length);
 if(f->payload_length!=0u)memcpy(&wire[FAN_HUB_SPI_HEADER_SIZE],f->payload,f->payload_length);
 write_le16(&wire[FAN_HUB_SPI_CRC_OFFSET],fan_hub_spi_crc16(wire,FAN_HUB_SPI_CRC_OFFSET));
 return FAN_HUB_SPI_OK;
}
int fan_hub_spi_decode(const uint8_t wire[FAN_HUB_SPI_FRAME_SIZE],fan_hub_spi_frame_t *f){
 if(wire==NULL||f==NULL)return FAN_HUB_SPI_ERR_ARGUMENT;
 if(wire[0]!=0x46u||wire[1]!=0x48u)return FAN_HUB_SPI_ERR_MAGIC;
 if(wire[2]!=FAN_HUB_SPI_VERSION)return FAN_HUB_SPI_ERR_VERSION;
 if(wire[3]!=FAN_HUB_SPI_KIND_REQUEST&&wire[3]!=FAN_HUB_SPI_KIND_RESPONSE)return FAN_HUB_SPI_ERR_KIND;
 if(wire[5]!=0u)return FAN_HUB_SPI_ERR_FLAGS;
 const uint16_t n=read_le16(&wire[10]);if(n>FAN_HUB_SPI_MAX_PAYLOAD)return FAN_HUB_SPI_ERR_LENGTH;
 if(read_le16(&wire[FAN_HUB_SPI_CRC_OFFSET])!=fan_hub_spi_crc16(wire,FAN_HUB_SPI_CRC_OFFSET))return FAN_HUB_SPI_ERR_CRC;
 for(size_t i=FAN_HUB_SPI_HEADER_SIZE+n;i<FAN_HUB_SPI_CRC_OFFSET;++i)if(wire[i]!=0u)return FAN_HUB_SPI_ERR_PADDING;
 f->kind=wire[3];f->opcode=wire[4];f->flags=wire[5];f->sequence=read_le32(&wire[6]);f->payload_length=n;
 memset(f->payload,0,sizeof(f->payload));if(n!=0u)memcpy(f->payload,&wire[FAN_HUB_SPI_HEADER_SIZE],n);
 return FAN_HUB_SPI_OK;
}
int fan_hub_spi_is_poll(const uint8_t wire[FAN_HUB_SPI_FRAME_SIZE])
{
    if (wire == NULL) {
        return 0;
    }
    for (size_t i = 0u; i < FAN_HUB_SPI_FRAME_SIZE; ++i) {
        if (wire[i] != 0u) {
            return 0;
        }
    }
    return 1;
}
