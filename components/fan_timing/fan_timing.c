#include "fan_timing.h"
#include <string.h>
static int event_valid(const fan_event_t *event)
{
    if (event == NULL || event->channel >= FAN_HUB_MAX_CHANNELS) return 0;
    switch (event->type) {
    case FAN_EVENT_PWM_UPDATE:
        return event->period_ticks != 0u && event->value <= FAN_PWM_MAX_DUTY_BP;
    case FAN_EVENT_MIDI_NOTE_ON:
        return event->value <= 127u && event->velocity <= 127u;
    case FAN_EVENT_MIDI_NOTE_OFF:
        return event->value <= 127u;
    default:
        return 0;
    }
}
int fan_phase_stagger(uint8_t channel_count, uint8_t channel, uint16_t base_phase_q16, uint16_t *phase_q16)
{
    if (phase_q16 == NULL || channel_count == 0u || channel_count > FAN_HUB_MAX_CHANNELS || channel >= channel_count) return -1;
    const uint32_t step = (UINT32_C(65536) * channel) / channel_count;
    *phase_q16 = (uint16_t)((uint32_t)base_phase_q16 + step);
    return 0;
}
int fan_pwm_profile_ticks(const fan_pwm_profile_t *profile, uint32_t *phase_ticks, uint32_t *high_ticks)
{
    if (profile == NULL || phase_ticks == NULL || high_ticks == NULL || profile->period_ticks == 0u || profile->duty_bp > FAN_PWM_MAX_DUTY_BP) return -1;
    *phase_ticks = (uint32_t)(((uint64_t)profile->period_ticks * profile->phase_q16) / UINT64_C(65536));
    *high_ticks = (uint32_t)(((uint64_t)profile->period_ticks * profile->duty_bp) / FAN_PWM_MAX_DUTY_BP);
    return 0;
}
void fan_event_queue_init(fan_event_queue_t *queue)
{
    if (queue != NULL) memset(queue, 0, sizeof(*queue));
}
static int event_before(const fan_event_t *left, const fan_event_t *right)
{
    if (left->at_us != right->at_us) return left->at_us < right->at_us;
    return left->insertion_order < right->insertion_order;
}
int fan_event_queue_push(fan_event_queue_t *queue, const fan_event_t *event)
{
    if (queue == NULL || !event_valid(event)) return -1;
    if (queue->count >= FAN_EVENT_QUEUE_CAPACITY) return -2;
    fan_event_t copy = *event;
    copy.insertion_order = queue->next_insertion_order++;
    size_t insert_at = queue->count;
    while (insert_at > 0u && event_before(&copy, &queue->events[insert_at - 1u])) {
        queue->events[insert_at] = queue->events[insert_at - 1u];
        --insert_at;
    }
    queue->events[insert_at] = copy;
    ++queue->count;
    return 0;
}
int fan_event_queue_pop_due(fan_event_queue_t *queue, uint64_t now_us, fan_event_t *event)
{
    if (queue == NULL || event == NULL) return -1;
    if (queue->count == 0u || queue->events[0].at_us > now_us) return 0;
    *event = queue->events[0];
    --queue->count;
    if (queue->count != 0u) memmove(&queue->events[0], &queue->events[1], queue->count * sizeof(queue->events[0]));
    return 1;
}
uint32_t fan_midi_note_frequency_millihz(uint8_t note)
{
    static const uint32_t semitone_q30[12] = {
        UINT32_C(1073741824), UINT32_C(1137589835), UINT32_C(1205234447),
        UINT32_C(1276901417), UINT32_C(1352829926), UINT32_C(1433273380),
        UINT32_C(1518500250), UINT32_C(1608794974), UINT32_C(1704458901),
        UINT32_C(1805811301), UINT32_C(1913190429), UINT32_C(2026954652)
    };
    if (note > 127u) return 0u;
    const int difference = (int)note - 69;
    int octave = difference / 12;
    int semitone = difference % 12;
    if (semitone < 0) { semitone += 12; --octave; }
    uint64_t frequency = (UINT64_C(440000) * semitone_q30[semitone] + (UINT64_C(1) << 29)) >> 30;
    if (octave > 0) frequency <<= (unsigned)octave;
    else if (octave < 0) {
        const unsigned shift = (unsigned)(-octave);
        frequency = (frequency + (UINT64_C(1) << (shift - 1u))) >> shift;
    }
    return (uint32_t)frequency;
}
int fan_midi_bladepass_rpm_estimate(uint8_t note, uint8_t blade_count, uint32_t min_rpm, uint32_t max_rpm, uint32_t *rpm)
{
    if (rpm == NULL || blade_count == 0u || min_rpm > max_rpm) return -1;
    const uint32_t frequency_millihz = fan_midi_note_frequency_millihz(note);
    if (frequency_millihz == 0u) return -1;
    const uint64_t numerator = (uint64_t)frequency_millihz * 60u;
    const uint64_t denominator = (uint64_t)blade_count * 1000u;
    const uint32_t estimate = (uint32_t)((numerator + denominator / 2u) / denominator);
    if (estimate < min_rpm || estimate > max_rpm) return -2;
    *rpm = estimate;
    return 0;
}
