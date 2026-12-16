/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "orch_engine.h"
static int nonzero(const int32_t *x,unsigned n){unsigned i;for(i=0;i<n;i++)if(x[i])return 1;return 0;}
static uint32_t peak_abs(const int32_t *x,unsigned n)
{
    unsigned i; uint32_t peak=0u;
    for(i=0;i<n;i++) { uint32_t v=(uint32_t)(x[i]<0?-x[i]:x[i]); if(v>peak) peak=v; }
    return peak;
}
static void render_discard(uint32_t frames)
{
    int32_t block[128u*2u];
    while(frames) {
        uint32_t n=frames>128u?128u:frames;
        orch_render_q15(block,n);
        frames-=n;
    }
}
int main(void)
{
    int32_t audio[256*2], violin_audio[128], trumpet_audio[128];
    orch_stats_t s;
    unsigned i;
    orch_init();
    /* The UI's public controls read back live expression, pressure, seating and
       the one shared room without reaching into renderer state. */
    assert(sizeof(orch_reverb_t)<=ORCH_REVERB_BUDGET_BYTES);
    assert(orch_get_player_expression(0u)==32767u);
    assert(orch_get_player_breath(0u)==32767u);
    orch_set_player_expression(0u,12000u);
    orch_set_player_breath(0u,9000u);
    assert(orch_get_player_expression(0u)==12000u);
    assert(orch_get_player_breath(0u)==9000u);
    orch_set_part_pan(0u,24000u);
    assert(orch_get_part_pan(0u)==24000u);
    orch_set_part_pan(0u,65535u);
    assert(orch_get_part_pan(0u)==32767u);
    orch_reverb_set_control(ORCH_REVERB_PARAM_ROOM,91u);
    orch_reverb_set_control(ORCH_REVERB_PARAM_WET,42u);
    orch_reverb_set_control(ORCH_REVERB_PARAM_SEND_CELLO,77u);
    assert(orch_reverb_get_control(ORCH_REVERB_PARAM_ROOM)==91u);
    assert(orch_reverb_get_control(ORCH_REVERB_PARAM_WET)==42u);
    assert(orch_reverb_get_control(ORCH_REVERB_PARAM_SEND_CELLO)==77u);
    /* Stage pan reaches the dry stereo mix; wet is disabled to isolate the test. */
    orch_init();
    orch_reverb_set_control(ORCH_REVERB_PARAM_WET,0u);
    orch_set_part_pan(0u,0u);
    assert(orch_enqueue_note_on(61u,60u,110u,0u));
    orch_render_q15(audio,128u);
    {
        uint8_t left=0u,right=0u;
        for(i=0u;i<128u;i++) {
            if(audio[2u*i]!=0) left=1u;
            if(audio[2u*i+1u]!=0) right=1u;
        }
        assert(left && !right);
    }
    orch_init();
    orch_reverb_set_control(ORCH_REVERB_PARAM_WET,0u);
    orch_set_part_pan(0u,32767u);
    assert(orch_enqueue_note_on(62u,60u,110u,0u));
    orch_render_q15(audio,128u);
    {
        uint8_t left=0u,right=0u;
        for(i=0u;i<128u;i++) {
            if(audio[2u*i]!=0) left=1u;
            if(audio[2u*i+1u]!=0) right=1u;
        }
        assert(!left && right);
    }
    orch_init();
    assert(orch_enqueue_note_on(60,60,110,0));
    orch_render_q15(audio,256);
    assert(nonzero(audio,512));
    orch_get_stats(&s); assert(s.note_ons==1 && s.active_voices==1);
    assert(orch_enqueue_note_on(60,64,100,0));
    orch_render_q15(audio,64);
    orch_get_stats(&s); assert(s.active_voices==2);
    assert(orch_enqueue_note_off(60,0));
    orch_render_q15(audio,128);
    orch_get_stats(&s); assert(s.note_offs==1 && s.active_voices==2);
    orch_enqueue_all_off();
    orch_render_q15(audio,256);
    orch_get_stats(&s);
    for(i=0;i<120000 && s.active_voices;i+=256) {
        orch_render_q15(audio,256);
        orch_get_stats(&s);
    }
    assert(s.active_voices==0);
    for(i=0;i<20;i++) assert(orch_enqueue_note_on((uint8_t)(48+i),(uint8_t)(48+i),100,(uint8_t)(i&3)));
    orch_render_q15(audio,256);
    orch_get_stats(&s);
    assert(s.active_voices==ORCH_MAX_VOICES && s.voice_steals==4);
    for(i=0;i<ORCH_PART_COUNT;i++) assert(s.part_active_voices[i]==ORCH_VOICES_PER_PART);
    orch_init();
    for(i=0;i<=ORCH_EVENT_CAPACITY;i++) (void)orch_enqueue_note_on(60,60,100,0);
    orch_get_stats(&s); assert(s.event_overflows>0);
    /* A note-off must survive a saturated queue and release an already sounding note. */
    orch_init();
    assert(orch_enqueue_note_on(60,60,110,0));
    orch_render_q15(audio,64);
    for(i=0;i<ORCH_EVENT_CAPACITY;i++)
        assert(orch_enqueue_note_on((uint8_t)(70u+i),(uint8_t)(70u+(i%50u)),90,0));
    assert(orch_enqueue_note_off(60,0));
    orch_render_q15(audio,64);
    orch_get_stats(&s);
    assert(s.event_overflows==1 && s.note_offs==0 && s.active_voices==1);
    for(i=0;i<120000 && s.active_voices;i+=256) {
        orch_render_q15(audio,256);
        orch_get_stats(&s);
    }
    assert(s.active_voices==0);
    /* Instrument profiles are selected per part without allocating a new engine. */
    orch_init();
    orch_set_instrument(0,ORCH_TRUMPET);
    assert(orch_enqueue_note_on(60,60,100,0));
    orch_render_q15(audio,64);
    orch_get_stats(&s); assert(s.active_voices==1);
    /* If only note-offs fill the queue, the next unique off escalates to all-off. */
    orch_init();
    assert(orch_enqueue_note_on(60,60,100,0));
    orch_render_q15(audio,64);
    for(i=0;i<ORCH_EVENT_CAPACITY;i++)
        assert(orch_enqueue_note_off((uint8_t)(1u+i),0));
    assert(orch_enqueue_note_off(60,0));
    orch_render_q15(audio,256);
    orch_get_stats(&s);
    for(i=0;i<120000 && s.active_voices;i+=256) {
        orch_render_q15(audio,256);
        orch_get_stats(&s);
    }
    assert(s.event_overflows==1 && s.active_voices==0);
    /* Instrument profiles must produce different spectra from the same note. */
    orch_init();
    orch_set_instrument(0,ORCH_VIOLIN);
    assert(orch_enqueue_note_on(60,60,100,0));
    orch_render_q15(audio,64);
    memcpy(violin_audio,audio,sizeof violin_audio);
    orch_init();
    orch_set_instrument(0,ORCH_TRUMPET);
    assert(orch_enqueue_note_on(60,60,100,0));
    orch_render_q15(audio,64);
    memcpy(trumpet_audio,audio,sizeof trumpet_audio);
    assert(memcmp(violin_audio,trumpet_audio,sizeof violin_audio)!=0);
    /* Canonical events are applied at their absolute frame inside a render block.
       Unique note IDs distinguish overlapping same-pitch notes. */
    orch_init();
    {
        orch_event_t e={0};
        e.target_frame=32u; e.source_event_id=0x12345678u; e.note_id=300u;
        e.type=ORCH_EVENT_NOTE_ON; e.source=ORCH_EVENT_SOURCE_TONNETZ;
        e.pitch=60u; e.velocity=100u; e.part=1u; e.section=2u; e.player=3u;
        assert(orch_enqueue_event(&e));
        e.source_event_id++; e.note_id=301u;
        assert(orch_enqueue_event(&e));
        orch_render_q15(audio,32u);
        orch_get_stats(&s); assert(s.note_ons==0u && s.active_voices==0u);
        orch_render_q15(audio,1u);
        orch_get_stats(&s); assert(s.note_ons==2u && s.active_voices==2u);
        e.target_frame=40u; e.source_event_id++; e.note_id=300u;
        e.type=ORCH_EVENT_NOTE_OFF; e.velocity=0u;
        assert(orch_enqueue_event(&e));
        orch_render_q15(audio,8u);
        orch_get_stats(&s); assert(s.note_offs==1u && s.active_voices==2u);
        for(i=0;i<120000 && s.active_voices>1u;i+=256u) {
            orch_render_q15(audio,256u);
            orch_get_stats(&s);
        }
        assert(s.active_voices==1u);
    }
    /* ARP and SEQ events retain their origin at the instrument engine boundary. */
    orch_init();
    orch_set_instrument(0,ORCH_VIOLIN);
    orch_set_event_source(ORCH_SOURCE_ARP);
    assert(orch_enqueue_note_on(60,60,92,0));
    orch_set_event_source(ORCH_SOURCE_MANUAL);
    orch_set_event_source(ORCH_SOURCE_SEQ);
    assert(orch_enqueue_note_on(64,64,118,0));
    orch_set_event_source(ORCH_SOURCE_MANUAL);
    orch_render_q15(audio,64);
    orch_get_stats(&s);
    assert(s.note_ons==2 && s.arp_note_ons==1 && s.seq_note_ons==1);
    /* The complete first-pass catalogue exposes practical registers for every family. */
    {
        uint8_t low=0u,high=0u;
        assert(ORCH_INSTRUMENT_COUNT==38);
        orch_get_instrument_range(ORCH_GLOCKENSPIEL,&low,&high);
        assert(low==79u && high==108u);
        orch_get_instrument_range(ORCH_TUBA,&low,&high);
        assert(low==28u && high==67u);
        orch_get_instrument_range(ORCH_TRIANGLE,&low,&high);
        assert(low==72u && high==108u);
    }
    orch_init();
    orch_set_instrument(0,ORCH_GLOCKENSPIEL);
    assert(orch_enqueue_note_on(84,84,100,0));
    orch_render_q15(audio,64);
    assert(nonzero(audio,128));
    orch_init();
    orch_set_instrument(0,ORCH_SNARE_DRUM);
    assert(orch_enqueue_note_on(60,60,100,0));
    orch_render_q15(audio,64);
    assert(nonzero(audio,128));
    /* CC11 expression and CC2 excitation are independent, per-player controls. */
    orch_init();
    orch_set_player_expression(0u,0u);
    orch_set_player_breath(0u,32767u);
    assert(orch_enqueue_note_on(60u,60u,110u,0u));
    orch_render_q15(audio,128u);
    assert(!nonzero(audio,256u));
    orch_init();
    orch_set_player_expression(0u,32767u);
    orch_set_player_breath(0u,0u);
    assert(orch_enqueue_note_on(60u,60u,110u,0u));
    orch_render_q15(audio,128u);
    assert(!nonzero(audio,256u));
    orch_init();
    orch_set_player_expression(0u,32767u);
    orch_set_player_breath(0u,32767u);
    assert(orch_enqueue_note_on(60u,60u,110u,0u));
    orch_render_q15(audio,128u);
    assert(nonzero(audio,256u));
    /* Per-part ADSR is independent of the instrument baseline and releases from its
       current level. The attack must rise over time; note-off starts the configured release. */
    {
        orch_envelope_t env={100u,20u,100u,16384u,200u,0u};
        uint32_t first_peak,second_peak;
        orch_init();
        assert(orch_set_part_envelope(0u,&env));
        assert(orch_enqueue_note_on(60u,60u,110u,0u));
        orch_render_q15(audio,256u);
        first_peak=peak_abs(audio,512u);
        orch_render_q15(audio,256u);
        second_peak=peak_abs(audio,512u);
        assert(first_peak>0u && second_peak>first_peak);
        render_discard(6000u);
        assert(orch_enqueue_note_off(60u,0u));
        orch_render_q15(audio,256u);
        orch_get_stats(&s); assert(s.active_voices==1u);
        render_discard(10000u);
        orch_get_stats(&s); assert(s.active_voices==0u);
        orch_reset_part_envelope(0u);
        assert(!orch_set_part_envelope(4u,&env));
    }
    /* Plucked/struck profiles use a one-shot AD contour: they decay naturally even
       while the key remains held, rather than sustaining like a bowed or blown part. */
    orch_init();
    orch_set_instrument(0u,ORCH_PIANO);
    assert(orch_enqueue_note_on(60u,60u,110u,0u));
    render_discard(120000u);
    orch_get_stats(&s); assert(s.active_voices==0u);
    /* Event NOTE_OFF and ALL_OFF do not truncate one-shot percussion tails. */
    orch_init();
    orch_set_instrument(0u,ORCH_TIMPANI);
    assert(orch_enqueue_note_on(60u,60u,110u,0u));
    orch_render_q15(audio,64u);
    assert(orch_enqueue_note_off(60u,0u));
    orch_render_q15(audio,64u);
    orch_get_stats(&s); assert(s.active_voices==1u);
    orch_enqueue_all_off();
    orch_render_q15(audio,64u);
    orch_get_stats(&s); assert(s.active_voices==1u);

    /* Normalized FM1 controls use a monotonic perceptual time curve; sustain is linear
       and the preset API can read back the resolved milliseconds. */
    {
        orch_envelope_t env;
        orch_init();
        assert(orch_set_part_envelope_cc(0u,0u,0u,0u,0u,0u,0u));
        assert(orch_get_part_envelope(0u,&env));
        assert(env.attack_ms==0u && env.hold_ms==0u && env.decay_ms==0u &&
               env.sustain_q15==0u && env.release_ms==0u);
        assert(orch_set_part_envelope_cc(0u,127u,127u,127u,127u,127u,0u));
        assert(orch_get_part_envelope(0u,&env));
        assert(env.attack_ms==20000u && env.hold_ms==2000u && env.decay_ms==20000u &&
               env.sustain_q15==32767u && env.release_ms==20000u);
        assert(orch_set_part_envelope_cc(0u,64u,0u,64u,64u,64u,0u));
        assert(orch_get_part_envelope(0u,&env));
        assert(env.attack_ms>0u && env.attack_ms<20000u &&
               env.sustain_q15>16000u && env.sustain_q15<17000u);
        assert(!orch_get_part_envelope(4u,&env));
    }
    puts("ORCH engine: profile ADSR, normalized controls, CC2/CC11, one-shot decay: ok");
    return 0;
}
