/* SPDX-License-Identifier: GPL-3.0-only */
/* Compact first ORCH string-section engine.
 * Fixed storage, bounded event queue, no allocation and no floating point in render.
 * The conductor currently supplies shared expression only; it never edits note events. */
#include "orch_engine.h"
#include <stddef.h>

#define ORCH_ENV_MAX 32767u
#define ENV_SUSTAIN 22937u
#define ATTACK_STEP 18u
#define DECAY_STEP 2u
#define RELEASE_SHIFT 10u
#define BASE_GAIN 2300
#define PARTS 4u

typedef struct {
    uint32_t phase, increment, age;
    uint16_t env, velocity;
    uint8_t active, releasing, source_note, pitch, part, player, instrument;
} orch_voice_t;
typedef struct { uint8_t type, note, pitch, velocity, part; } orch_event_t;
enum { EV_ON=1, EV_OFF=2, EV_ALL_OFF=3 };

static const int16_t sine64[64] = {0,3212,6393,9512,12539,15446,18204,20787,23170,25329,27245,28898,30273,31356,32137,32609,32767,32609,32137,31356,30273,28898,27245,25329,23170,20787,18204,15446,12539,9512,6393,3212,0,-3212,-6393,-9512,-12539,-15446,-18204,-20787,-23170,-25329,-27245,-28898,-30273,-31356,-32137,-32609,-32767,-32609,-32137,-31356,-30273,-28898,-27245,-25329,-23170,-20787,-18204,-15446,-12539,-9512,-6393,-3212};
static const uint32_t phase_inc[128] = {0x000c265eu,0x000cdf51u,0x000da345u,0x000e72dfu,0x000f4ed1u,0x001037d7u,0x00112eb9u,0x00123449u,0x00134966u,0x00146efeu,0x0015a60bu,0x0016ef97u,0x00184cbbu,0x0019bea3u,0x001b4689u,0x001ce5bdu,0x001e9da2u,0x00206faeu,0x00225d72u,0x00246891u,0x002692ccu,0x0028ddfcu,0x002b4c16u,0x002ddf2eu,0x00309977u,0x00337d46u,0x00368d12u,0x0039cb7au,0x003d3b43u,0x0040df5du,0x0044bae3u,0x0048d122u,0x004d2598u,0x0051bbf7u,0x0056982bu,0x005bbe5bu,0x006132eeu,0x0066fa8bu,0x006d1a25u,0x007396f5u,0x007a7687u,0x0081bebau,0x008975c6u,0x0091a245u,0x009a4b30u,0x00a377eeu,0x00ad3057u,0x00b77cb7u,0x00c265dbu,0x00cdf517u,0x00da3449u,0x00e72de9u,0x00f4ed0du,0x01037d73u,0x0112eb8du,0x01234489u,0x01349660u,0x0146efddu,0x015a60adu,0x016ef96eu,0x0184cbb7u,0x019bea2eu,0x01b46893u,0x01ce5bd3u,0x01e9da1au,0x0206fae6u,0x0225d71au,0x02468913u,0x02692cc0u,0x028ddfb9u,0x02b4c15bu,0x02ddf2dcu,0x0309976eu,0x0337d45bu,0x0368d125u,0x039cb7a6u,0x03d3b434u,0x040df5cdu,0x044bae34u,0x048d1225u,0x04d2597fu,0x051bbf73u,0x056982b5u,0x05bbe5b7u,0x06132edcu,0x066fa8b7u,0x06d1a24au,0x07396f4bu,0x07a76869u,0x081beb99u,0x08975c67u,0x091a244au,0x09a4b2ffu,0x0a377ee6u,0x0ad3056bu,0x0b77cb6eu,0x0c265db8u,0x0cdf516eu,0x0da34494u,0x0e72de96u,0x0f4ed0d2u,0x1037d732u,0x112eb8cfu,0x12344895u,0x134965fdu,0x146efdcbu,0x15a60ad5u,0x16ef96ddu,0x184cbb70u,0x19bea2dbu,0x1b468929u,0x1ce5bd2cu,0x1e9da1a4u,0x206fae65u,0x225d719du,0x24689129u,0x2692cbfbu,0x28ddfb97u,0x2b4c15abu,0x2ddf2db9u,0x309976dfu,0x337d45b6u,0x368d1251u,0x39cb7a59u,0x3d3b4348u,0x40df5cc9u,0x44bae33au,0x48d12253u};
static orch_voice_t voices[ORCH_MAX_VOICES];
static orch_event_t events[ORCH_EVENT_CAPACITY];
static volatile uint8_t event_w, event_r;
static uint16_t player_expr[PARTS];
static uint8_t part_instrument[PARTS];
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
static int32_t voice_wave(uint32_t phase, uint32_t inc, uint8_t instrument)
{
    int32_t s = sine_interp(phase);
    int32_t h2 = 0, h3 = 0, h4 = 0;
    /* Compact instrument families: partial balance and transient colour differ,
       while all voices share one phase engine and one set of lookup tables. */
    switch (instrument) {
    case ORCH_VIOLIN: case ORCH_VIOLA: case ORCH_CELLO: case ORCH_CONTRABASS:
        if (inc < 0x40000000u) h2 = 6554;
        if (inc < 0x2aaaaaaau) h3 = 3277;
        if (inc < 0x20000000u) h4 = 983;
        break;
    case ORCH_FLUTE: case ORCH_CLARINET:
        if (inc < 0x40000000u) h2 = instrument == ORCH_CLARINET ? 1800 : 900;
        if (inc < 0x2aaaaaaau) h3 = 650;
        break;
    case ORCH_OBOE: case ORCH_BASSOON:
        if (inc < 0x40000000u) h2 = 7200;
        if (inc < 0x2aaaaaaau) h3 = 4200;
        if (inc < 0x20000000u) h4 = 1600;
        break;
    case ORCH_TRUMPET: case ORCH_TROMBONE: case ORCH_TUBA:
        if (inc < 0x40000000u) h2 = 9000;
        if (inc < 0x2aaaaaaau) h3 = 6000;
        if (inc < 0x20000000u) h4 = 3600;
        break;
    case ORCH_FRENCH_HORN:
        if (inc < 0x40000000u) h2 = 5200;
        if (inc < 0x2aaaaaaau) h3 = 2300;
        break;
    case ORCH_HARP: case ORCH_PIANO: case ORCH_CELESTA:
        if (inc < 0x40000000u) h2 = 11000;
        if (inc < 0x2aaaaaaau) h3 = 7000;
        if (inc < 0x20000000u) h4 = 3500;
        break;
    case ORCH_TIMPANI:
        if (inc < 0x40000000u) h2 = 12500;
        if (inc < 0x2aaaaaaau) h3 = 2500;
        break;
    default: break;
    }
    if (h2) s += (int32_t)(((int64_t)sine_interp(phase << 1) * h2) >> 15);
    if (h3) s += (int32_t)(((int64_t)sine_interp(phase * 3u) * h3) >> 15);
    if (h4) s += (int32_t)(((int64_t)sine_interp(phase << 2) * h4) >> 15);
    /* Slightly soften the lower string registers without adding per-voice filters. */
    return s;
}
static int queue_event(orch_event_t e)
{
    uint8_t next = (uint8_t)((event_w + 1u) & (ORCH_EVENT_CAPACITY - 1u));
    if (next == event_r) {
        uint8_t p;
        stats.event_overflows++;
        /* Never let a full queue discard note-off/all-off while a pending note-on
           can be sacrificed. The audio thread owns dequeue; producers only edit
           the bounded pending ring before publishing the new write index. */
        if (e.type == EV_ALL_OFF) {
            event_r = event_w;
            events[event_w] = e;
            event_w = (uint8_t)((event_w + 1u) & (ORCH_EVENT_CAPACITY - 1u));
            return 1;
        }
        if (e.type == EV_OFF) {
            p = event_r;
            while (p != event_w && events[p].type != EV_ON)
                p = (uint8_t)((p + 1u) & (ORCH_EVENT_CAPACITY - 1u));
            if (p != event_w) {
                events[p] = e;
                return 1;
            }
            p = event_r;
            while (p != event_w) {
                if (events[p].type == EV_OFF && events[p].note == e.note && events[p].part == e.part)
                    return 1;
                p = (uint8_t)((p + 1u) & (ORCH_EVENT_CAPACITY - 1u));
            }
            /* No queued note-on can be displaced: fail safe to all-off rather
               than risk leaving a held note stuck behind a saturated queue. */
            event_r = event_w;
            events[event_w] = (orch_event_t){EV_ALL_OFF,0,0,0,0};
            event_w = (uint8_t)((event_w + 1u) & (ORCH_EVENT_CAPACITY - 1u));
            return 1;
        }
        return 0;
    }
    events[event_w] = e;
    event_w = next;
    return 1;
}
static void start_voice(const orch_event_t *e)
{
    uint32_t i, best = ORCH_MAX_VOICES;
    for (i=0;i<ORCH_MAX_VOICES;i++) if (!voices[i].active) { best=i; break; }
    if (best == ORCH_MAX_VOICES) {
        uint32_t oldest=0xffffffffu;
        for (i=0;i<ORCH_MAX_VOICES;i++)
            if (voices[i].releasing && voices[i].age < oldest) { oldest=voices[i].age; best=i; }
        if (best == ORCH_MAX_VOICES) {
            oldest=0xffffffffu;
            for (i=0;i<ORCH_MAX_VOICES;i++)
                if (voices[i].age < oldest) { oldest=voices[i].age; best=i; }
        }
        stats.voice_steals++;
    }
    {
        orch_voice_t *v=&voices[best];
        v->phase=0;
        v->pitch=e->pitch;
        v->increment=phase_inc[e->pitch];
        v->source_note=e->note;
        v->velocity=e->velocity;
        v->part=e->part & 3u;
        v->player=(uint8_t)(best & 3u);
        v->env=0;
        v->active=1;
        v->releasing=0;
        v->age=++voice_clock;
    }
    stats.note_ons++;
}
static void release_voice(const orch_event_t *e)
{
    uint32_t i, best=ORCH_MAX_VOICES, oldest=0xffffffffu;
    for(i=0;i<ORCH_MAX_VOICES;i++) {
        orch_voice_t *v=&voices[i];
        if(v->active && !v->releasing && v->source_note==e->note && v->part==(e->part&3u) && v->age<oldest) {
            oldest=v->age; best=i;
        }
    }
    if(best<ORCH_MAX_VOICES) { voices[best].releasing=1; stats.note_offs++; }
}
static void drain_events(void)
{
    while(event_r != event_w) {
        orch_event_t e=events[event_r];
        event_r=(uint8_t)((event_r+1u)&(ORCH_EVENT_CAPACITY-1u));
        if(e.type==EV_ON) start_voice(&e);
        else if(e.type==EV_OFF) release_voice(&e);
        else if(e.type==EV_ALL_OFF) {
            uint32_t i; for(i=0;i<ORCH_MAX_VOICES;i++) if(voices[i].active) voices[i].releasing=1;
        }
    }
}
void orch_init(void)
{
    uint32_t i;
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env=0; }
    for(i=0;i<PARTS;i++) { player_expr[i]=32767u; part_instrument[i]=(uint8_t)(ORCH_VIOLIN+i); }
    event_w=event_r=0; voice_clock=0; master_gain=32767u;
    stats.rendered_frames=stats.note_ons=stats.note_offs=stats.voice_steals=stats.event_overflows=0;
    stats.active_voices=0;
}
int orch_enqueue_note_on(uint8_t source_note,uint8_t pitch,uint8_t velocity,uint8_t part)
{
    orch_event_t e={EV_ON,source_note,pitch,velocity,part};
    if(pitch>127u || velocity==0u) return 0;
    return queue_event(e);
}
int orch_enqueue_note_off(uint8_t source_note,uint8_t part)
{
    orch_event_t e={EV_OFF,source_note,0,0,part};
    return queue_event(e);
}
void orch_enqueue_all_off(void)
{
    orch_event_t e={EV_ALL_OFF,0,0,0,0}; (void)queue_event(e);
}
void orch_kill(void)
{
    uint32_t i;
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env=0; }
    event_r=event_w=0;
}
void orch_set_player_expression(uint8_t player,uint16_t q15)
{
    if(player<PARTS) player_expr[player]=q15;
}
void orch_set_instrument(uint8_t part, orch_instrument_t instrument)
{
    if (part < PARTS && instrument < ORCH_INSTRUMENT_COUNT)
        part_instrument[part] = (uint8_t)instrument;
}
void orch_set_master_gain(uint16_t q15) { master_gain=q15; }
void orch_render_q15(int32_t *out,uint32_t frames)
{
    uint32_t n,i,active=0;
    drain_events();
    for(n=0;n<frames;n++) {
        int32_t l=0,r=0;
        for(i=0;i<ORCH_MAX_VOICES;i++) {
            orch_voice_t *v=&voices[i];
            uint32_t gain;
            int32_t sample;
            if(!v->active) continue;
            if(v->releasing) {
                uint32_t drop=(v->env>>RELEASE_SHIFT)+1u;
                v->env=(uint16_t)(v->env>drop?v->env-drop:0u);
                if(!v->env) { v->active=0; continue; }
            } else if(v->env<ORCH_ENV_MAX) {
                if(v->env<ORCH_ENV_MAX-ATTACK_STEP) v->env=(uint16_t)(v->env+ATTACK_STEP);
                else v->env=ORCH_ENV_MAX;
            } else if(v->env>ENV_SUSTAIN) {
                v->env=(uint16_t)(v->env>ENV_SUSTAIN+DECAY_STEP?v->env-DECAY_STEP:ENV_SUSTAIN);
            }
            sample=voice_wave(v->phase,v->increment,v->instrument);
            v->phase+=v->increment;
            gain=((uint32_t)BASE_GAIN*v->velocity*258u)>>15;
            gain=(gain*v->env)>>15;
            gain=(gain*player_expr[v->part])>>15;
            gain=(gain*master_gain)>>15;
            sample=(int32_t)(((int64_t)sample*gain)>>15);
            /* Four stable player positions create a coherent but non-identical section spread. */
            {
                static const uint16_t pan[4]={8192u,16384u,24576u,32767u};
                uint32_t p=pan[v->player];
                l+=(int32_t)(((int64_t)sample*(32767u-p))>>15);
                r+=(int32_t)(((int64_t)sample*p)>>15);
            }
            active++;
        }
        if(l>32767) l=32767; else if(l< -32768) l=-32768;
        if(r>32767) r=32767; else if(r< -32768) r=-32768;
        out[2u*n]=l; out[2u*n+1u]=r;
    }
    stats.rendered_frames+=frames;
    stats.active_voices=(uint8_t)active;
}
void orch_get_stats(orch_stats_t *out)
{
    uint32_t i,n=0;
    if(!out) return;
    for(i=0;i<ORCH_MAX_VOICES;i++) n+=voices[i].active!=0;
    stats.active_voices=(uint8_t)n;
    *out=stats;
}
