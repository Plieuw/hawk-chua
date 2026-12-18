/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_ui.h"
#include "orch_string.h"

static int apply_part_preset(orch_ui_t *u,uint8_t part,uint8_t id)
{
    uint8_t lane;
    if(!orch_preset_apply(u->engine,part,(orch_preset_id_t)id)) return 0;
    if(!orch_performance_apply_preset(u->performance,part,(orch_preset_id_t)id)) return 0;
    for(lane=0u;lane<ORCH_TONNETZ_LANES;lane++) {
        if(u->tonnetz->lane_part[lane]==part) {
            if(!orch_preset_apply_tonnetz_range(u->tonnetz,lane,(orch_preset_id_t)id)) return 0;
            (void)orch_tonnetz_reset_lane_history(u->tonnetz_state,lane);
        }
    }
    u->preset[part]=id;
    return 1;
}
uint8_t orch_ui_service_pending_presets(orch_ui_t *u)
{
    uint8_t part,applied=0u;
    if(!u||!u->engine||!u->performance||!u->tonnetz||!u->tonnetz_state) return 0u;
    for(part=0u;part<ORCH_MAX_PARTS;part++) {
        uint8_t bit=(uint8_t)(1u<<part);
        if((u->pending_preset_mask&bit)!=0u && apply_part_preset(u,part,u->pending_preset[part])) {
            u->pending_preset_mask=(uint8_t)(u->pending_preset_mask&(uint8_t)~bit);
            applied=(uint8_t)(applied+1u);
        }
    }
    return applied;
}
static uint8_t ui_clamp7(int32_t v)
{
    if (v < 0) return 0u;
    if (v > 127) return 127u;
    return (uint8_t)v;
}
static uint8_t wrap(uint8_t v, uint8_t count, int16_t d)
{
    int16_t n=(int16_t)v+d;
    while(n<0) n=(int16_t)(n+count);
    while(n>=count) n=(int16_t)(n-count);
    return (uint8_t)n;
}
static uint8_t selected_section(const orch_ui_t *u)
{
    return u->performance->part_section[u->selected_part];
}
static uint8_t selected_lane(const orch_ui_t *u)
{
    return (uint8_t)(u->selected_lane % ORCH_TONNETZ_LANES);
}
void orch_ui_init(orch_ui_t *u, orch_engine_t *e, orch_performance_t *p,
                  orch_tonnetz_config_t *t, orch_tonnetz_state_t *ts, orch_arp_pattern_config_t *a,
                  orch_arp_config_t *o, orch_space_control_t *s,
                  uint8_t *seq, uint8_t *arp)
{
    uint8_t i;
    if(!u) return;
    memset(u,0,sizeof(*u));
    u->engine=e; u->performance=p; u->tonnetz=t; u->tonnetz_state=ts; u->arp_pattern=a;
    u->ornaments=o; u->space=s; u->sequence_running=seq; u->arp_running=arp;
    for(i=0u;i<ORCH_MAX_PARTS;i++) u->preset[i]=(uint8_t)ORCH_PRESET_VIOLIN;
    u->selected_lane=0u;
}
void orch_ui_bind_transport(orch_ui_t *u, orch_transport_t *t)
{
    if(!u) return;
    u->transport=t;
    if(!t) return;
    if(u->sequence_running)
        orch_transport_set_sequence_running(t,*u->sequence_running);
    if(u->arp_running)
        orch_transport_set_arp_running(t,*u->arp_running);
    u->sequence_running=&t->sequence_running;
    u->arp_running=&t->arp_running;
}
void orch_ui_bind_percussion(orch_ui_t *u, orch_percussion_config_t *config,
                              orch_percussion_state_t *state)
{
    if(!u) return;
    u->percussion=config; u->percussion_state=state;
    if(u->transport) orch_transport_bind_percussion(u->transport,config,state);
}
void orch_ui_set_sequence_running(orch_ui_t *u, uint8_t running)
{
    if(!u) return;
    if(u->transport) orch_transport_set_sequence_running(u->transport,running);
    else if(u->sequence_running) *u->sequence_running=(uint8_t)(running!=0u);
}
void orch_ui_set_arp_running(orch_ui_t *u, uint8_t running)
{
    if(!u) return;
    if(u->transport) orch_transport_set_arp_running(u->transport,running);
    else if(u->arp_running) *u->arp_running=(uint8_t)(running!=0u);
}
void orch_ui_toggle_sequence(orch_ui_t *u)
{
    if(u) orch_ui_set_sequence_running(u,(uint8_t)!(u->sequence_running?*u->sequence_running:0u));
}
void orch_ui_toggle_arp(orch_ui_t *u)
{
    if(u) orch_ui_set_arp_running(u,(uint8_t)!(u->arp_running?*u->arp_running:0u));
}
int orch_ui_set_page(orch_ui_t *u, orch_ui_page_t page)
{
    if(!u || (unsigned)page>=ORCH_UI_PAGE_COUNT) return 0;
    u->page=page; return 1;
}
void orch_ui_page_button(orch_ui_t *u, orch_ui_page_t page)
{
    (void)orch_ui_set_page(u,page);
}
void orch_ui_select_step(orch_ui_t *u,uint8_t step)
{
    if(!u || !u->tonnetz || !u->tonnetz->step_count) return;
    u->selected_step=(uint8_t)(step%u->tonnetz->step_count);
}

