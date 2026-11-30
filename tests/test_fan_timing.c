#include "fan_timing.h"
#include <stdio.h>
static unsigned failures;
#define CHECK(c, label) do { if (!(c)) { fprintf(stderr, "FAIL: %s\n", label); ++failures; } } while (0)
static void test_phase(void)
{
    const uint16_t three[] = {0x0000u,0x5555u,0xAAAAu};
    const uint16_t four[] = {0x2000u,0x6000u,0xA000u,0xE000u};
    uint16_t phase = 0u;
    for (uint8_t i=0;i<3u;++i) { CHECK(fan_phase_stagger(3u,i,0u,&phase)==0,"3-way phase accepted"); CHECK(phase==three[i],"3-way phase evenly distributed"); }
    for (uint8_t i=0;i<4u;++i) { CHECK(fan_phase_stagger(4u,i,0x2000u,&phase)==0,"4-way phase accepted"); CHECK(phase==four[i],"base phase included"); }
    CHECK(fan_phase_stagger(0u,0u,0u,&phase)!=0,"zero channels rejected");
    CHECK(fan_phase_stagger(5u,0u,0u,&phase)!=0,"more than four channels rejected");
    CHECK(fan_phase_stagger(3u,3u,0u,&phase)!=0,"out-of-range channel rejected");
    CHECK(fan_phase_stagger(3u,0u,0u,NULL)!=0,"null result rejected");
}
static void test_pwm(void)
{
    fan_pwm_profile_t p={.period_ticks=4000u,.duty_bp=2500u,.phase_q16=0x4000u};
    uint32_t phase=0u,high=0u;
    CHECK(fan_pwm_profile_ticks(&p,&phase,&high)==0,"tick conversion succeeds");
    CHECK(phase==1000u && high==1000u,"quarter phase and 25 percent duty");
    p.duty_bp=10000u;
    CHECK(fan_pwm_profile_ticks(&p,&phase,&high)==0 && high==p.period_ticks,"100 percent duty");
    p.duty_bp=10001u;
    CHECK(fan_pwm_profile_ticks(&p,&phase,&high)!=0,"over-range duty rejected");
    p.duty_bp=0u; p.period_ticks=0u;
    CHECK(fan_pwm_profile_ticks(&p,&phase,&high)!=0,"zero period rejected");
}
static void test_queue(void)
{
    fan_event_queue_t q; fan_event_t out; fan_event_queue_init(&q);
    const fan_event_t later={.at_us=300u,.type=FAN_EVENT_MIDI_NOTE_ON,.channel=0u,.value=69u,.velocity=100u};
    const fan_event_t first={.at_us=100u,.type=FAN_EVENT_MIDI_NOTE_ON,.channel=1u,.value=60u,.velocity=90u};
    const fan_event_t same={.at_us=100u,.type=FAN_EVENT_MIDI_NOTE_OFF,.channel=1u,.value=60u};
    CHECK(fan_event_queue_push(&q,&later)==0,"later event inserted");
    CHECK(fan_event_queue_push(&q,&first)==0,"earlier event inserted");
    CHECK(fan_event_queue_push(&q,&same)==0,"same-deadline event inserted");
    CHECK(fan_event_queue_pop_due(&q,99u,&out)==0,"future event held");
    CHECK(fan_event_queue_pop_due(&q,100u,&out)==1 && out.type==FAN_EVENT_MIDI_NOTE_ON,"first tied event stable");
    CHECK(fan_event_queue_pop_due(&q,100u,&out)==1 && out.type==FAN_EVENT_MIDI_NOTE_OFF,"second tied event stable");
    CHECK(fan_event_queue_pop_due(&q,300u,&out)==1 && out.value==69u,"later event deadline");
}
static void test_capacity(void)
{
    fan_event_queue_t q; fan_event_queue_init(&q);
    fan_event_t e={.type=FAN_EVENT_PWM_UPDATE,.channel=0u,.period_ticks=1000u,.value=5000u};
    CHECK(fan_event_queue_push(NULL,&e)!=0,"null queue rejected");
    CHECK(fan_event_queue_push(&q,NULL)!=0,"null event rejected");
    e.channel=4u; CHECK(fan_event_queue_push(&q,&e)!=0,"invalid channel rejected");
    e.channel=0u;
    for(size_t i=0;i<FAN_EVENT_QUEUE_CAPACITY;++i){e.at_us=(uint64_t)i;CHECK(fan_event_queue_push(&q,&e)==0,"event within capacity accepted");}
    CHECK(fan_event_queue_push(&q,&e)==-2,"queue overflow reported");
}
static void test_midi(void)
{
    uint32_t rpm=0u;
    CHECK(fan_midi_note_frequency_millihz(69u)==440000u,"A4 is 440 Hz");
    CHECK(fan_midi_note_frequency_millihz(81u)==880000u,"A5 is 880 Hz");
    CHECK(fan_midi_note_frequency_millihz(60u)==261626u,"middle C frequency");
    CHECK(fan_midi_note_frequency_millihz(0u)==8176u,"lowest MIDI note");
    CHECK(fan_midi_note_frequency_millihz(127u)==12543856u,"highest MIDI note");
    CHECK(fan_midi_bladepass_rpm_estimate(69u,7u,3000u,4300u,&rpm)==0 && rpm==3771u,"A4 seven-blade estimate");
    CHECK(fan_midi_bladepass_rpm_estimate(69u,0u,0u,6000u,&rpm)!=0,"zero blades rejected");
    CHECK(fan_midi_bladepass_rpm_estimate(69u,5u,0u,5000u,&rpm)==-2,"unreachable RPM rejected");
    CHECK(fan_midi_bladepass_rpm_estimate(128u,7u,0u,6000u,&rpm)==-1,"invalid note rejected");
}
int main(void)
{
    test_phase(); test_pwm(); test_queue(); test_capacity(); test_midi();
    if(failures){fprintf(stderr,"%u timing test(s) failed\n",failures);return 1;}
    puts("all fan timing tests passed"); return 0;
}
