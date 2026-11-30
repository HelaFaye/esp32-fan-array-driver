#include "fan_tach.h"
#include <stdint.h>
#include "driver/mcpwm_cap.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/portmacro.h"
#include "freertos/queue.h"
#include "soc/soc_caps.h"
static QueueHandle_t s_queue;
static mcpwm_cap_timer_handle_t s_timers[SOC_MCPWM_GROUPS];
static mcpwm_cap_channel_handle_t s_channels[FAN_TACH_MAX_CHANNELS];
static uint32_t s_indices[FAN_TACH_MAX_CHANNELS],s_resolution;
static portMUX_TYPE s_mux=portMUX_INITIALIZER_UNLOCKED;
static bool s_ready;
static bool IRAM_ATTR on_capture(mcpwm_cap_channel_handle_t channel,const mcpwm_capture_event_data_t *event,void *ctx)
{
 (void)channel;const uint8_t ch=(uint8_t)(uintptr_t)ctx;
 if(event==NULL || ch>=FAN_TACH_MAX_CHANNELS || s_queue==NULL)return false;
 fan_tach_edge_t edge;BaseType_t woken=pdFALSE;
 portENTER_CRITICAL_ISR(&s_mux);edge.edge_index=++s_indices[ch];portEXIT_CRITICAL_ISR(&s_mux);
 edge.channel=ch;edge.capture_ticks=event->cap_value;
 (void)xQueueSendFromISR(s_queue,&edge,&woken);
 return woken==pdTRUE;
}
esp_err_t fan_tach_init(const fan_tach_config_t *c)
{
 if(s_ready)return ESP_ERR_INVALID_STATE;
 if(c==NULL || c->channel_count<3u || c->channel_count>FAN_TACH_MAX_CHANNELS || c->queue_depth==0u)return ESP_ERR_INVALID_ARG;
 const uint8_t groups=(uint8_t)((c->channel_count+2u)/3u);
 if(groups>SOC_MCPWM_GROUPS)return ESP_ERR_NOT_SUPPORTED;
 for(uint8_t i=0;i<c->channel_count;i++){
  if(c->gpio_num[i]<0 || c->gpio_num[i]>48)return ESP_ERR_INVALID_ARG;
  for(uint8_t j=0;j<i;j++)if(c->gpio_num[i]==c->gpio_num[j])return ESP_ERR_INVALID_ARG;
 }
 s_queue=xQueueCreate(c->queue_depth,sizeof(fan_tach_edge_t));if(s_queue==NULL)return ESP_ERR_NO_MEM;
 for(uint8_t g=0;g<groups;g++){
  const mcpwm_capture_timer_config_t cfg={.group_id=g,.clk_src=MCPWM_CAPTURE_CLK_SRC_DEFAULT,
   /* ESP32-S3 uses APB capture clock; requested resolution is ignored. */
   .resolution_hz=0u,.flags={.allow_pd=0}};
  esp_err_t e=mcpwm_new_capture_timer(&cfg,&s_timers[g]);if(e!=ESP_OK)return e;
  uint32_t actual=0u;e=mcpwm_capture_timer_get_resolution(s_timers[g],&actual);
  if(e!=ESP_OK || actual==0u)return e==ESP_OK?ESP_FAIL:e;
  if(s_resolution==0u)s_resolution=actual;else if(s_resolution!=actual)return ESP_ERR_NOT_SUPPORTED;
 }
 for(uint8_t g=0;g<groups;g++){
  esp_err_t e=mcpwm_capture_timer_enable(s_timers[g]);if(e!=ESP_OK)return e;
  e=mcpwm_capture_timer_start(s_timers[g]);if(e!=ESP_OK)return e;
 }
 for(uint8_t i=0;i<c->channel_count;i++){
  const mcpwm_capture_channel_config_t cfg={.gpio_num=c->gpio_num[i],.intr_priority=0,.prescale=1u,
   .flags={.pos_edge=1,.neg_edge=0,.pull_up=0,.pull_down=0,.invert_cap_signal=0,.io_loop_back=0}};
  const uint8_t group=i/3u;esp_err_t e=mcpwm_new_capture_channel(s_timers[group],&cfg,&s_channels[i]);
  if(e!=ESP_OK)return e;
  const mcpwm_capture_event_callbacks_t cb={.on_cap=on_capture};
  e=mcpwm_capture_channel_register_event_callbacks(s_channels[i],&cb,(void *)(uintptr_t)i);
  if(e!=ESP_OK)return e;
  e=mcpwm_capture_channel_enable(s_channels[i]);if(e!=ESP_OK)return e;
 }
 s_ready=true;return ESP_OK;
}
bool fan_tach_read_edge(fan_tach_edge_t *edge)
{return s_ready && edge!=NULL && xQueueReceive(s_queue,edge,0)==pdTRUE;}
uint32_t fan_tach_resolution_hz(void){return s_resolution;}
