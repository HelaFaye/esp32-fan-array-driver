#ifndef FAN_TIMING_H
#define FAN_TIMING_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define FAN_HUB_MAX_CHANNELS 4u
#define FAN_EVENT_QUEUE_CAPACITY 64u
#define FAN_PWM_MAX_DUTY_BP 10000u
typedef struct { uint32_t period_ticks; uint16_t duty_bp; uint16_t phase_q16; } fan_pwm_profile_t;
typedef enum { FAN_EVENT_PWM_UPDATE=1, FAN_EVENT_MIDI_NOTE_ON=2, FAN_EVENT_MIDI_NOTE_OFF=3 } fan_event_type_t;
typedef struct {
    uint64_t at_us;
    uint64_t insertion_order;
    uint32_t period_ticks;
    uint16_t value;
    uint16_t phase_q16;
    uint8_t channel;
    uint8_t type;
    uint8_t velocity;
} fan_event_t;
typedef struct {
    fan_event_t events[FAN_EVENT_QUEUE_CAPACITY];
    size_t count;
    uint64_t next_insertion_order;
} fan_event_queue_t;
int fan_phase_stagger(uint8_t channel_count, uint8_t channel, uint16_t base_phase_q16, uint16_t *phase_q16);
int fan_pwm_profile_ticks(const fan_pwm_profile_t *profile, uint32_t *phase_ticks, uint32_t *high_ticks);
void fan_event_queue_init(fan_event_queue_t *queue);
int fan_event_queue_push(fan_event_queue_t *queue, const fan_event_t *event);
int fan_event_queue_pop_due(fan_event_queue_t *queue, uint64_t now_us, fan_event_t *event);
uint32_t fan_midi_note_frequency_millihz(uint8_t note);
int fan_midi_bladepass_rpm_estimate(uint8_t note, uint8_t blade_count, uint32_t min_rpm, uint32_t max_rpm, uint32_t *rpm);
#ifdef __cplusplus
}
#endif
#endif
