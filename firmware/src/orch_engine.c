/* SPDX-License-Identifier: GPL-3.0-only */
/* Compact first ORCH string-section engine.
 * Fixed storage, bounded event queue, no allocation and no floating point in render.
 * The conductor currently supplies shared expression only; it never edits note events. */
#include "orch_engine.h"
#include "orch_event.h"
#include "orch_sequence.h"
#include <stddef.h>

#define ORCH_ENV_MAX 32767u
#define ENV_SUSTAIN 22937u
#define ATTACK_STEP 18u
#define DECAY_STEP 2u
#define RELEASE_SHIFT 10u
#define BASE_GAIN 2300
#define PARTS 4u

typedef struct {
    uint32_t phase, increment, age, source_event_id;
    uint16_t env, velocity, attack_step, note_id;
    uint8_t active, releasing, source_note, pitch, part, player, instrument, source;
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
static uint8_t part_instrument[PARTS];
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
static int32_t voice_wave(uint32_t phase, uint32_t inc, uint8_t instrument)
{
    int32_t s = sine_interp(phase);
    int32_t h2 = 0, h3 = 0, h4 = 0;
    /* Compact instrument families: partial balance and transient colour differ,
       while all voices share one phase engine and one set of lookup tables. */
    switch (instrument) {
    case ORCH_VIOLIN:
        if (inc < 0x40000000u) h2=7000;
        if (inc < 0x2aaaaaaau) h3=3600;
        if (inc < 0x20000000u) h4=1300;
        break;
    case ORCH_VIOLA:
        if (inc < 0x40000000u) h2=6200;
        if (inc < 0x2aaaaaaau) h3=3000;
        if (inc < 0x20000000u) h4=900;
        break;
    case ORCH_CELLO:
        if (inc < 0x40000000u) h2=5600;
        if (inc < 0x2aaaaaaau) h3=2400;
        if (inc < 0x20000000u) h4=700;
        break;
    case ORCH_CONTRABASS:
        if (inc < 0x40000000u) h2=4700;
        if (inc < 0x2aaaaaaau) h3=1700;
        break;
    case ORCH_PICCOLO:
        if (inc < 0x40000000u) h2=300;
        if (inc < 0x2aaaaaaau) h3=4200;
        if (inc < 0x20000000u) h4=1600;
        break;
    case ORCH_FLUTE:
        if (inc < 0x40000000u) h2=900;
        if (inc < 0x2aaaaaaau) h3=650;
        break;
    case ORCH_CLARINET:
        if (inc < 0x40000000u) h2=1800;
        if (inc < 0x2aaaaaaau) h3=900;
        break;
    case ORCH_BASS_CLARINET:
        if (inc < 0x40000000u) h2=3900;
        if (inc < 0x2aaaaaaau) h3=2300;
        break;
    case ORCH_OBOE:
        if (inc < 0x40000000u) h2=7200;
        if (inc < 0x2aaaaaaau) h3=4200;
        if (inc < 0x20000000u) h4=1600;
        break;
    case ORCH_BASSOON:
        if (inc < 0x40000000u) h2=6100;
        if (inc < 0x2aaaaaaau) h3=2700;
        break;
    case ORCH_CONTRABASSOON:
        if (inc < 0x40000000u) h2=5000;
        if (inc < 0x2aaaaaaau) h3=1900;
        break;
    case ORCH_TRUMPET:
        if (inc < 0x40000000u) h2=9000;
        if (inc < 0x2aaaaaaau) h3=6000;
        if (inc < 0x20000000u) h4=3600;
        break;
    case ORCH_FRENCH_HORN:
        if (inc < 0x40000000u) h2=5200;
        if (inc < 0x2aaaaaaau) h3=2300;
        break;
    case ORCH_TROMBONE:
        if (inc < 0x40000000u) h2=8000;
        if (inc < 0x2aaaaaaau) h3=5000;
        if (inc < 0x20000000u) h4=2500;
        break;
    case ORCH_BASS_TROMBONE:
        if (inc < 0x40000000u) h2=6200;
        if (inc < 0x2aaaaaaau) h3=3400;
        break;
    case ORCH_EUPHONIUM:
        if (inc < 0x40000000u) h2=6600;
        if (inc < 0x2aaaaaaau) h3=3900;
        break;
    case ORCH_TUBA:
        if (inc < 0x40000000u) h2=5000;
        if (inc < 0x2aaaaaaau) h3=2700;
        break;
    case ORCH_HARP:
        if (inc < 0x40000000u) h2=10000;
        if (inc < 0x2aaaaaaau) h3=6500;
        if (inc < 0x20000000u) h4=3000;
        break;
    case ORCH_PIANO:
        if (inc < 0x40000000u) h2=12000;
        if (inc < 0x2aaaaaaau) h3=7500;
        if (inc < 0x20000000u) h4=4500;
        break;
    case ORCH_CELESTA:
        if (inc < 0x40000000u) h2=14000;
        if (inc < 0x2aaaaaaau) h3=9000;
        if (inc < 0x20000000u) h4=6000;
        break;
    case ORCH_TIMPANI:
        if (inc < 0x40000000u) h2=12500;
        if (inc < 0x2aaaaaaau) h3=2500;
        break;
    default: break;
    }
    if (h2) s += (int32_t)(((int64_t)sine_interp(phase << 1) * h2) >> 15);
    if (h3) s += (int32_t)(((int64_t)sine_interp(phase * 3u) * h3) >> 15);
    if (h4) s += (int32_t)(((int64_t)sine_interp(phase << 2) * h4) >> 15);
    /* Slightly soften the lower string registers without adding per-voice filters. */
    return s;
}
static uint32_t instrument_attack(uint8_t instrument)
{
    uint32_t step;
    switch(instrument) {
    case ORCH_VIOLIN: case ORCH_VIOLA: case ORCH_CELLO: case ORCH_CONTRABASS: step=16u; break;
    case ORCH_PICCOLO: case ORCH_FLUTE: case ORCH_OBOE: case ORCH_CLARINET:
    case ORCH_BASS_CLARINET: case ORCH_BASSOON: case ORCH_CONTRABASSOON: step=22u; break;
    case ORCH_TRUMPET: case ORCH_FRENCH_HORN: case ORCH_TROMBONE:
    case ORCH_BASS_TROMBONE: case ORCH_EUPHONIUM: case ORCH_TUBA: step=20u; break;
    case ORCH_HARP: case ORCH_PIANO: case ORCH_CELESTA: step=160u; break;
    case ORCH_TIMPANI: step=96u; break;
    default: step=ATTACK_STEP; break;
    }
    return step;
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
        v->source_note=(uint8_t)e->note_id;
        v->note_id=e->note_id;
        v->source_event_id=e->source_event_id;
        v->velocity=e->velocity;
        v->part=e->part;
        v->instrument=part_instrument[v->part];
        v->source=e->source;
        v->attack_step=(uint16_t)instrument_attack(v->instrument);
        v->player=(e->player<PARTS)?e->player:(uint8_t)(best & 3u);
        v->section=e->section;
        v->articulation=e->articulation;
        v->env=0;
        v->active=1;
        v->releasing=0;
        v->age=++voice_clock;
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
        if(v->active && !v->releasing && v->note_id==e->note_id && v->part==e->part && v->age<oldest) {
            oldest=v->age; best=i;
        }
    }
    if(best<ORCH_MAX_VOICES) { voices[best].releasing=1; stats.note_offs++; }
}
static void apply_event(const orch_event_t *e)
{
    if(e->type==ORCH_EVENT_NOTE_ON) start_voice(e);
    else if(e->type==ORCH_EVENT_NOTE_OFF) release_voice(e);
    else if(e->type==ORCH_EVENT_ALL_OFF) {
        uint32_t i;
        for(i=0;i<ORCH_MAX_VOICES;i++)
            if(voices[i].active) voices[i].releasing=1;
    }
    /* CONTROL and ARTICULATION remain metadata until M3/M4 implement them. */
}
void orch_init(void)
{
    uint32_t i;
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env=0; }
    for(i=0;i<PARTS;i++) { player_expr[i]=32767u; part_instrument[i]=(uint8_t)(ORCH_VIOLIN+i); }
    orch_event_queue_init(&event_queue);
    orch_sequence_init();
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
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env=0; }
    orch_event_queue_init(&event_queue);
    orch_sequence_reset();
}
void orch_set_event_source(orch_source_t source) { event_source=(uint8_t)(source<=ORCH_SOURCE_SEQ?source:ORCH_SOURCE_MANUAL); }
void orch_set_player_expression(uint8_t player,uint16_t q15)
{
    if(player<PARTS) player_expr[player]=q15;
}
static uint8_t orch_instrument_family(orch_instrument_t instrument)
{
    if(instrument<=ORCH_CONTRABASS) return ORCH_ARP_FAMILY_STRINGS;
    if(instrument<=ORCH_CONTRABASSOON) return ORCH_ARP_FAMILY_WOODWIND;
    if(instrument<=ORCH_TUBA) return ORCH_ARP_FAMILY_BRASS;
    if(instrument<=ORCH_CELESTA) return ORCH_ARP_FAMILY_PLUCKED;
    return ORCH_ARP_FAMILY_PERCUSSION;
}
void orch_set_instrument(uint8_t part, orch_instrument_t instrument)
{
    if(part<PARTS && instrument<ORCH_INSTRUMENT_COUNT) {
        part_instrument[part]=(uint8_t)instrument;
        orch_sequence_set_part_family(part,orch_instrument_family(instrument));
    }
}
void orch_set_master_gain(uint16_t q15) { master_gain=q15; }
void orch_render_q15(int32_t *out,uint32_t frames)
{
    uint32_t n,i,active=0;
    for(n=0;n<frames;n++) {
        orch_event_t event;
        int32_t l=0,r=0;
        while(orch_event_queue_pop_due(&event_queue,render_frame,&event))
            apply_event(&event);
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
                uint32_t attack=v->attack_step;
                if(v->env<ORCH_ENV_MAX-attack) v->env=(uint16_t)(v->env+attack);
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
        render_frame++;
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
    stats.event_overflows=event_queue.overflow_count;
    *out=stats;
}
