/* SPDX-License-Identifier: GPL-3.0-only */
/* Compact first ORCH string-section engine.
 * Fixed storage, bounded event queue, no allocation and no floating point in render.
 * The conductor currently supplies shared expression only; it never edits note events. */
#include "orch_engine.h"
#include "orch_event.h"
#include "orch_sequence.h"
#include <stddef.h>

#define ORCH_ENV_MAX 32767u
#define ORCH_ENV_Q16_MAX (32767u << 16)
#define ORCH_SAMPLE_RATE 44100u
#define BASE_GAIN 2300
#define PARTS ORCH_PART_COUNT
enum { ENV_OFF=0, ENV_ATTACK, ENV_HOLD, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE };

typedef struct {
    uint32_t phase, increment, age, source_event_id, noise_state;
    uint32_t env_q16, env_step_q16, env_target_q16, env_remaining;
    uint32_t attack_frames, hold_frames, decay_frames, release_frames;
    uint16_t velocity, note_id, transient_env, sustain_q15;
    uint8_t active, releasing, env_stage, one_shot;
    uint8_t source_note, pitch, part, player, instrument, source;
    uint8_t section, articulation;
} orch_voice_t;
enum { EV_ON=1, EV_OFF=2, EV_ALL_OFF=3 };

static const int16_t sine64[64] = {0,3212,6393,9512,12539,15446,18204,20787,23170,25329,27245,28898,30273,31356,32137,32609,32767,32609,32137,31356,30273,28898,27245,25329,23170,20787,18204,15446,12539,9512,6393,3212,0,-3212,-6393,-9512,-12539,-15446,-18204,-20787,-23170,-25329,-27245,-28898,-30273,-31356,-32137,-32609,-32767,-32609,-32137,-31356,-30273,-28898,-27245,-25329,-23170,-20787,-18204,-15446,-12539,-9512,-6393,-3212};
static const uint32_t phase_inc[128] = {796254u,843601u,893765u,946911u,1003217u,1062871u,1126073u,1193033u,1263974u,1339134u,1418763u,1503127u,1592507u,1687203u,1787529u,1893821u,2006434u,2125742u,2252146u,2386065u,2527948u,2678268u,2837526u,3006254u,3185015u,3374406u,3575058u,3787642u,4012867u,4251485u,4504291u,4772130u,5055896u,5356535u,5675051u,6012507u,6370030u,6748811u,7150117u,7575285u,8025735u,8502970u,9008582u,9544261u,10111792u,10713070u,11350103u,12025015u,12740059u,13497623u,14300233u,15150569u,16051469u,17005939u,18017165u,19088521u,20223584u,21426141u,22700205u,24050030u,25480119u,26995246u,28600467u,30301139u,32102938u,34011878u,36034330u,38177043u,40447168u,42852281u,45400411u,48100060u,50960238u,53990491u,57200933u,60602278u,64205876u,68023757u,72068660u,76354085u,80894335u,85704563u,90800821u,96200119u,101920476u,107980983u,114401866u,121204555u,128411753u,136047513u,144137319u,152708170u,161788671u,171409126u,181601643u,192400238u,203840952u,215961966u,228803732u,242409110u,256823506u,272095026u,288274639u,305416341u,323577341u,342818251u,363203285u,384800477u,407681904u,431923931u,457607465u,484818220u,513647012u,544190053u,576549277u,610832681u,647154683u,685636503u,726406571u,769600953u,815363807u,863847862u,915214929u,969636441u,1027294024u,1088380105u,1153098554u,1221665363u};
static orch_voice_t voices[ORCH_MAX_VOICES];
static orch_event_queue_t event_queue;
static volatile uint32_t render_frame;
static uint32_t next_source_event_id;
static uint16_t player_expr[PARTS];
static uint16_t player_breath[PARTS];
static uint16_t part_pan[PARTS];
static orch_reverb_t shared_room;
static uint8_t part_instrument[PARTS];
static orch_envelope_t part_envelope[PARTS];
static uint8_t part_envelope_override[PARTS];
static uint8_t event_source;
static uint16_t master_gain;
static uint32_t voice_clock;
static orch_stats_t stats;

