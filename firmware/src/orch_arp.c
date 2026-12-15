/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_arp.h"
#include <stddef.h>
#include <string.h>
static uint8_t sub_pitch(uint8_t pitch,uint8_t interval)
{
    return pitch>interval?(uint8_t)(pitch-interval):0u;
}
static uint32_t mix32(uint32_t x)
{
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
    return x;
}
void orch_arp_config_init(orch_arp_config_t *c)
{
    if(!c) return;
    memset(c,0,sizeof(*c));
    c->enabled_mask=ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|
                    ORCH_ARP_MASK(ORCH_ARP_ARTIC_DETACHE);
    c->probability=0u; c->ornament_density=0u;
    c->neighbor_interval=2u; c->segments=4u;
    c->staccato_gate=45u; c->spiccato_gate=28u;
    c->grace_direction=0u;
}
void orch_arp_init(orch_arp_state_t *s)
{
    if(!s) return;
    memset(s,0,sizeof(*s));
    s->next_note_id=0x8000u;
    s->next_source_event_id=0x20000000u;
}
uint16_t orch_arp_family_capabilities(uint8_t family)
{
    uint16_t common=ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|
                    ORCH_ARP_MASK(ORCH_ARP_ARTIC_STACCATO)|
                    ORCH_ARP_MASK(ORCH_ARP_ARTIC_GRACE);
    switch(family) {
    case ORCH_ARP_FAMILY_STRINGS:
        return common|ORCH_ARP_MASK(ORCH_ARP_ARTIC_DETACHE)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_SPICCATO)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TURN)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO);
    case ORCH_ARP_FAMILY_WOODWIND:
        return common|ORCH_ARP_MASK(ORCH_ARP_ARTIC_DETACHE)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TURN);
    case ORCH_ARP_FAMILY_BRASS:
        return common|ORCH_ARP_MASK(ORCH_ARP_ARTIC_DETACHE)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL);
    case ORCH_ARP_FAMILY_PLUCKED:
        return ORCH_ARP_MASK(ORCH_ARP_ARTIC_STACCATO)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_GRACE)|
               ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO);
    case ORCH_ARP_FAMILY_PERCUSSION:
        return ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO);
    default: return 0u;
    }
}
static uint8_t choose_articulation(orch_arp_state_t *s,const orch_arp_config_t *c,
                                   const orch_arp_context_t *x,uint32_t id)
{
    uint16_t mask=(uint16_t)(c->enabled_mask&orch_arp_family_capabilities(x->family));
    uint32_t seed=mix32(id^((uint32_t)x->tonnetz_distance<<24)^
                        ((uint32_t)x->harmonic_tension<<16)^
                        ((uint32_t)x->voice_movement<<8)^s->decisions++);
    uint32_t density=c->ornament_density;
    uint32_t chance;
    if(density && x->tonnetz_distance)
        density=density+(uint32_t)x->tonnetz_distance*8u>127u?127u:density+(uint32_t)x->tonnetz_distance*8u;
    chance=(uint32_t)c->probability*density/127u;
    uint8_t list[8],n=0u,i,selected;
    if(!mask||!chance||(seed&127u)>=chance+1u) return ORCH_ARP_ARTIC_NONE;
    for(i=1u;i<=ORCH_ARP_ARTIC_TREMOLO;i++)
        if(mask&ORCH_ARP_MASK(i)) list[n++]=i;
    if(!n) return ORCH_ARP_ARTIC_NONE;
    /* Tension favors trill/turn; movement favors grace; otherwise deterministic rotation. */
    selected=(uint8_t)((seed>>8)%n);
    if(x->harmonic_tension>80u) {
        for(i=0u;i<n;i++) if(list[i]==ORCH_ARP_ARTIC_TRILL||list[i]==ORCH_ARP_ARTIC_TURN) {selected=i;break;}
    } else if(x->voice_movement>8u) {
        for(i=0u;i<n;i++) if(list[i]==ORCH_ARP_ARTIC_GRACE) {selected=i;break;}
    }
    s->ornaments++;
    return list[selected];
}
static void fill_event(orch_event_t *e,const orch_event_t *in,uint8_t type,
                       uint32_t frame,uint32_t tick,uint8_t pitch,uint16_t note_id,
                       uint32_t event_id,uint8_t source,uint8_t articulation,
                       uint32_t parent,uint32_t duration_frames,uint32_t duration_ticks)
{
    *e=*in;
    e->type=type; e->target_frame=frame; e->musical_tick=tick;
    e->pitch=pitch; e->note_id=note_id; e->source_event_id=event_id;
    e->source=source; e->articulation=articulation; e->parent_event_id=parent;
    e->duration_frames=duration_frames; e->duration_ticks=duration_ticks;
    if(type==ORCH_EVENT_NOTE_OFF) e->velocity=0u;
}
static uint16_t alloc_note_id(orch_arp_state_t *s)
{
    uint16_t id=s->next_note_id++;
    if(s->next_note_id<0x8000u) s->next_note_id=0x8000u;
    return id;
}
static uint32_t alloc_event_id(orch_arp_state_t *s)
{
    uint32_t id=s->next_source_event_id++;
    if(s->next_source_event_id<0x20000000u) s->next_source_event_id=0x20000000u;
    return id;
}
uint8_t orch_arp_articulate(orch_arp_state_t *s,const orch_arp_config_t *c,
                            const orch_arp_context_t *x,const orch_event_t *in,
                            orch_event_t *out,uint8_t capacity)
{
    uint8_t mode,segments=1u,i,n=0u,interval,principal;
    uint32_t duration;
    uint32_t frame,tick;
    if(!s||!c||!x||!in||!out||in->type!=ORCH_EVENT_NOTE_ON||
       !in->duration_frames||!capacity) return 0u;
    mode=choose_articulation(s,c,x,in->source_event_id);
    interval=c->neighbor_interval?c->neighbor_interval:2u;
    duration=in->duration_frames;
    frame=in->target_frame; tick=in->musical_tick;
    if(mode==ORCH_ARP_ARTIC_TRILL||mode==ORCH_ARP_ARTIC_TREMOLO) {
        segments=c->segments<2u?2u:c->segments>8u?8u:c->segments;
    } else if(mode==ORCH_ARP_ARTIC_TURN) segments=4u;
    else if(mode==ORCH_ARP_ARTIC_GRACE) segments=2u;
    if((uint16_t)segments*2u>capacity) return 0u;
    if(mode==ORCH_ARP_ARTIC_NONE||mode==ORCH_ARP_ARTIC_LEGATO||
       mode==ORCH_ARP_ARTIC_DETACHE||mode==ORCH_ARP_ARTIC_STACCATO||
       mode==ORCH_ARP_ARTIC_SPICCATO) segments=1u;
    for(i=0u;i<segments;i++) {
        uint32_t start=(uint32_t)(((uint64_t)duration*i)/segments);
        uint32_t end=(uint32_t)(((uint64_t)duration*(i+1u))/segments);
        uint32_t segdur=end-start;
        uint32_t start_tick=(uint32_t)(((uint64_t)in->duration_ticks*i)/segments);
        uint32_t end_tick=(uint32_t)(((uint64_t)in->duration_ticks*(i+1u))/segments);
        uint32_t segticks=end_tick-start_tick;
        uint8_t pitch=in->pitch,src;
        uint16_t note_id;
        uint32_t event_id;
        uint8_t art=mode;
        if(!segdur) segdur=1u;
        if(mode==ORCH_ARP_ARTIC_TRILL && (i&1u)) pitch=(uint8_t)(in->pitch+interval>127u?127u:in->pitch+interval);
        else if(mode==ORCH_ARP_ARTIC_TURN) {
            if(i==1u) pitch=(uint8_t)(in->pitch+interval>127u?127u:in->pitch+interval);
            else if(i==3u) pitch=sub_pitch(in->pitch,interval);
        } else if(mode==ORCH_ARP_ARTIC_GRACE && i==0u) {
            pitch=c->grace_direction?sub_pitch(in->pitch,interval):
                  (uint8_t)(in->pitch+interval>127u?127u:in->pitch+interval);
        }
        if(mode==ORCH_ARP_ARTIC_STACCATO) {
            segdur=(uint32_t)(((uint64_t)duration*(c->staccato_gate<5u?5u:c->staccato_gate>100u?100u:c->staccato_gate))/100u);
            end=segdur;
        } else if(mode==ORCH_ARP_ARTIC_SPICCATO) {
            segdur=(uint32_t)(((uint64_t)duration*(c->spiccato_gate<5u?5u:c->spiccato_gate>100u?100u:c->spiccato_gate))/100u);
            end=segdur;
        } else if(mode==ORCH_ARP_ARTIC_GRACE && i==0u) {
            segdur=duration/8u; if(!segdur) segdur=1u;
            end=start+segdur;
        }
        if(mode==ORCH_ARP_ARTIC_GRACE && i==1u) {
            start=duration/8u; end=duration;
            segdur=end-start;
            start_tick=in->duration_ticks/8u;
            end_tick=in->duration_ticks;
            segticks=end_tick-start_tick;
        }
        if(i==0u && mode!=ORCH_ARP_ARTIC_GRACE) {
            note_id=in->note_id; event_id=in->source_event_id; src=in->source;
        } else if(mode==ORCH_ARP_ARTIC_GRACE && i==1u) {
            note_id=in->note_id; event_id=in->source_event_id; src=in->source;
        } else {
            note_id=alloc_note_id(s); event_id=alloc_event_id(s); src=ORCH_EVENT_SOURCE_ARP;
        }
        principal=(uint8_t)(pitch==in->pitch &&
                    ((mode==ORCH_ARP_ARTIC_GRACE)?(i==1u):(i==0u)));
        if(!principal) src=ORCH_EVENT_SOURCE_ARP;
        fill_event(&out[n++],in,ORCH_EVENT_NOTE_ON,frame+start,tick+start_tick,
                   pitch,note_id,event_id,src,art,principal?0u:in->source_event_id,
                   principal?duration:segdur,principal?in->duration_ticks:segticks);
        fill_event(&out[n++],in,ORCH_EVENT_NOTE_OFF,frame+end,tick+end_tick,
                   pitch,note_id,event_id,src,art,principal?0u:in->source_event_id,0u,0u);
    }
    return n;
}