int orch_ui_toggle_step_lane(orch_ui_t *u)
{
    uint8_t step,lane,mask;
    if(!u||!u->tonnetz||!u->tonnetz->step_count||u->page!=ORCH_UI_SEQUENCE) return 0;
    step=(uint8_t)(u->selected_step%u->tonnetz->step_count);
    lane=selected_lane(u);
    mask=(uint8_t)(u->tonnetz->steps[step].lane_mask&0x0fu);
    mask^=(uint8_t)(1u<<lane);
    if(!mask) return 0; /* Keep at least one source lane active. */
    u->tonnetz->steps[step].lane_mask=mask;
    return 1;
}
void orch_ui_select_percussion_step(orch_ui_t *u,uint8_t step)
{
    if(u) u->selected_percussion_step=(uint8_t)(step%ORCH_PERCUSSION_STEPS);
}
int orch_ui_set_percussion_hit(orch_ui_t *u,uint8_t slot,uint8_t pitch,
                               uint8_t velocity,uint8_t offset)
{
    if(!u||!u->percussion) return 0;
    return orch_percussion_set_hit(u->percussion,u->selected_percussion_step,
                                   slot,pitch,velocity,offset);
}
void orch_ui_clear_percussion_hit(orch_ui_t *u,uint8_t slot)
{
    if(!u||!u->percussion) return;
    orch_percussion_clear_hit(u->percussion,u->selected_percussion_step,slot);
}
int orch_ui_toggle_percussion_hit(orch_ui_t *u,uint8_t slot)
{
    if(!u||!u->percussion) return 0;
    return orch_percussion_toggle_hit(u->percussion,u->selected_percussion_step,slot);
}
void orch_ui_toggle_space_focus(orch_ui_t *u)
{
    if(u && u->space) orch_space_control_toggle_focus(u->space);
}
int orch_ui_read(const orch_ui_t *u,orch_ui_snapshot_t *s)
{
    orch_reverb_config_t room;
    orch_adsr_t adsr;
    uint8_t part,step,lane;
    if(!u||!s||!u->engine||!u->performance||!u->tonnetz||
       !u->tonnetz_state||!u->arp_pattern||!u->ornaments||!u->space||!u->space->reverb||!u->tonnetz->step_count) return 0;
    memset(s,0,sizeof(*s));
    part=u->selected_part; lane=selected_lane(u);
    step=(uint8_t)(u->selected_step%u->tonnetz->step_count);
    s->page=u->page; s->selected_part=part; s->selected_lane=lane;
    s->preset_pending=(uint8_t)((u->pending_preset_mask&(uint8_t)(1u<<part))!=0u);
    s->pending_preset=s->preset_pending?u->pending_preset[part]:u->preset[part];
    s->selected_lane_part=u->tonnetz->lane_part[lane];
    memcpy(s->lane_part,u->tonnetz->lane_part,sizeof(s->lane_part));
    s->selected_step=step; s->preset=u->preset[part];
    memcpy(s->part_preset,u->preset,sizeof(s->part_preset));
    { uint8_t v; for(v=0u;v<ORCH_MAX_VOICES;v++)
        if(u->engine->voices[v].active && u->engine->voices[v].part<ORCH_MAX_PARTS &&
           s->part_voices[u->engine->voices[v].part]<255u)
            s->part_voices[u->engine->voices[v].part]++; }
    s->active_voices=orch_engine_active_voices(u->engine);
    s->voice_steals=(uint8_t)(orch_engine_get_voice_steals(u->engine)>255u?255u:orch_engine_get_voice_steals(u->engine));
    s->rejected_notes=(uint8_t)(orch_engine_get_rejected_notes(u->engine)>255u?255u:orch_engine_get_rejected_notes(u->engine));
    s->family=orch_engine_get_part_family(u->engine,part);
    s->pan=orch_engine_get_part_pan(u->engine,part);
    s->section=u->performance->part_section[part];
    s->expression=orch_engine_get_part_control(u->engine,part,11u);
    s->excitation=orch_engine_get_part_control(u->engine,part,2u);
    s->sequence_running=u->sequence_running?*u->sequence_running:0u;
    s->arp_running=u->arp_running?*u->arp_running:0u;
    s->root_pc=u->tonnetz_state->root_pc; s->minor=u->tonnetz_state->minor;
    s->step_count=u->tonnetz->step_count;
    s->step_transform=u->tonnetz->steps[step].transform;
    s->step_velocity=u->tonnetz->steps[step].velocity;
    s->step_gate=u->tonnetz->steps[step].gate;
    s->step_lane_mask=(uint8_t)(u->tonnetz->steps[step].lane_mask&0x0fu);
    s->step_lane_mask=(uint8_t)(u->tonnetz->steps[step].lane_mask&0x0fu);
    s->arp_mode=u->arp_pattern->mode; s->arp_gate=u->arp_pattern->gate;
    s->arp_octaves=u->arp_pattern->octave_span;
    s->arp_step_ticks=u->arp_pattern->step_ticks;
    if(u->percussion) {
        uint8_t slot;
        s->percussion_preset=u->percussion->preset;
        s->percussion_subdivisions=u->percussion->subdivisions;
        s->percussion_gate=u->percussion->gate;
        s->percussion_swing=u->percussion->swing;
        s->percussion_part=u->percussion->part;
        s->percussion_selected_step=u->selected_percussion_step;
        uint8_t step;
        for(step=0u;step<ORCH_PERCUSSION_STEPS;step++) {
            for(slot=0u;slot<ORCH_PERCUSSION_HITS_PER_STEP;slot++) {
                if(u->percussion->hits[step][slot].pitch) {
                    s->percussion_active_steps|=(uint16_t)(1u<<step);
                    if(step==u->selected_percussion_step)
                        ++s->percussion_step_hits;
                }
            }
        }
    }
    s->ornament_mask=u->ornaments->enabled_mask;
    s->ornament_probability=u->ornaments->probability;
    if(!orch_engine_get_part_adsr(u->engine,part,&adsr)) return 0;
    s->adsr=adsr;
    orch_reverb_get_config(u->space->reverb,&room);
    s->room=room.room; s->decay=room.decay; s->damping=room.damping; s->wet=room.wet;
    memcpy(s->room_send,room.send,sizeof(s->room_send));
    s->range_low=u->tonnetz->lane_low[lane]; s->range_high=u->tonnetz->lane_high[lane];
    s->phrase_depth=u->performance->conductor.phrase_depth;
    s->section_expression=u->performance->conductor.section_expression[selected_section(u)];
    s->conductor_beat_phase=u->performance->last_cue.beat_phase;
    s->conductor_phrase_phase=u->performance->last_cue.phrase_phase;
    s->conductor_dynamics=u->performance->last_cue.dynamics;
    s->conductor_timbre=u->performance->last_cue.timbre;
    s->conductor_downbeat=u->performance->last_cue.downbeat;
    s->conductor_beat_pulse=u->performance->last_cue.beat_pulse;
    s->base_dynamics=u->performance->conductor.base_dynamics;
    s->room_focus=(uint8_t)orch_space_control_get_focus(u->space);
    switch(u->page) {
    case ORCH_UI_HOME: s->available_encoders=0x0fu; break;
    case ORCH_UI_PART: s->available_encoders=0x0fu; break;
    case ORCH_UI_ENVELOPE: s->available_encoders=0x0fu; break;
    case ORCH_UI_PERFORMANCE: s->available_encoders=0x0fu; break;
    case ORCH_UI_SEQUENCE: s->available_encoders=0x0fu; break;
    case ORCH_UI_ARP: s->available_encoders=0x0fu; break;
    case ORCH_UI_SPACE: s->available_encoders=0x0fu; break;
    case ORCH_UI_PERCUSSION: s->available_encoders=0x0fu; break;
    default: return 0;
    }
    return 1;
}
static int adjust_adsr(orch_ui_t *u,uint8_t enc,int16_t d)
{
    orch_adsr_t a;
    if(!orch_engine_get_part_adsr(u->engine,u->selected_part,&a)) return 0;
    if(enc==0u) a.attack_ms=(uint16_t)((a.attack_ms+d<1)?1:(a.attack_ms+d>2000?2000:a.attack_ms+d));
    else if(enc==1u) a.decay_ms=(uint16_t)((a.decay_ms+d<1)?1:(a.decay_ms+d>4000?4000:a.decay_ms+d));
    else if(enc==2u) a.sustain=ui_clamp7((int32_t)a.sustain+d);
    else if(enc==3u) a.release_ms=(uint16_t)((a.release_ms+d<1)?1:(a.release_ms+d>5000?5000:a.release_ms+d));
    else return 0;
    return orch_engine_set_part_adsr(u->engine,u->selected_part,&a);
}
int orch_ui_adjust_encoder(orch_ui_t *u,uint8_t enc,int16_t d)
{
    uint8_t part,lane,section;
    int16_t v;
    if(!u||enc>=ORCH_UI_ENCODERS||!d||!u->engine||!u->performance||
       !u->tonnetz||!u->tonnetz_state||!u->arp_pattern||!u->ornaments||!u->space) return 0;
    part=u->selected_part; lane=selected_lane(u); section=selected_section(u);
    switch(u->page) {
    case ORCH_UI_HOME:
        if(enc==0u) { u->selected_part=wrap(part,ORCH_MAX_PARTS,d); return 1; }
        if(enc==1u) {
            uint8_t id=wrap(u->preset[part],ORCH_PRESET_COUNT,d);
            /* Defer a rejected live change; never claim it is active yet. */
            if(!apply_part_preset(u,part,id)) {
                u->pending_preset[part]=id;
                u->pending_preset_mask=(uint8_t)(u->pending_preset_mask|(uint8_t)(1u<<part));
                return 1;
            }
            u->pending_preset_mask=(uint8_t)(u->pending_preset_mask&(uint8_t)~(uint8_t)(1u<<part));
            return 1;
        }
        if(enc==2u) { orch_engine_set_part_pan(u->engine,part,ui_clamp7((int32_t)orch_engine_get_part_pan(u->engine,part)+d)); return 1; }
        if(enc==3u) {
            uint8_t next=wrap(section,ORCH_CONDUCTOR_SECTIONS,d);
            if(!orch_performance_set_part_section(u->performance,part,next)) return 0;
            return orch_engine_set_part_section(u->engine,part,next);
        }
        break;
    case ORCH_UI_PART:
        if(enc==0u) { u->selected_part=wrap(part,ORCH_MAX_PARTS,d); return 1; }
        if(enc==1u) {
            uint8_t next=wrap(section,ORCH_CONDUCTOR_SECTIONS,d);
            if(!orch_performance_set_part_section(u->performance,part,next)) return 0;
            return orch_engine_set_part_section(u->engine,part,next);
        }
        if(enc==2u||enc==3u) {
            uint8_t low=u->tonnetz->lane_low[lane],high=u->tonnetz->lane_high[lane];
            uint8_t center=u->tonnetz->lane_center[lane];
            v=(int16_t)(enc==2u?low:high)+d;
            if(v<0) v=0;
            if(v>127) v=127;
            if(enc==2u) { low=(uint8_t)v; if(low>high) high=low; }
            else { high=(uint8_t)v; if(high<low) low=high; }
            if(center<low) center=low;
            if(center>high) center=high;
            return orch_tonnetz_set_lane_range(u->tonnetz,lane,low,high,center);
        }
        break;
    case ORCH_UI_ENVELOPE: return adjust_adsr(u,enc,d);
    case ORCH_UI_PERFORMANCE:
        /* CC11 is the conductor's section output. Edit its target here;
         * direct part writes are overwritten by the next conductor update. */
        if(enc==0u) {
            uint8_t current=u->performance->conductor.section_expression[section];
            u->performance->conductor.section_expression[section]=
                ui_clamp7((int32_t)current+d);
            u->performance->expression_initialized=0u;
            return 1;
        }
        if(enc==1u) { orch_engine_control_change(u->engine,part,2u,ui_clamp7((int32_t)orch_engine_get_part_control(u->engine,part,2u)+d)); return 1; }
        if(enc==2u) { u->performance->conductor.phrase_depth=ui_clamp7((int32_t)u->performance->conductor.phrase_depth+d); return 1; }
        if(enc==3u) { u->performance->conductor.base_dynamics=ui_clamp7((int32_t)u->performance->conductor.base_dynamics+d); return 1; }
        break;
    case ORCH_UI_SEQUENCE:
        if(enc==0u) { uint8_t root=wrap(u->tonnetz_state->root_pc,12u,d); u->tonnetz_state->root_pc=root; u->tonnetz->root_pc=root; return 1; }
        if(enc==1u) { u->tonnetz->steps[u->selected_step%u->tonnetz->step_count].transform=wrap(u->tonnetz->steps[u->selected_step%u->tonnetz->step_count].transform,4u,d); return 1; }
        if(enc==2u) { orch_tonnetz_step_t *st=&u->tonnetz->steps[u->selected_step%u->tonnetz->step_count]; st->velocity=ui_clamp7((int32_t)st->velocity+d); return 1; }
        if(enc==3u) { orch_tonnetz_step_t *st=&u->tonnetz->steps[u->selected_step%u->tonnetz->step_count]; v=(int16_t)st->gate+d; if(v<0)v=0;if(v>100)v=100;st->gate=(uint8_t)v;return 1; }
        break;
    case ORCH_UI_ARP:
        if(enc==0u) { u->arp_pattern->mode=wrap(u->arp_pattern->mode,8u,d); return 1; }
        if(enc==1u) {
            static const uint16_t ticks[5]={6u,12u,24u,48u,96u};
            static const uint16_t frames[5]={2756u,5512u,11025u,22050u,44100u};
            uint8_t i=0u; while(i<4u&&u->arp_pattern->step_ticks!=ticks[i]) ++i;
            i=wrap(i,5u,d); u->arp_pattern->step_ticks=ticks[i]; u->arp_pattern->step_frames=frames[i]; return 1;
        }
        if(enc==2u) { u->arp_pattern->octave_span=wrap(u->arp_pattern->octave_span,4u,d); return 1; }
        if(enc==3u) { v=(int16_t)u->arp_pattern->gate+d;if(v<0)v=0;if(v>100)v=100;u->arp_pattern->gate=(uint8_t)v;return 1; }
        break;
    case ORCH_UI_SPACE:
        orch_space_control_turn(u->space,enc,d); return 1;
    case ORCH_UI_PERCUSSION:
        if(!u->percussion) return 0;
        if(enc==0u) {
            uint8_t next=wrap(u->percussion->preset,ORCH_PERCUSSION_PRESET_COUNT,d);
            uint8_t part=u->percussion->part;
            orch_percussion_config_init(u->percussion,(orch_percussion_preset_t)next,part);
            return 1;
        }
        if(enc==1u) {
            static const uint8_t divs[3]={1u,2u,4u};
            uint8_t i=0u;
            while(i<2u&&u->percussion->subdivisions!=divs[i]) ++i;
            i=wrap(i,3u,d); u->percussion->subdivisions=divs[i]; return 1;
        }
        if(enc==2u) {
            v=(int16_t)u->percussion->gate+d;
            if(v<1) v=1;
            if(v>100) v=100;
            u->percussion->gate=(uint8_t)v; return 1;
        }
        if(enc==3u) {
            v=(int16_t)u->percussion->swing+d;
            if(v<0) v=0;
            if(v>50) v=50;
            u->percussion->swing=(uint8_t)v; return 1;
        }
        break;
    default: break;
    }
    return 0;
}