static int32_t sine_interp(uint32_t phase)
{
    uint32_t i = phase >> 26;
    uint32_t f = (phase >> 10) & 0xffffu;
    int32_t a = sine64[i & 63u], b = sine64[(i + 1u) & 63u];
    return a + (int32_t)(((int64_t)(b - a) * f) >> 16);
}
typedef struct {
    uint16_t h2,h3,h4;
    uint16_t attack_ms,hold_ms,decay_ms,sustain_q15,release_ms,noise;
    uint8_t one_shot,noise_decay_shift,low_note,high_note;
} orch_instrument_profile_t;
#define PROF(h2,h3,h4,a,h,d,s,r,n,os,nds,lo,hi) {h2,h3,h4,a,h,d,s,r,n,os,nds,lo,hi}
/* Profile envelopes describe the instrument's natural response. These are compact
   synthesis starting points, not claims of complete physical/acoustic modelling. */
static const orch_instrument_profile_t instrument_profile[ORCH_INSTRUMENT_COUNT] = {
    PROF(7000,3600,1300,38,12,170,25000,320,450,0,14,55,103), /* violin */
    PROF(6200,3000,900,42,12,190,24800,350,400,0,14,48,96), /* viola */
    PROF(5600,2400,700,55,14,220,24500,410,350,0,14,36,84), /* cello */
    PROF(4700,1700,400,70,16,250,24000,470,300,0,14,28,67), /* contrabass */
    PROF(300,4200,1600,12,0,100,27500,130,700,0,14,74,108), /* piccolo */
    PROF(900,650,180,24,0,130,27000,180,650,0,14,60,96), /* flute */
    PROF(1200,900,250,28,0,150,26800,210,750,0,14,53,89), /* alto flute */
    PROF(7200,4200,1600,14,0,110,26500,170,650,0,14,58,91), /* oboe */
    PROF(6000,3600,1300,22,0,150,26000,220,700,0,14,48,84), /* English horn */
    PROF(900,5000,1700,12,0,100,27000,140,550,0,14,65,100), /* E-flat clarinet */
    PROF(1800,900,350,18,0,120,26800,160,500,0,14,50,94), /* clarinet */
    PROF(3900,2300,900,22,0,160,26500,220,600,0,14,34,82), /* bass clarinet */
    PROF(6100,2700,900,28,0,170,26000,240,750,0,14,34,78), /* bassoon */
    PROF(5000,1900,500,35,0,190,25500,280,700,0,14,22,64), /* contrabassoon */
    PROF(9000,6000,3600,18,8,130,26000,190,400,0,14,54,94), /* trumpet */
    PROF(7500,4800,2500,20,8,140,26000,200,350,0,14,55,94), /* cornet */
    PROF(6200,3400,1400,24,8,160,25800,230,450,0,14,48,86), /* flugelhorn */
    PROF(5200,2300,1000,38,12,190,25500,280,300,0,14,41,82), /* French horn */
    PROF(8000,5000,2500,24,8,150,26000,210,350,0,14,40,77), /* trombone */
    PROF(6200,3400,1400,28,8,170,25800,240,400,0,14,34,72), /* bass trombone */
    PROF(6600,3900,1600,25,8,160,26000,220,350,0,14,34,76), /* euphonium */
    PROF(5000,2700,1000,34,8,190,25500,260,300,0,14,28,67), /* tuba */
    PROF(10000,6500,3000,2,0,1900,0,700,1300,1,12,24,103), /* harp */
    PROF(12000,7500,4500,3,0,2600,0,260,1800,1,12,21,108), /* piano */
    PROF(14000,9000,6000,2,0,1800,0,380,1200,1,12,60,108), /* celesta */
    PROF(4000,1200,300,5,0,15,32767,65,250,0,14,36,96), /* organ */
    PROF(12500,2500,1000,3,0,1800,0,900,1800,1,12,36,84), /* timpani */
    PROF(15000,10000,7000,2,0,1500,0,800,700,1,12,79,108), /* glockenspiel */
    PROF(14000,8500,5000,2,0,850,0,650,1000,1,12,65,96), /* xylophone */
    PROF(11000,5000,2200,3,0,1100,0,700,900,1,12,45,88), /* marimba */
    PROF(9000,5000,2000,3,0,1800,0,850,800,1,13,53,89), /* vibraphone */
    PROF(13000,8000,6000,3,0,2400,0,1200,1600,1,13,48,84), /* tubular bells */
    PROF(4000,10000,7000,2,0,3200,0,1600,10500,1,14,72,108), /* triangle */
    PROF(2500,4000,5000,3,0,4200,0,2200,14000,1,15,45,96), /* cymbals */
    PROF(6000,2500,1000,2,0,900,0,650,12500,1,13,38,76), /* snare drum */
    PROF(12000,2000,500,2,0,650,0,420,6500,1,13,28,60), /* bass drum */
    PROF(3500,4000,3000,3,0,4800,0,2600,14500,1,15,36,84), /* tam-tam */
    PROF(10000,3000,500,2,0,500,0,400,4500,1,12,60,96) /* woodblock */
};
#undef PROF
static uint32_t envelope_ms_to_frames(uint16_t ms)
{
    uint32_t frames;
    if(ms>ORCH_ENVELOPE_MAX_MS) ms=(uint16_t)ORCH_ENVELOPE_MAX_MS;
    frames=((uint32_t)ms*ORCH_SAMPLE_RATE+500u)/1000u;
    return frames?frames:0u;
}
static void envelope_begin_ramp(orch_voice_t *v,uint8_t stage,uint32_t target,uint32_t frames)
{
    uint32_t diff;
    v->env_stage=stage;
    v->env_target_q16=target;
    v->env_remaining=frames;
    diff=(target>v->env_q16)?(target-v->env_q16):(v->env_q16-target);
    if(!frames || !diff) v->env_step_q16=0u;
    else {
        v->env_step_q16=(diff+frames-1u)/frames;
        if(!v->env_step_q16) v->env_step_q16=1u;
    }
}
static void envelope_begin_decay(orch_voice_t *v)
{
    uint32_t target=(uint32_t)v->sustain_q15<<16;
    envelope_begin_ramp(v,ENV_DECAY,target,v->decay_frames);
    if(!v->env_remaining) {
        v->env_q16=target;
        if(v->one_shot && !v->sustain_q15) { v->active=0u; v->env_stage=ENV_OFF; }
        else v->env_stage=ENV_SUSTAIN;
    }
}
static void envelope_after_attack(orch_voice_t *v)
{
    v->env_q16=ORCH_ENV_Q16_MAX;
    if(v->hold_frames) {
        v->env_stage=ENV_HOLD;
        v->env_remaining=v->hold_frames;
    } else envelope_begin_decay(v);
}
static void envelope_start(orch_voice_t *v)
{
    envelope_begin_ramp(v,ENV_ATTACK,ORCH_ENV_Q16_MAX,v->attack_frames);
    if(!v->env_remaining) envelope_after_attack(v);
}
static void envelope_release(orch_voice_t *v)
{
    if(!v->active || v->env_stage==ENV_RELEASE) return;
    v->releasing=1u;
    envelope_begin_ramp(v,ENV_RELEASE,0u,v->release_frames);
    if(!v->env_remaining) {
        v->env_q16=0u;
        v->env_stage=ENV_OFF;
        v->active=0u;
    }
}
static void envelope_advance(orch_voice_t *v)
{
    if(!v->active) return;
    if(v->env_stage==ENV_HOLD) {
        if(v->env_remaining) --v->env_remaining;
        if(!v->env_remaining) envelope_begin_decay(v);
        return;
    }
    if(v->env_stage==ENV_ATTACK || v->env_stage==ENV_DECAY || v->env_stage==ENV_RELEASE) {
        if(v->env_remaining) {
            if(v->env_q16<v->env_target_q16) {
                uint32_t next=v->env_q16+v->env_step_q16;
                v->env_q16=(next>v->env_target_q16)?v->env_target_q16:next;
            } else if(v->env_q16>v->env_target_q16) {
                v->env_q16=(v->env_q16-v->env_target_q16>v->env_step_q16)?
                    v->env_q16-v->env_step_q16:v->env_target_q16;
            }
            --v->env_remaining;
        }
        if(!v->env_remaining) {
            v->env_q16=v->env_target_q16;
            if(v->env_stage==ENV_ATTACK) envelope_after_attack(v);
            else if(v->env_stage==ENV_DECAY) {
                if(v->one_shot && !v->sustain_q15) { v->active=0u; v->env_stage=ENV_OFF; }
                else v->env_stage=ENV_SUSTAIN;
            } else if(v->env_stage==ENV_RELEASE) { v->active=0u; v->env_stage=ENV_OFF; }
        }
    }
}
static void envelope_from_profile(orch_envelope_t *e,const orch_instrument_profile_t *p)
{
    e->attack_ms=p->attack_ms; e->hold_ms=p->hold_ms; e->decay_ms=p->decay_ms;
    e->sustain_q15=p->sustain_q15; e->release_ms=p->release_ms; e->one_shot=p->one_shot;
}
static int32_t voice_wave(orch_voice_t *v)
{
    const orch_instrument_profile_t *p=&instrument_profile[v->instrument];
    uint32_t inc=v->increment;
    int32_t sample=sine_interp(v->phase);
    if(p->h2 && inc<0x40000000u)
        sample+=(int32_t)(((int64_t)sine_interp(v->phase*2u)*p->h2)>>15);
    if(p->h3 && inc<0x2AAAAAAAu)
        sample+=(int32_t)(((int64_t)sine_interp(v->phase*3u)*p->h3)>>15);
    if(p->h4 && inc<0x20000000u)
        sample+=(int32_t)(((int64_t)sine_interp(v->phase*4u)*p->h4)>>15);
    if(p->noise && v->transient_env) {
        uint32_t x=v->noise_state;
        int32_t noise;
        x^=x<<13; x^=x>>17; x^=x<<5; v->noise_state=x;
        noise=(int32_t)(x>>16)-32768;
        noise=(int32_t)(((int64_t)noise*p->noise)>>15);
        sample+=(int32_t)(((int64_t)noise*v->transient_env)>>15);
        v->transient_env=(uint16_t)(v->transient_env>((v->transient_env>>p->noise_decay_shift)+1u)?
            v->transient_env-((v->transient_env>>p->noise_decay_shift)+1u):0u);
    }
    return sample;
}
static void start_voice(const orch_event_t *e)
{
    uint32_t i, best = ORCH_MAX_VOICES, part_count = 0u;
    uint32_t oldest = 0xffffffffu, oldest_releasing = 0xffffffffu;
    /* Each Tonnetz lane/part receives a fair share of the fixed pool. */
    for (i=0;i<ORCH_MAX_VOICES;i++) {
        if (!voices[i].active) {
            if (best == ORCH_MAX_VOICES) best = i;
        } else if (voices[i].part == e->part) {
            ++part_count;
        }
    }
    if (part_count >= ORCH_VOICES_PER_PART) {
        best = ORCH_MAX_VOICES;
        for (i=0;i<ORCH_MAX_VOICES;i++) {
            if (voices[i].active && voices[i].part == e->part) {
                if (voices[i].releasing && voices[i].age < oldest_releasing) {
                    oldest_releasing = voices[i].age;
                    best = i;
                }
                if (voices[i].age < oldest) oldest = voices[i].age;
            }
        }
        if (best == ORCH_MAX_VOICES) {
            for (i=0;i<ORCH_MAX_VOICES;i++)
                if (voices[i].active && voices[i].part == e->part &&
                    voices[i].age == oldest) { best = i; break; }
        }
        stats.voice_steals++;
    } else if (best == ORCH_MAX_VOICES) {
        /* Defensive fallback: preserve note correctness if a future caller bypasses the part cap. */
        oldest_releasing = oldest = 0xffffffffu;
        for (i=0;i<ORCH_MAX_VOICES;i++) {
            if (voices[i].releasing && voices[i].age < oldest_releasing) {
                oldest_releasing = voices[i].age;
                best = i;
            }
            if (voices[i].age < oldest) oldest = voices[i].age;
        }
        if (best == ORCH_MAX_VOICES) {
            for (i=0;i<ORCH_MAX_VOICES;i++)
                if (voices[i].active && voices[i].age == oldest) { best = i; break; }
        }
        stats.voice_steals++;
    }
    {
        orch_voice_t *v=&voices[best];
        v->phase=0;
        v->pitch=e->pitch;
        v->increment=phase_inc[e->pitch];
        v->source_note=(uint8_t)e->note_id;
        v->note_id=e->note_id;
        v->source_event_id=e->source_event_id;
        v->velocity=e->velocity;
        v->part=e->part;
        v->instrument=part_instrument[v->part];
        v->source=e->source;
        {
            const orch_envelope_t *pe=&part_envelope[v->part];
            v->attack_frames=envelope_ms_to_frames(pe->attack_ms);
            v->hold_frames=envelope_ms_to_frames(pe->hold_ms);
            v->decay_frames=envelope_ms_to_frames(pe->decay_ms);
            v->release_frames=envelope_ms_to_frames(pe->release_ms);
            v->sustain_q15=pe->sustain_q15;
            v->one_shot=pe->one_shot;
        }
        v->noise_state=0x9E3779B9u^e->source_event_id^((uint32_t)e->pitch<<16)^e->note_id;
        if(!v->noise_state) v->noise_state=1u;
        v->transient_env=32767u;
        v->player=(e->player<PARTS)?e->player:(uint8_t)(best & 3u);
        v->section=e->section;
        v->articulation=e->articulation;
        v->env_q16=0u;
        v->active=1u;
        v->releasing=0u;
        v->age=++voice_clock;
        envelope_start(v);
    }
    stats.note_ons++;
    if(e->source==ORCH_EVENT_SOURCE_ARP) stats.arp_note_ons++;
    else if(e->source==ORCH_EVENT_SOURCE_SEQ) stats.seq_note_ons++;
}
static void release_voice(const orch_event_t *e)
{
    uint32_t i, best=ORCH_MAX_VOICES, oldest=0xffffffffu;
    for(i=0;i<ORCH_MAX_VOICES;i++) {
        orch_voice_t *v=&voices[i];
        /* One-shot plucked/struck voices own their natural decay. A generated
           NOTE_OFF must not cut off the instrument's transient/tail. */
        if(v->active && !v->one_shot && !v->releasing &&
           v->note_id==e->note_id && v->part==e->part && v->age<oldest) {
            oldest=v->age; best=i;
        }
    }
    if(best<ORCH_MAX_VOICES) { envelope_release(&voices[best]); stats.note_offs++; }
}
static void apply_event(const orch_event_t *e)
{
    if(e->type==ORCH_EVENT_NOTE_ON) start_voice(e);
    else if(e->type==ORCH_EVENT_NOTE_OFF) release_voice(e);
    else if(e->type==ORCH_EVENT_ALL_OFF) {
        uint32_t i;
        for(i=0;i<ORCH_MAX_VOICES;i++)
            if(voices[i].active && !voices[i].one_shot)
                envelope_release(&voices[i]);
    }
    /* CONTROL and ARTICULATION remain metadata until M3/M4 implement them. */
}
void orch_init(void)
{
    uint32_t i;
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env_q16=0u; }
    for(i=0;i<PARTS;i++) {
        player_expr[i]=32767u; player_breath[i]=32767u; part_instrument[i]=0u;
        part_pan[i]=(uint16_t)(4096u+(uint32_t)i*8192u);
        part_envelope_override[i]=0u;
        part_envelope[i].attack_ms=25u; part_envelope[i].hold_ms=0u;
        part_envelope[i].decay_ms=120u; part_envelope[i].sustain_q15=26000u;
        part_envelope[i].release_ms=220u; part_envelope[i].one_shot=0u;
    }
    orch_event_queue_init(&event_queue);
    orch_sequence_init();
    orch_reverb_init(&shared_room, 0);
    orch_set_instrument(0u,ORCH_CONTRABASS);
    orch_set_instrument(1u,ORCH_CELLO);
    orch_set_instrument(2u,ORCH_VIOLA);
    orch_set_instrument(3u,ORCH_VIOLIN);
    render_frame=0u; next_source_event_id=1u;
    voice_clock=0; master_gain=32767u; event_source=ORCH_SOURCE_MANUAL;
    stats.rendered_frames=stats.note_ons=stats.note_offs=stats.arp_note_ons=stats.seq_note_ons=stats.voice_steals=stats.event_overflows=0;
    stats.active_voices=0;
}
static uint8_t current_event_source(void)
{
    if(event_source==ORCH_SOURCE_ARP) return ORCH_EVENT_SOURCE_ARP;
    if(event_source==ORCH_SOURCE_SEQ) return ORCH_EVENT_SOURCE_SEQ;
    return ORCH_EVENT_SOURCE_LIVE;
}
int orch_enqueue_event(const orch_event_t *event)
{
    int accepted;
    if(!event || event->part>=PARTS) return 0;
    if(event->type==ORCH_EVENT_NOTE_ON && (event->pitch>127u || event->velocity==0u)) return 0;
    accepted=orch_event_queue_push(&event_queue,event);
    stats.event_overflows=event_queue.overflow_count;
    return accepted;
}
int orch_enqueue_note_on(uint8_t source_note,uint8_t pitch,uint8_t velocity,uint8_t part)
{
    orch_event_t e={0};
    e.target_frame=render_frame; e.source_event_id=next_source_event_id++;
    e.note_id=source_note; e.type=ORCH_EVENT_NOTE_ON; e.source=current_event_source();
    e.pitch=pitch; e.velocity=velocity; e.part=(uint8_t)(part&3u);
    e.section=e.part; e.player=255u; e.priority=128u;
    return orch_enqueue_event(&e);
}
int orch_enqueue_note_off(uint8_t source_note,uint8_t part)
{
    orch_event_t e={0};
    e.target_frame=render_frame; e.source_event_id=next_source_event_id++;
    e.note_id=source_note; e.type=ORCH_EVENT_NOTE_OFF; e.source=current_event_source();
    e.part=(uint8_t)(part&3u); e.section=e.part; e.player=255u; e.priority=255u;
    return orch_enqueue_event(&e);
}
uint32_t orch_get_render_frame(void) { return render_frame; }
void orch_enqueue_all_off(void)
{
    orch_event_t e={0};
    e.target_frame=render_frame; e.source_event_id=next_source_event_id++;
    e.type=ORCH_EVENT_ALL_OFF; e.source=ORCH_EVENT_SOURCE_PERFORMANCE; e.priority=255u;
    (void)orch_enqueue_event(&e);
}
void orch_kill(void)
{
    uint32_t i;
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env_q16=0u; voices[i].env_stage=ENV_OFF; }
    orch_event_queue_init(&event_queue);
    orch_sequence_reset();
}
void orch_set_event_source(orch_source_t source) { event_source=(uint8_t)(source<=ORCH_SOURCE_SEQ?source:ORCH_SOURCE_MANUAL); }
void orch_set_player_expression(uint8_t player,uint16_t q15)
{
    if(player<PARTS) player_expr[player]=q15;
}
void orch_set_player_breath(uint8_t player,uint16_t q15)
{
    if(player<PARTS) player_breath[player]=q15;
}
uint16_t orch_get_player_expression(uint8_t player)
{
    return player<PARTS?player_expr[player]:0u;
}
uint16_t orch_get_player_breath(uint8_t player)
{
    return player<PARTS?player_breath[player]:0u;
}
void orch_set_part_pan(uint8_t part,uint16_t pan_q15)
{
    if(part<PARTS) part_pan[part]=pan_q15>32767u?32767u:pan_q15;
}
uint16_t orch_get_part_pan(uint8_t part)
{
    return part<PARTS?part_pan[part]:0u;
}
void orch_reverb_set_control(orch_reverb_param_t parameter,uint8_t value)
{
    orch_reverb_set_parameter(&shared_room,parameter,value);
}
uint8_t orch_reverb_get_control(orch_reverb_param_t parameter)
{
    return orch_reverb_get_parameter(&shared_room,parameter);
}
static uint8_t orch_instrument_family(orch_instrument_t instrument)
{
    if(instrument<=ORCH_CONTRABASS) return ORCH_ARP_FAMILY_STRINGS;
    if(instrument<=ORCH_CONTRABASSOON) return ORCH_ARP_FAMILY_WOODWIND;
    if(instrument<=ORCH_TUBA) return ORCH_ARP_FAMILY_BRASS;
    if(instrument<=ORCH_ORGAN) return ORCH_ARP_FAMILY_PLUCKED;
    return ORCH_ARP_FAMILY_PERCUSSION;
}
void orch_get_instrument_range(orch_instrument_t instrument,uint8_t *low,uint8_t *high)
{
    if(instrument>=ORCH_INSTRUMENT_COUNT) instrument=ORCH_VIOLIN;
    if(low) *low=instrument_profile[instrument].low_note;
    if(high) *high=instrument_profile[instrument].high_note;
}
void orch_set_instrument(uint8_t part,orch_instrument_t instrument)
{
    if(part<PARTS && instrument<ORCH_INSTRUMENT_COUNT) {
        part_instrument[part]=(uint8_t)instrument;
        if(!part_envelope_override[part])
            envelope_from_profile(&part_envelope[part],&instrument_profile[instrument]);
        orch_sequence_set_part_family(part,orch_instrument_family(instrument));
        orch_sequence_set_part_range(part,instrument_profile[instrument].low_note,
                                     instrument_profile[instrument].high_note);
    }
}
int orch_set_part_envelope(uint8_t part,const orch_envelope_t *envelope)
{
    orch_envelope_t e;
    if(part>=PARTS || !envelope) return 0;
    e=*envelope;
    if(e.attack_ms>ORCH_ENVELOPE_MAX_MS) e.attack_ms=(uint16_t)ORCH_ENVELOPE_MAX_MS;
    if(e.hold_ms>ORCH_ENVELOPE_MAX_MS) e.hold_ms=(uint16_t)ORCH_ENVELOPE_MAX_MS;
    if(e.decay_ms>ORCH_ENVELOPE_MAX_MS) e.decay_ms=(uint16_t)ORCH_ENVELOPE_MAX_MS;
    if(e.release_ms>ORCH_ENVELOPE_MAX_MS) e.release_ms=(uint16_t)ORCH_ENVELOPE_MAX_MS;
    if(e.sustain_q15>32767u) e.sustain_q15=32767u;
    e.one_shot=e.one_shot?1u:0u;
    part_envelope[part]=e;
    part_envelope_override[part]=1u;
    return 1;
}
void orch_reset_part_envelope(uint8_t part)
{
    if(part>=PARTS) return;
    part_envelope_override[part]=0u;
    envelope_from_profile(&part_envelope[part],&instrument_profile[part_instrument[part]]);
}
/* Cubic time taper: useful 1 ms-scale resolution at the bottom, up to 20 s at 127.
   Called only by the control/API path; the audio sample loop never divides. */
