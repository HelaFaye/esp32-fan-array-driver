#include "fan_controller.h"
#include <limits.h>
#include <string.h>
#define Q16_ONE INT64_C(65536)
#define US_PER_SECOND UINT64_C(1000000)
static bool duty_ok(uint16_t d){return d>0u && d<=FAN_CONTROLLER_HW_DUTY_MAX_BP;}
int fan_controller_validate_config(const fan_controller_config_t *c)
{
 if(c==NULL || c->maximum_rpm==0u || c->minimum_stable_rpm==0u ||
    c->minimum_stable_rpm>c->maximum_rpm || c->target_rpm<c->minimum_stable_rpm ||
    c->target_rpm>c->maximum_rpm || c->tach_pulses_per_revolution==0u)return -1;
 if(!duty_ok(c->startup_duty_bp)||!duty_ok(c->minimum_running_duty_bp)||
    !duty_ok(c->feed_forward_duty_bp)||!duty_ok(c->fail_safe_duty_bp)||
    c->startup_duty_bp<c->minimum_running_duty_bp||
    c->feed_forward_duty_bp<c->minimum_running_duty_bp||
    c->fail_safe_duty_bp<c->minimum_running_duty_bp)return -1;
 if(c->kp_duty_bp_per_full_scale_error==0u&&c->ki_duty_bp_per_full_scale_error_s==0u)return -1;
 if(c->startup_timeout_us==0u||c->tach_timeout_us==0u||c->update_interval_us==0u||
    c->watchdog_timeout_us<=c->update_interval_us||c->startup_timeout_us<c->startup_hold_us||
    c->integral_limit_bp>INT16_MAX||c->maximum_duty_slew_bp_per_s==0u)return -1;
 const uint64_t edge_period=(UINT64_C(60)*US_PER_SECOND)/((uint64_t)c->minimum_stable_rpm*c->tach_pulses_per_revolution);
 if(c->tach_timeout_us<=edge_period)return -1;
 return 0;
}
int fan_controller_init(fan_controller_t *f,const fan_controller_config_t *c,uint64_t now)
{
 if(f==NULL||fan_controller_validate_config(c)!=0||UINT64_MAX-now<c->startup_delay_us)return -1;
 memset(f,0,sizeof(*f));f->config=*c;f->status=FAN_CONTROLLER_OFF;
 f->activation_time_us=now+c->startup_delay_us;f->last_step_time_us=now;return 0;
}
int fan_controller_observe_tach_edge(fan_controller_t *f,uint32_t edge,uint64_t observed)
{
 if(f==NULL)return -1;
 if(f->status==FAN_CONTROLLER_TACH_TIMEOUT){
  f->last_edge_index=edge;f->last_tach_time_us=observed;f->have_tach_baseline=true;
  f->measured_rpm_valid=false;f->recovery_started_time_us=observed;f->status=FAN_CONTROLLER_RECOVERING;return 1;
 }
 if(!f->have_tach_baseline){f->last_edge_index=edge;f->last_tach_time_us=observed;f->have_tach_baseline=true;return 1;}
 const uint32_t pulses=edge-f->last_edge_index;
 if(pulses==0u||observed<=f->last_tach_time_us){++f->rejected_tach_edges;return 0;}
 const uint64_t elapsed=observed-f->last_tach_time_us;
 const uint64_t numerator=UINT64_C(60)*(uint64_t)pulses*US_PER_SECOND;
 const uint64_t denominator=(uint64_t)f->config.tach_pulses_per_revolution*elapsed;
 if(denominator==0u){++f->rejected_tach_edges;return 0;}
 const uint64_t rpm=(numerator+denominator/2u)/denominator;
 if(rpm>UINT32_MAX){++f->rejected_tach_edges;return 0;}
 f->last_edge_index=edge;f->last_tach_time_us=observed;f->measured_rpm=(uint32_t)rpm;
 f->measured_rpm_valid=true;++f->accepted_tach_intervals;
 if(f->status==FAN_CONTROLLER_STARTING&&f->measured_rpm>=f->config.minimum_stable_rpm&&!f->have_spinup_detection){
  f->spinup_detected_time_us=observed;f->have_spinup_detection=true;
 }
 return 1;
}
static void fail_safe(fan_controller_t *f,fan_controller_status_t s){f->status=s;f->commanded_duty_bp=f->config.fail_safe_duty_bp;f->output_saturated=false;}
static void copy_output(const fan_controller_t *f,fan_controller_output_t *o)
{
 o->status=f->status;o->target_rpm=f->config.target_rpm;o->measured_rpm=f->measured_rpm;o->measured_rpm_valid=f->measured_rpm_valid;
 o->rpm_error=f->measured_rpm_valid?(int32_t)f->config.target_rpm-(int32_t)f->measured_rpm:0;
 o->commanded_duty_bp=f->commanded_duty_bp;o->integral_duty_bp=f->integral_duty_bp;
 o->output_saturated=f->output_saturated;o->last_tach_time_us=f->last_tach_time_us;
}
static void run_pi(fan_controller_t *f,uint64_t elapsed)
{
 const int64_t error_q16=(((int64_t)f->config.target_rpm-(int64_t)f->measured_rpm)*Q16_ONE)/(int64_t)f->config.maximum_rpm;
 const int64_t delta=((int64_t)f->config.ki_duty_bp_per_full_scale_error_s*error_q16*(int64_t)elapsed)/(Q16_ONE*(int64_t)US_PER_SECOND);
 const int64_t limit=f->config.integral_limit_bp;
 int64_t proposed=(int64_t)f->integral_duty_bp+delta;
 const int64_t proportional=((int64_t)f->config.kp_duty_bp_per_full_scale_error*error_q16)/Q16_ONE;
 int64_t raw;
 if(proposed>limit)proposed=limit;
 if(proposed< -limit)proposed= -limit;
 raw=(int64_t)f->config.feed_forward_duty_bp+proportional+proposed;
 if((raw>FAN_CONTROLLER_HW_DUTY_MAX_BP&&error_q16>0)||(raw<f->config.minimum_running_duty_bp&&error_q16<0)){
  proposed=f->integral_duty_bp;raw=(int64_t)f->config.feed_forward_duty_bp+proportional+proposed;
 }
 f->integral_duty_bp=(int32_t)proposed;
 f->output_saturated=raw>FAN_CONTROLLER_HW_DUTY_MAX_BP||raw<f->config.minimum_running_duty_bp;
 if(raw<f->config.minimum_running_duty_bp)raw=f->config.minimum_running_duty_bp;
 if(raw>FAN_CONTROLLER_HW_DUTY_MAX_BP)raw=FAN_CONTROLLER_HW_DUTY_MAX_BP;
 const uint64_t num=(uint64_t)f->config.maximum_duty_slew_bp_per_s*elapsed+f->slew_remainder;
 const uint64_t max_change=num/US_PER_SECOND;f->slew_remainder=num%US_PER_SECOND;
 if(raw>f->commanded_duty_bp&&(uint64_t)(raw-f->commanded_duty_bp)>max_change)
  raw=(int64_t)f->commanded_duty_bp+(int64_t)max_change;
 else if(raw<f->commanded_duty_bp&&(uint64_t)(f->commanded_duty_bp-raw)>max_change)
  raw=(int64_t)f->commanded_duty_bp-(int64_t)max_change;
 if(raw<f->config.minimum_running_duty_bp)raw=f->config.minimum_running_duty_bp;
 if(raw>FAN_CONTROLLER_HW_DUTY_MAX_BP)raw=FAN_CONTROLLER_HW_DUTY_MAX_BP;
 f->commanded_duty_bp=(uint16_t)raw;
}
int fan_controller_step(fan_controller_t *f,uint64_t now,fan_controller_output_t *o)
{
 if(f==NULL||o==NULL||now<f->last_step_time_us)return -1;
 const uint64_t elapsed=now-f->last_step_time_us;f->last_step_time_us=now;
 if(f->watchdog_latched){fail_safe(f,FAN_CONTROLLER_WATCHDOG);copy_output(f,o);return 0;}
 if(elapsed>f->config.watchdog_timeout_us){f->watchdog_latched=true;fail_safe(f,FAN_CONTROLLER_WATCHDOG);copy_output(f,o);return 0;}
 if(now<f->activation_time_us){
  /* Target activation staggers while maintaining a characterized running floor;
     electrical OFF/stopped-fan behavior is not enabled in this firmware increment. */
  f->status=FAN_CONTROLLER_OFF;f->commanded_duty_bp=f->config.minimum_running_duty_bp;
  f->output_saturated=false;copy_output(f,o);return 0;
 }
 const uint64_t active=now-f->activation_time_us;
 if(f->status==FAN_CONTROLLER_OFF){f->status=FAN_CONTROLLER_STARTING;f->have_spinup_detection=false;}
 if(f->status==FAN_CONTROLLER_TACH_TIMEOUT){fail_safe(f,FAN_CONTROLLER_TACH_TIMEOUT);copy_output(f,o);return 0;}
 if(f->status==FAN_CONTROLLER_RECOVERING){
  const bool ok=f->measured_rpm_valid&&f->measured_rpm>=f->config.minimum_stable_rpm&&now-f->recovery_started_time_us>=f->config.recovery_hold_us;
  if(ok){f->status=FAN_CONTROLLER_RUNNING;f->integral_duty_bp=0;f->slew_remainder=0u;}
  else if(now-f->recovery_started_time_us>f->config.startup_timeout_us){fail_safe(f,FAN_CONTROLLER_TACH_TIMEOUT);copy_output(f,o);return 0;}
  else{f->commanded_duty_bp=f->config.startup_duty_bp;copy_output(f,o);return 0;}
 }
 if(f->status==FAN_CONTROLLER_STARTING){
  const bool started=f->measured_rpm_valid&&f->measured_rpm>=f->config.minimum_stable_rpm&&f->have_spinup_detection&&active>=f->config.startup_hold_us;
  if(started){f->status=FAN_CONTROLLER_RUNNING;f->integral_duty_bp=0;f->slew_remainder=0u;}
  else if(active>f->config.startup_timeout_us){fail_safe(f,FAN_CONTROLLER_TACH_TIMEOUT);copy_output(f,o);return 0;}
  else{f->commanded_duty_bp=f->config.startup_duty_bp;copy_output(f,o);return 0;}
 }
 if(f->status==FAN_CONTROLLER_RUNNING){
  if(!f->measured_rpm_valid||now-f->last_tach_time_us>f->config.tach_timeout_us){
   fail_safe(f,FAN_CONTROLLER_TACH_TIMEOUT);copy_output(f,o);return 0;
  }
  run_pi(f,elapsed);
 }
 copy_output(f,o);return 0;
}
int fan_controller_set_target(fan_controller_t *f,uint32_t target,uint64_t now)
{
 if(f==NULL||now<f->last_step_time_us||target<f->config.minimum_stable_rpm||target>f->config.maximum_rpm||
    UINT64_MAX-now<f->config.startup_delay_us)return -1;
 f->config.target_rpm=target;f->status=FAN_CONTROLLER_OFF;f->commanded_duty_bp=f->config.minimum_running_duty_bp;
 f->integral_duty_bp=0;f->measured_rpm=0u;f->measured_rpm_valid=false;f->have_tach_baseline=false;
 f->have_spinup_detection=false;f->watchdog_latched=false;f->output_saturated=false;f->slew_remainder=0u;
 f->activation_time_us=now+f->config.startup_delay_us;f->last_step_time_us=now;f->last_tach_time_us=0u;
 f->spinup_detected_time_us=0u;f->recovery_started_time_us=0u;f->last_edge_index=0u;return 0;
}
