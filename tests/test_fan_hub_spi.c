#include "fan_hub_spi.h"
#include <stdio.h>
#include <string.h>
static unsigned failures;
#define CHECK(c,l) do{if(!(c)){fprintf(stderr,"FAIL: %s\n",l);++failures;}}while(0)
static void golden(void){
 static const uint8_t expected[64]={0x46,0x48,1,1,1,0,4,3,2,1,3,0,0xaa,0xbb,0xcc,[62]=0x54,[63]=0x9f};
 fan_hub_spi_frame_t f={.kind=FAN_HUB_SPI_KIND_REQUEST,.opcode=FAN_HUB_SPI_OP_HELLO,.sequence=0x01020304u,.payload_length=3u,.payload={0xaa,0xbb,0xcc}};
 uint8_t w[64];fan_hub_spi_frame_t d;
 CHECK(fan_hub_spi_encode(&f,w)==0,"golden encode");CHECK(memcmp(w,expected,64)==0,"golden bytes");
 CHECK(fan_hub_spi_decode(expected,&d)==0,"golden decode");CHECK(d.sequence==f.sequence&&d.opcode==f.opcode,"metadata roundtrip");
 CHECK(d.payload_length==3u&&memcmp(d.payload,f.payload,3u)==0,"payload roundtrip");
}
static void bounds(void){
 fan_hub_spi_frame_t f={.kind=1,.opcode=0};uint8_t w[64];
 CHECK(fan_hub_spi_encode(&f,w)==0,"empty payload");f.payload_length=50;memset(f.payload,0x5a,50);
 CHECK(fan_hub_spi_encode(&f,w)==0,"maximum payload");f.payload_length=51;
 CHECK(fan_hub_spi_encode(&f,w)==FAN_HUB_SPI_ERR_ARGUMENT,"oversized payload");
 f.payload_length=0;f.flags=1;CHECK(fan_hub_spi_encode(&f,w)==FAN_HUB_SPI_ERR_ARGUMENT,"reserved flags");
 CHECK(fan_hub_spi_encode(NULL,w)==FAN_HUB_SPI_ERR_ARGUMENT,"null frame");CHECK(fan_hub_spi_encode(&f,NULL)==FAN_HUB_SPI_ERR_ARGUMENT,"null output");
}
static void rejects(void){
 fan_hub_spi_frame_t f={.kind=1,.opcode=2,.sequence=7},d;uint8_t w[64];
 (void)fan_hub_spi_encode(&f,w);w[0]^=1;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_MAGIC,"bad magic");
 (void)fan_hub_spi_encode(&f,w);w[2]=2;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_VERSION,"unknown version");
 (void)fan_hub_spi_encode(&f,w);w[3]=3;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_KIND,"unknown kind");
 (void)fan_hub_spi_encode(&f,w);w[5]=1;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_FLAGS,"reserved flags");
 (void)fan_hub_spi_encode(&f,w);w[10]=51;w[62]=0;w[63]=0;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_LENGTH,"oversized length");
 (void)fan_hub_spi_encode(&f,w);w[20]=1;CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_CRC,"CRC corruption");
 (void)fan_hub_spi_encode(&f,w);w[20]=1;uint16_t c=fan_hub_spi_crc16(w,62);w[62]=(uint8_t)c;w[63]=(uint8_t)(c>>8);
 CHECK(fan_hub_spi_decode(w,&d)==FAN_HUB_SPI_ERR_PADDING,"nonzero padding");
 CHECK(fan_hub_spi_decode(NULL,&d)==FAN_HUB_SPI_ERR_ARGUMENT,"null wire");CHECK(fan_hub_spi_decode(w,NULL)==FAN_HUB_SPI_ERR_ARGUMENT,"null decoded frame");
}
static void poll_crc(void){
 uint8_t p[64]={0};CHECK(fan_hub_spi_is_poll(p)==1,"zero poll");p[63]=1;CHECK(fan_hub_spi_is_poll(p)==0,"nonzero not poll");
 CHECK(fan_hub_spi_is_poll(NULL)==0,"null not poll");CHECK(fan_hub_spi_crc16(NULL,0)==0xffffu,"empty CRC");
 CHECK(fan_hub_spi_crc16(NULL,1)==0u,"null nonempty CRC");
}
int main(void){golden();bounds();rejects();poll_crc();if(failures){fprintf(stderr,"%u codec test(s) failed\n",failures);return 1;}puts("all fan-hub SPI codec tests passed");return 0;}