#define UI_BG 0x0841u
#define UI_PANEL 0x10A3u
#define UI_GOLD 0xD5A5u
#define UI_IVORY 0xEF5Du
#define UI_DIM 0x9C93u
#define UI_RED 0xA8A4u
#define UI_TEAL 0x66D9u
#define UI_AMBER 0xFD20u

static void ui_fill(const orch_ui_display_t *d,uint16_t x,uint16_t y,
                    uint16_t w,uint16_t h,uint16_t color)
{
    if(d->fill_rect && x<240u && y<124u && w && h)
        d->fill_rect(d->context,x,y,(uint16_t)((x+w>240u)?240u-x:w),
                     (uint16_t)((y+h>124u)?124u-y:h),color);
}
static void ui_line(const orch_ui_display_t *d,uint16_t x1,uint16_t y1,
                    uint16_t x2,uint16_t y2,uint16_t color)
{
    if(d->line && x1<240u && x2<240u && y1<124u && y2<124u)
        d->line(d->context,x1,y1,x2,y2,color);
}
static void ui_text(const orch_ui_display_t *d,uint16_t x,uint16_t y,
                    const char *s,uint16_t color)
{
    if(d->text && x<240u && y<124u && s) d->text(d->context,x,y,s,color);
}
static void ui_number(const orch_ui_display_t *d,uint16_t x,uint16_t y,
                      uint16_t value,uint16_t color)
{
    char b[6]; uint8_t n=0u,i;
    do { b[n++]=(char)('0'+(value%10u)); value=(uint16_t)(value/10u); } while(value && n<5u);
    for(i=0u;i<n/2u;i++) { char t=b[i]; b[i]=b[n-1u-i]; b[n-1u-i]=t; }
    b[n]='\0'; ui_text(d,x,y,b,color);
}
static void ui_header(const orch_ui_snapshot_t *s,const orch_ui_display_t *d,
                      const char *title,const char *page)
{
    ui_fill(d,0u,0u,240u,124u,UI_BG);
    ui_fill(d,0u,0u,240u,15u,UI_PANEL);
    ui_text(d,5u,3u,"ORCH",UI_GOLD);
    ui_text(d,61u,3u,title,UI_IVORY);
    ui_text(d,207u,3u,page,UI_GOLD);
    ui_line(d,4u,16u,235u,16u,UI_GOLD);
    (void)s;
}
static void ui_bar(const orch_ui_display_t *d,uint16_t x,uint16_t y,
                   uint16_t w,uint8_t value,uint16_t color)
{
    ui_fill(d,x,y,w,5u,UI_PANEL);
    ui_fill(d,x,y,(uint16_t)(((uint32_t)w*value)/127u),5u,color);
}
static const char *ui_family(uint8_t f)
{
    static const char *names[4]={"STRINGS","WINDS","BRASS","PERC"};
    return f<4u?names[f]:"—";
}
static const char *ui_arp_mode(uint8_t mode)
{
    static const char *names[8]={"AS PLAYED","UP","DOWN","UP/DOWN","ROTATE",
                                 "STRINGS","WINDS","BRASS"};
    return mode<8u?names[mode]:"?";
}
static const char *ui_transform(uint8_t t)
{
    static const char *names[4]={"HOLD","P","L","R"};
    return t<4u?names[t]:"?";
}
void orch_ui_render(const orch_ui_snapshot_t *s,const orch_ui_display_t *d)
{
    uint8_t i;
    if(!s||!d||!d->fill_rect||!d->line||!d->text) return;
    switch(s->page) {
    case ORCH_UI_HOME:
        ui_header(s,d,"THE ORCHESTRA","01");
        ui_text(d,8u,23u,"CONDUCTOR",UI_GOLD);
        ui_text(d,157u,23u,"VOICES",UI_DIM);
        ui_number(d,207u,23u,s->active_voices,UI_IVORY);
        for(i=0u;i<ORCH_MAX_PARTS;i++) {
            uint16_t x=(uint16_t)((i<4u)?8u:126u);
            uint16_t y=(uint16_t)(39u+(i%4u)*16u);
            uint16_t col=(i%4u)==0u?UI_RED:((i%4u)==1u?UI_AMBER:((i%4u)==2u?UI_TEAL:UI_GOLD));
            uint8_t sel=(uint8_t)(i==s->selected_part);
            if(sel) ui_fill(d,(uint16_t)(x-2u),(uint16_t)(y-2u),108u,13u,UI_PANEL);
            ui_fill(d,x,y,3u,10u,col);
            ui_number(d,(uint16_t)(x+7u),y,(uint16_t)(i+1u),sel?UI_GOLD:UI_DIM);
            ui_text(d,(uint16_t)(x+20u),y,orch_preset_short_name((orch_preset_id_t)s->part_preset[i]),
                    sel?UI_GOLD:UI_IVORY);
            if(s->part_voices[i]) ui_fill(d,(uint16_t)(x+98u),(uint16_t)(y+9u-(s->part_voices[i]>8u?8u:s->part_voices[i])),
                                         4u,(uint16_t)(s->part_voices[i]>8u?8u:s->part_voices[i]),col);
        }
        ui_text(d,8u,106u,s->sequence_running?"SEQ":"seq",s->sequence_running?UI_TEAL:UI_DIM);
        ui_text(d,34u,106u,s->arp_running?"ARP":"arp",s->arp_running?UI_TEAL:UI_DIM);
        if(s->preset_pending) { ui_text(d,66u,106u,"NEXT",UI_AMBER);
            ui_text(d,96u,106u,orch_preset_short_name((orch_preset_id_t)s->pending_preset),UI_AMBER); }
        ui_text(d,158u,106u,"STEALS",UI_DIM); ui_number(d,205u,106u,s->voice_steals,UI_IVORY);
        break;
    case ORCH_UI_PART:
        ui_header(s,d,"PART / SEATING","02");
        ui_text(d,8u,24u,"PART",UI_DIM); ui_number(d,40u,24u,(uint16_t)(s->selected_part+1u),UI_GOLD);
        ui_text(d,60u,24u,orch_preset_get((orch_preset_id_t)s->preset)?orch_preset_get((orch_preset_id_t)s->preset)->name:"?",UI_IVORY);
        ui_text(d,8u,38u,ui_family(s->family),UI_GOLD);
        ui_text(d,145u,38u,"PAN",UI_DIM); ui_number(d,184u,38u,s->pan,UI_IVORY);
        ui_text(d,8u,57u,"PLAYABLE REGISTER",UI_GOLD);
        ui_line(d,10u,78u,229u,78u,UI_DIM);
        ui_fill(d,(uint16_t)(10u+(uint32_t)s->range_low*219u/127u),72u,
                (uint16_t)(((uint32_t)(s->range_high-s->range_low)*219u)/127u+1u),12u,UI_TEAL);
        ui_text(d,8u,91u,"LOW",UI_DIM); ui_number(d,44u,91u,s->range_low,UI_IVORY);
        ui_text(d,144u,91u,"HIGH",UI_DIM); ui_number(d,178u,91u,s->range_high,UI_IVORY);
        break;
    case ORCH_UI_ENVELOPE: {
        uint16_t x0=12u,y0=91u,x1=42u,x2=104u,x3=176u,x4=224u;
        uint16_t ya=(uint16_t)(91u-(s->adsr.attack_ms>800u?48u:(s->adsr.attack_ms*48u/800u)));
        uint16_t yd=(uint16_t)(91u-(s->adsr.sustain*48u/127u));
        ui_header(s,d,"PLAYER ENVELOPE","03");
        for(i=0u;i<4u;i++) ui_line(d,10u,(uint16_t)(32u+i*18u),230u,(uint16_t)(32u+i*18u),UI_PANEL);
        ui_line(d,x0,y0,x1,40u,UI_GOLD); ui_line(d,x1,40u,x2,yd,UI_GOLD);
        ui_line(d,x2,yd,x3,yd,UI_GOLD); ui_line(d,x3,yd,x4,91u,UI_GOLD);
        ui_text(d,8u,99u,"A",UI_DIM); ui_number(d,20u,99u,s->adsr.attack_ms,UI_IVORY);
        ui_text(d,66u,99u,"D",UI_DIM); ui_number(d,78u,99u,s->adsr.decay_ms,UI_IVORY);
        ui_text(d,130u,99u,"S",UI_DIM); ui_number(d,142u,99u,s->adsr.sustain,UI_IVORY);
        ui_text(d,185u,99u,"R",UI_DIM); ui_number(d,197u,99u,s->adsr.release_ms,UI_IVORY);
        (void)ya; (void)yd;
        break;
    }
    case ORCH_UI_PERFORMANCE:
        ui_header(s,d,"PERFORMANCE","04");
        ui_text(d,9u,26u,"SECTION EXPRESSION / CC11",UI_IVORY);
        ui_number(d,204u,26u,s->section_expression,UI_GOLD);
        ui_bar(d,9u,40u,220u,s->section_expression,UI_GOLD);
        ui_text(d,9u,55u,"EXCITATION / CC2",UI_IVORY);
        ui_number(d,204u,55u,s->excitation,UI_GOLD);
        ui_bar(d,9u,69u,220u,s->excitation,UI_TEAL);
        ui_text(d,9u,87u,"PHRASE DEPTH",UI_DIM); ui_number(d,104u,87u,s->phrase_depth,UI_IVORY);
        ui_text(d,130u,87u,"DYNAMICS",UI_DIM); ui_number(d,198u,87u,s->base_dynamics,UI_IVORY);
        ui_text(d,9u,103u,"PHRASE ARC",UI_DIM);
        ui_text(d,130u,103u,"CC74",UI_DIM);
        ui_number(d,164u,103u,s->conductor_timbre,UI_GOLD);
        ui_text(d,194u,103u,s->conductor_downbeat?"DOWN":"",UI_GOLD);
        ui_bar(d,9u,116u,220u,s->conductor_phrase_phase,UI_TEAL);
        break;
    case ORCH_UI_SEQUENCE:
        ui_header(s,d,"TONNETZ / SEQ","05");
        ui_text(d,8u,23u,"HARMONIC PATH",UI_GOLD);
        ui_text(d,167u,23u,s->minor?"MINOR":"MAJOR",UI_IVORY);
        for(i=0u;i<4u;i++) {
            uint16_t y=(uint16_t)(40u+i*14u);
            ui_text(d,8u,y,(const char *[]){"BASS","TENOR","ALTO","SOPR"}[i],UI_DIM);
            ui_text(d,52u,y,(s->step_lane_mask&(uint8_t)(1u<<i))?"ON":"--",
                    (s->step_lane_mask&(uint8_t)(1u<<i))?UI_TEAL:UI_DIM);
            ui_text(d,76u,y,"P",UI_DIM);
            ui_number(d,85u,y,(uint16_t)(s->lane_part[i]+1u),i==s->selected_lane?UI_GOLD:UI_IVORY);
            ui_line(d,100u,(uint16_t)(y+4u),218u,(uint16_t)(y+4u),UI_PANEL);
            ui_fill(d,(uint16_t)(100u+((s->selected_step%8u)*15u)),(uint16_t)(y+1u),7u,7u,
                    i==0u?UI_RED:(i==1u?UI_AMBER:(i==2u?UI_TEAL:UI_GOLD)));
            if(i==s->selected_lane) ui_fill(d,222u,(uint16_t)(y-1u),5u,10u,UI_GOLD);
        }
        { static const char *pc[12]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
          ui_text(d,8u,101u,"ROOT",UI_DIM); ui_text(d,43u,101u,pc[s->root_pc%12u],UI_IVORY); }
        ui_text(d,83u,101u,"STEP",UI_DIM); ui_number(d,119u,101u,s->selected_step+1u,UI_IVORY);
        ui_text(d,154u,101u,ui_transform(s->step_transform),UI_GOLD);
        ui_text(d,8u,114u,"LANE -> PART",UI_DIM);
        ui_text(d,150u,114u,"MASK",UI_DIM); ui_number(d,190u,114u,s->step_lane_mask,UI_GOLD);
        ui_number(d,82u,114u,(uint16_t)(s->selected_lane_part+1u),UI_GOLD);
        break;
    case ORCH_UI_ARP:
        ui_header(s,d,"ARP / TRAVERSAL","06");
        ui_text(d,8u,24u,s->arp_running?"ARP RUNNING":"ARP STOPPED",s->arp_running?UI_TEAL:UI_DIM);
        ui_text(d,137u,24u,s->sequence_running?"SEQ LINKED":"SEQ IDLE",s->sequence_running?UI_GOLD:UI_DIM);
        for(i=0u;i<8u;i++) {
            uint16_t x=(uint16_t)(10u+i*28u);
            ui_fill(d,x,(uint16_t)(76u-(i%4u)*10u),18u,(uint16_t)(10u+(i%4u)*10u),
                    (i==0u)?UI_GOLD:UI_PANEL);
        }
        ui_text(d,8u,89u,"TABLE",UI_DIM); ui_text(d,50u,89u,ui_arp_mode(s->arp_mode),UI_IVORY);
        ui_text(d,118u,89u,"RATE",UI_DIM); ui_number(d,152u,89u,s->arp_step_ticks,UI_IVORY);
        ui_text(d,181u,89u,"OCT",UI_DIM); ui_number(d,210u,89u,s->arp_octaves,UI_IVORY);
        ui_text(d,8u,104u,"GATE",UI_DIM); ui_number(d,44u,104u,s->arp_gate,UI_IVORY);
        ui_text(d,82u,104u,"ORN",UI_DIM); ui_number(d,118u,104u,s->ornament_mask,UI_IVORY);
        break;
    case ORCH_UI_SPACE:
        ui_header(s,d,"THE CONCERT HALL","07");
        ui_text(d,8u,25u,s->room_focus?"SECTION SENDS":"SHARED ROOM",UI_GOLD);
        if(!s->room_focus) {
            ui_text(d,8u,43u,"ROOM",UI_DIM); ui_bar(d,60u,43u,160u,s->room,UI_GOLD);
            ui_text(d,8u,60u,"DECAY",UI_DIM); ui_bar(d,60u,60u,160u,s->decay,UI_TEAL);
            ui_text(d,8u,77u,"DAMP",UI_DIM); ui_bar(d,60u,77u,160u,s->damping,UI_AMBER);
            ui_text(d,8u,94u,"WET",UI_DIM); ui_bar(d,60u,94u,160u,s->wet,UI_GOLD);
        } else {
            static const char *names[4]={"BASS","CELLO","VIOLA","VIOLIN"};
            for(i=0u;i<4u;i++) {
                uint16_t y=(uint16_t)(43u+i*16u);
                ui_text(d,8u,y,names[i],UI_IVORY);
                ui_bar(d,75u,y,145u,s->room_send[i],i==0u?UI_RED:(i==1u?UI_AMBER:(i==2u?UI_TEAL:UI_GOLD)));
            }
        }
        break;
    case ORCH_UI_PERCUSSION: {
        static const char *names[ORCH_PERCUSSION_PRESET_COUNT]={"ORCHESTRAL","MARCH","TIMPANI","TEXTURE","ROLL"};
        ui_header(s,d,"PERCUSSION / DRUM-ARP","08");
        ui_text(d,8u,24u,"PATTERN",UI_DIM);
        ui_text(d,66u,24u,names[s->percussion_preset<ORCH_PERCUSSION_PRESET_COUNT?s->percussion_preset:0u],UI_GOLD);
        ui_text(d,165u,24u,"CH 10",UI_IVORY);
        for(i=0u;i<16u;i++) {
            uint16_t x=(uint16_t)(9u+(i%8u)*29u);
            uint16_t y=(uint16_t)(42u+(i/8u)*24u);
            uint16_t col=(i==s->percussion_selected_step)?UI_GOLD:((s->percussion_active_steps&(uint16_t)(1u<<i))?UI_TEAL:UI_PANEL);
            ui_fill(d,x,y,23u,17u,col);
            ui_number(d,(uint16_t)(x+8u),(uint16_t)(y+4u),(uint16_t)(i+1u),i==s->percussion_selected_step?UI_BG:UI_DIM);
        }
        ui_text(d,8u,93u,"HITS",UI_DIM); ui_number(d,44u,93u,s->percussion_step_hits,UI_IVORY);
        ui_text(d,75u,93u,"DIV",UI_DIM); ui_number(d,104u,93u,s->percussion_subdivisions,UI_IVORY);
        ui_text(d,132u,93u,"GATE",UI_DIM); ui_number(d,170u,93u,s->percussion_gate,UI_IVORY);
        ui_text(d,8u,107u,"SWING",UI_DIM); ui_number(d,52u,107u,s->percussion_swing,UI_IVORY);
        ui_text(d,106u,107u,"PART",UI_DIM); ui_number(d,145u,107u,(uint16_t)(s->percussion_part+1u),UI_IVORY);
        break;
    }
    default: ui_header(s,d,"ORCHESTRA","--"); ui_text(d,8u,48u,"PAGE UNAVAILABLE",UI_DIM); break;
    }
}