static uint16_t envelope_cc_time_ms(uint8_t value,uint16_t maximum_ms)
{
    uint64_t x=value;
    if(!value) return 0u;
    return (uint16_t)(1u+((uint64_t)(maximum_ms-1u)*x*x*x)/(127u*127u*127u));
}
int orch_set_part_envelope_cc(uint8_t part,uint8_t attack,uint8_t hold,uint8_t decay,
                              uint8_t sustain,uint8_t release,uint8_t one_shot)
{
    orch_envelope_t e;
    e.attack_ms=envelope_cc_time_ms(attack,ORCH_ENVELOPE_MAX_MS);
    e.hold_ms=envelope_cc_time_ms(hold,2000u);
    e.decay_ms=envelope_cc_time_ms(decay,ORCH_ENVELOPE_MAX_MS);
    e.sustain_q15=(uint16_t)(((uint32_t)sustain*32767u+63u)/127u);
    e.release_ms=envelope_cc_time_ms(release,ORCH_ENVELOPE_MAX_MS);
    e.one_shot=one_shot?1u:0u;
    return orch_set_part_envelope(part,&e);
}
int orch_get_part_envelope(uint8_t part,orch_envelope_t *envelope)
{
    if(part>=PARTS || !envelope) return 0;
    *envelope=part_envelope[part];
    return 1;
}
void orch_set_master_gain(uint16_t q15) { master_gain=q15; }
static int16_t orch_clip16(int32_t x)
{
    if(x>32767) return 32767;
    if(x< -32768) return -32768;
    return (int16_t)x;
}
void orch_render_q15(int32_t *out,uint32_t frames)
{
    uint32_t n,i,active=0;
    for(n=0;n<frames;n++) {
        orch_event_t event;
        int32_t l=0,r=0;
        int32_t section_l_acc[ORCH_REVERB_SECTIONS]={0,0,0,0};
        int32_t section_r_acc[ORCH_REVERB_SECTIONS]={0,0,0,0};
        int16_t section_l[ORCH_REVERB_SECTIONS],section_r[ORCH_REVERB_SECTIONS];
        int16_t wet_l=0,wet_r=0;
        while(orch_event_queue_pop_due(&event_queue,render_frame,&event))
            apply_event(&event);
        for(i=0;i<ORCH_MAX_VOICES;i++) {
            orch_voice_t *v=&voices[i];
            uint32_t gain;
            int32_t sample,vl,vr;
            uint32_t p;
            if(!v->active) continue;
            envelope_advance(v);
            if(!v->active) continue;
            sample=voice_wave(v);
            v->phase+=v->increment;
            gain=((uint32_t)BASE_GAIN*v->velocity*258u)>>15;
            gain=(gain*(v->env_q16>>16))>>15;
            gain=(gain*player_breath[v->part])>>15;
            gain=(gain*player_expr[v->part])>>15;
            gain=(gain*master_gain)>>15;
            sample=(int32_t)(((int64_t)sample*gain)>>15);
            p=part_pan[v->part];
            vl=(int32_t)(((int64_t)sample*(32767u-p))>>15);
            vr=(int32_t)(((int64_t)sample*p)>>15);
            l+=vl; r+=vr;
            if(v->part<ORCH_REVERB_SECTIONS) {
                section_l_acc[v->part]+=vl;
                section_r_acc[v->part]+=vr;
            }
            active++;
        }
        for(i=0;i<ORCH_REVERB_SECTIONS;i++) {
            section_l[i]=orch_clip16(section_l_acc[i]);
            section_r[i]=orch_clip16(section_r_acc[i]);
        }
        orch_reverb_process_frame(&shared_room,section_l,section_r,&wet_l,&wet_r);
        l+=wet_l; r+=wet_r;
        out[2u*n]=orch_clip16(l);
        out[2u*n+1u]=orch_clip16(r);
        render_frame++;
    }
    stats.rendered_frames+=frames;
    stats.active_voices=(uint8_t)active;
}
void orch_get_stats(orch_stats_t *out)
{
    uint32_t i,n=0,rel=0,longest=0;
    if(!out) return;
    for(i=0;i<ORCH_MAX_VOICES;i++) {
        if(voices[i].active) {
            ++n;
            if(voices[i].releasing) {
                ++rel;
                if(voices[i].env_remaining>longest) longest=voices[i].env_remaining;
            }
        }
    }
    stats.active_voices=(uint8_t)n;
    stats.releasing_voices=(uint8_t)rel;
    for(i=0;i<ORCH_PART_COUNT;i++) stats.part_active_voices[i]=0u;
    for(i=0;i<ORCH_MAX_VOICES;i++)
        if(voices[i].active && voices[i].part<ORCH_PART_COUNT)
            ++stats.part_active_voices[voices[i].part];
    stats.longest_envelope_remaining=longest;
    stats.event_overflows=event_queue.overflow_count;
    *out=stats;
}
