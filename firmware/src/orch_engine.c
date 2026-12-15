/* SPDX-License-Identifier: GPL-3.0-only */
/* Compact first ORCH string-section engine.
 * Fixed storage, bounded event queue, no allocation and no floating point in render.
 * The conductor currently supplies shared expression only; it never edits note events. */
#include "orch_engine.h"
#include "orch_event.h"
#include "orch_sequence.h"
#include <stddef.h>

#define ORCH_ENV_MAX 32767u
#define ATTACK_STEP 18u
#define BASE_GAIN 2300
#define PARTS 4u

typedef struct {
    uint32_t phase, increment, age, source_event_id, noise_state;
    uint16_t env, velocity, attack_step, note_id, transient_env;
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
static uint16_t player_breath[PARTS];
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
typedef struct {
    uint16_t h2,h3,h4;
    uint16_t attack,decay,sustain,noise;
    uint8_t noise_decay_shift,release_shift,low_note,high_note;
} orch_instrument_profile_t;
#define PROF(h2,h3,h4,a,d,s,n,nds,rs,lo,hi) {h2,h3,h4,a,d,s,n,nds,rs,lo,hi}
/* Lightweight additive/one-shot profiles. Ranges are practical orchestral approximations;
   these are playable timbral sketches, not sampled or physically complete instruments. */
static const orch_instrument_profile_t instrument_profile[ORCH_INSTRUMENT_COUNT] = {
    PROF(7000,3600,1300,16,2,24500,450,14,10,55,103), /* violin */
    PROF(6200,3000,900,16,2,24500,400,14,10,48,96), /* viola */
    PROF(5600,2400,700,14,2,24500,350,14,10,36,84), /* cello */
    PROF(4700,1700,400,12,2,24500,300,14,10,28,67), /* contrabass */
    PROF(300,4200,1600,24,2,22500,700,14,10,74,108), /* piccolo */
    PROF(900,650,180,22,2,22500,650,14,10,60,96), /* flute */
    PROF(1200,900,250,20,2,22500,750,14,10,53,89), /* alto flute */
    PROF(7200,4200,1600,22,2,23000,650,14,10,58,91), /* oboe */
    PROF(6000,3600,1300,20,2,23000,700,14,10,48,84), /* English horn */
    PROF(900,5000,1700,22,2,22500,550,14,10,65,100), /* E-flat clarinet */
    PROF(1800,900,350,20,2,22500,500,14,10,50,94), /* clarinet */
    PROF(3900,2300,900,18,2,22500,600,14,10,34,82), /* bass clarinet */
    PROF(6100,2700,900,20,2,23000,750,14,10,34,78), /* bassoon */
    PROF(5000,1900,500,16,2,23000,700,14,10,22,64), /* contrabassoon */
    PROF(9000,6000,3600,26,3,24500,400,14,10,54,94), /* trumpet */
    PROF(7500,4800,2500,24,3,24500,350,14,10,55,94), /* cornet */
    PROF(6200,3400,1400,22,3,24500,450,14,10,48,86), /* flugelhorn */
    PROF(5200,2300,1000,20,3,24500,300,14,10,41,82), /* French horn */
    PROF(8000,5000,2500,22,3,24500,350,14,10,40,77), /* trombone */
    PROF(6200,3400,1400,20,3,24500,400,14,10,34,72), /* bass trombone */
    PROF(6600,3900,1600,22,3,24500,350,14,10,34,76), /* euphonium */
    PROF(5000,2700,1000,18,3,24500,300,14,10,28,67), /* tuba */
    PROF(10000,6500,3000,150,4,11000,1300,12,10,24,103), /* harp */
    PROF(12000,7500,4500,180,5,9500,1800,12,10,21,108), /* piano */
    PROF(14000,9000,6000,190,5,8500,1200,12,10,60,108), /* celesta */
    PROF(4000,1200,300,64,1,30000,250,14,10,36,96), /* organ */
    PROF(12500,2500,1000,100,5,7000,1800,12,10,36,84), /* timpani */
    PROF(15000,10000,7000,200,5,6500,700,12,10,79,108), /* glockenspiel */
    PROF(14000,8500,5000,190,5,7000,1000,12,10,65,96), /* xylophone */
    PROF(11000,5000,2200,170,5,8500,900,12,10,45,88), /* marimba */
    PROF(9000,5000,2000,150,4,10000,800,13,10,53,89), /* vibraphone */
    PROF(13000,8000,6000,170,4,6500,1600,13,10,48,84), /* tubular bells */
    PROF(4000,10000,7000,180,4,4500,10500,14,11,72,108), /* triangle */
    PROF(2500,4000,5000,100,3,3000,14000,15,11,45,96), /* cymbals */
    PROF(6000,2500,1000,100,5,4500,12500,13,10,38,76), /* snare drum */
    PROF(12000,2000,500,120,5,3500,6500,13,10,28,60), /* bass drum */
    PROF(3500,4000,3000,90,3,4000,14500,15,11,36,84), /* tam-tam */
    PROF(10000,3000,500,180,6,3000,4500,12,10,60,96) /* woodblock */
};
#undef PROF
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
        v->attack_step=instrument_profile[v->instrument].attack;
        v->noise_state=0x9E3779B9u^e->source_event_id^((uint32_t)e->pitch<<16)^e->note_id;
        if(!v->noise_state) v->noise_state=1u;
        v->transient_env=32767u;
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
    for(i=0;i<PARTS;i++) { player_expr[i]=32767u; player_breath[i]=32767u; part_instrument[i]=0u; }
    orch_event_queue_init(&event_queue);
    orch_sequence_init();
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
    for(i=0;i<ORCH_MAX_VOICES;i++) { voices[i].active=0; voices[i].env=0; }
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
        orch_sequence_set_part_family(part,orch_instrument_family(instrument));
        orch_sequence_set_part_range(part,instrument_profile[instrument].low_note,
                                     instrument_profile[instrument].high_note);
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
                uint32_t drop=(v->env>>instrument_profile[v->instrument].release_shift)+1u;
                v->env=(uint16_t)(v->env>drop?v->env-drop:0u);
                if(!v->env) { v->active=0; continue; }
            } else if(v->env<ORCH_ENV_MAX) {
                uint32_t attack=v->attack_step;
                if(v->env<ORCH_ENV_MAX-attack) v->env=(uint16_t)(v->env+attack);
                else v->env=ORCH_ENV_MAX;
            } else if(v->env>instrument_profile[v->instrument].sustain) {
                uint16_t sustain=instrument_profile[v->instrument].sustain;
                uint16_t decay=instrument_profile[v->instrument].decay;
                v->env=(uint16_t)(v->env>sustain+decay?v->env-decay:sustain);
            }
            sample=voice_wave(v);
            v->phase+=v->increment;
            gain=((uint32_t)BASE_GAIN*v->velocity*258u)>>15;
            gain=(gain*v->env)>>15;
            /* CC2 is the player's excitation pressure (bow/breath/strike); CC11 is
             * the independent musical expression layer applied after it. */
            gain=(gain*player_breath[v->part])>>15;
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
