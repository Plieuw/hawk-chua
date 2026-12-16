/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_sequence.h"
#include "orch_engine.h"
#include <stddef.h>
static orch_sequence_config_t sequence_config;
static orch_tonnetz_state_t tonnetz_state;
static orch_arp_state_t arp_state;
static orch_event_t lane_events[ORCH_TONNETZ_LANES][ORCH_ARP_MAX_EVENTS];
static uint8_t lane_count[ORCH_TONNETZ_LANES];
#define ORCH_PATTERN_MAX_EVENTS 64u
static orch_event_t pattern_events[ORCH_PATTERN_MAX_EVENTS];
static orch_sequence_stats_t sequence_stats;
void orch_sequence_config_init(orch_sequence_config_t *c)
{
    uint8_t i;
    if(!c) return;
    orch_event_zero(c,sizeof(*c));
    orch_tonnetz_config_init(&c->tonnetz);
    orch_arp_config_init(&c->arp);
    for(i=0u;i<ORCH_TONNETZ_LANES;i++) c->family[i]=ORCH_ARP_FAMILY_STRINGS;
    c->step_ticks=6u;
    c->pattern_enabled=0u; c->pattern_direction=ORCH_PATTERN_UP;
    c->pattern_rate=4u; c->pattern_gate=80u; c->pattern_octaves=1u;
}
void orch_sequence_init(void)
{
    orch_sequence_config_init(&sequence_config);
    orch_tonnetz_init(&tonnetz_state,&sequence_config.tonnetz);
    orch_arp_init(&arp_state);
    orch_event_zero(&sequence_stats,sizeof(sequence_stats));
    orch_event_zero(lane_count,sizeof(lane_count));
}
static void reset_states_preserving_ids(void)
{
    uint16_t tonnetz_note=tonnetz_state.next_note_id,arp_note=arp_state.next_note_id;
    uint32_t tonnetz_event=tonnetz_state.next_source_event_id,arp_event=arp_state.next_source_event_id;
    orch_tonnetz_init(&tonnetz_state,&sequence_config.tonnetz);
    orch_arp_init(&arp_state);
    if(tonnetz_note>=0x4000u && tonnetz_note<0x8000u) tonnetz_state.next_note_id=tonnetz_note;
    if(tonnetz_event>=0x10000000u) tonnetz_state.next_source_event_id=tonnetz_event;
    if(arp_note>=0x8000u) arp_state.next_note_id=arp_note;
    if(arp_event>=0x20000000u) arp_state.next_source_event_id=arp_event;
}
void orch_sequence_configure(const orch_sequence_config_t *c)
{
    if(!c) return;
    sequence_config=*c;
    reset_states_preserving_ids();
    orch_event_zero(&sequence_stats,sizeof(sequence_stats));
    orch_event_zero(lane_count,sizeof(lane_count));
}
void orch_sequence_reset(void)
{
    reset_states_preserving_ids();
    orch_event_zero(lane_count,sizeof(lane_count));
}
void orch_sequence_set_chord(uint8_t root_pc,uint8_t minor)
{
    uint16_t note_id=tonnetz_state.next_note_id;
    uint32_t event_id=tonnetz_state.next_source_event_id;
    sequence_config.tonnetz.root_pc=(uint8_t)(root_pc%12u);
    sequence_config.tonnetz.minor=(uint8_t)(minor!=0u);
    orch_tonnetz_init(&tonnetz_state,&sequence_config.tonnetz);
    if(note_id>=0x4000u && note_id<0x8000u) tonnetz_state.next_note_id=note_id;
    if(event_id>=0x10000000u) tonnetz_state.next_source_event_id=event_id;
}
void orch_sequence_set_arp_enabled(uint8_t enabled)
{
    if(enabled) {
        sequence_config.arp.enabled_mask=ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|
            ORCH_ARP_MASK(ORCH_ARP_ARTIC_DETACHE)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_STACCATO)|
            ORCH_ARP_MASK(ORCH_ARP_ARTIC_SPICCATO)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL)|
            ORCH_ARP_MASK(ORCH_ARP_ARTIC_TURN)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_GRACE)|
            ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO);
        /* Capability only: probability and density remain user-controlled and default to zero. */
    } else sequence_config.arp.enabled_mask=0u;
}
void orch_sequence_set_part_family(uint8_t part,uint8_t family)
{
    uint8_t i;
    if(family>ORCH_ARP_FAMILY_PERCUSSION) return;
    for(i=0u;i<ORCH_TONNETZ_LANES;i++)
        if(sequence_config.tonnetz.part[i]==part) sequence_config.family[i]=family;
}
void orch_sequence_set_part_range(uint8_t part,uint8_t low_note,uint8_t high_note)
{
    uint8_t i;
    if(low_note>high_note) return;
    for(i=0u;i<ORCH_TONNETZ_LANES;i++)
        if(sequence_config.tonnetz.part[i]==part) {
            sequence_config.tonnetz.low[i]=low_note;
            sequence_config.tonnetz.high[i]=high_note;
        }
}
int orch_sequence_get_config(orch_sequence_config_t *out)
{
    if(!out) return 0;
    *out=sequence_config;
    return 1;
}
int orch_sequence_set_step(uint8_t step,uint8_t transform,uint8_t velocity,uint8_t gate)
{
    orch_tonnetz_step_t *s;
    if(step>=ORCH_TONNETZ_STEPS || transform>ORCH_TONNETZ_R || gate<5u || gate>100u)
        return 0;
    s=&sequence_config.tonnetz.steps[step];
    s->transform=transform;
    s->velocity=velocity>127u?127u:velocity;
    s->gate=gate;
    return 1;
}
void orch_sequence_set_step_count(uint8_t count)
{
    if(count<1u) count=1u;
    if(count>ORCH_TONNETZ_STEPS) count=ORCH_TONNETZ_STEPS;
    sequence_config.tonnetz.step_count=count;
}
void orch_sequence_set_lane_mask(uint8_t mask)
{
    sequence_config.tonnetz.lane_mask=(uint8_t)(mask&0x0Fu);
}
void orch_sequence_set_arp_performance(uint8_t probability,uint8_t density,
                                       uint8_t staccato_gate,uint8_t spiccato_gate)
{
    sequence_config.arp.probability=probability>127u?127u:probability;
    sequence_config.arp.ornament_density=density>127u?127u:density;
    sequence_config.arp.staccato_gate=staccato_gate<5u?5u:staccato_gate>100u?100u:staccato_gate;
    sequence_config.arp.spiccato_gate=spiccato_gate<5u?5u:spiccato_gate>100u?100u:spiccato_gate;
}
void orch_sequence_set_pattern(uint8_t enabled,uint8_t direction,
                               uint8_t rate,uint8_t gate,uint8_t octaves)
{
    sequence_config.pattern_enabled=(uint8_t)(enabled!=0u);
    sequence_config.pattern_direction=direction>ORCH_PATTERN_ROTATE?ORCH_PATTERN_UP:direction;
    sequence_config.pattern_rate=rate<1u?1u:rate>8u?8u:rate;
    sequence_config.pattern_gate=gate<5u?5u:gate>100u?100u:gate;
    sequence_config.pattern_octaves=octaves<1u?1u:octaves>2u?2u:octaves;
}
uint8_t orch_sequence_get_step_ticks(void)
{
    return sequence_config.step_ticks?sequence_config.step_ticks:6u;
}
uint8_t orch_sequence_get_step_count(void)
{
    return sequence_config.tonnetz.step_count?sequence_config.tonnetz.step_count:1u;
}
static int sequence_frame_before(uint32_t a,uint32_t b) { return (int32_t)(a-b)<0; }
uint8_t orch_sequence_step(uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks)
{
    orch_event_t intents[ORCH_TONNETZ_LANES];
    uint8_t n,i,queued=0u;
    uint8_t distance=0u,tension=0u,movement=0u;
    n=orch_tonnetz_next_step(&tonnetz_state,&sequence_config.tonnetz,frame,tick,
                             step_frames,step_ticks,intents,ORCH_TONNETZ_LANES);
    if(!n) return 0u;
    orch_tonnetz_get_metrics(&tonnetz_state,&distance,&tension,&movement);
    orch_event_zero(lane_count,sizeof(lane_count));
    if(sequence_config.pattern_enabled) {
        uint8_t order[ORCH_TONNETZ_LANES],rate=sequence_config.pattern_rate;
        uint8_t octaves=sequence_config.pattern_octaves,dir=sequence_config.pattern_direction;
        uint8_t total,slot;
        uint32_t sub_frames=step_frames/rate,sub_ticks=step_ticks/rate;
        if(!sub_frames) sub_frames=1u;
        if(!sub_ticks) sub_ticks=1u;
        /* Stable pitch sort keeps the section/part identity attached to each chord tone. */
        for(i=0u;i<n;i++) {
            uint8_t j;
            order[i]=i;
            j=i;
            while(j && intents[order[j-1u]].pitch>intents[order[j]].pitch) {
                uint8_t tmp=order[j-1u]; order[j-1u]=order[j]; order[j]=tmp; j--;
            }
        }
        total=(uint8_t)(n*octaves);
        if(!total) return 0u;
        for(slot=0u;slot<rate;slot++) {
            uint8_t pos,idx;
            if(dir==ORCH_PATTERN_UP) pos=(uint8_t)(slot%total);
            else if(dir==ORCH_PATTERN_DOWN) pos=(uint8_t)(total-1u-(slot%total));
            else if(dir==ORCH_PATTERN_UP_DOWN) {
                uint8_t cycle=(uint8_t)(total>1u?2u*total-2u:1u),p=(uint8_t)(slot%cycle);
                pos=p<total?p:(uint8_t)(cycle-p);
            } else if(dir==ORCH_PATTERN_DOWN_UP) {
                uint8_t cycle=(uint8_t)(total>1u?2u*total-2u:1u),p=(uint8_t)(slot%cycle);
                pos=p<total?(uint8_t)(total-1u-p):(uint8_t)(p-total+1u);
            } else pos=(uint8_t)((slot+tonnetz_state.step_index)%total);
            idx=(uint8_t)(pos%n);
            {
                orch_event_t on=intents[order[idx]],off;
                uint32_t start=frame+(uint32_t)slot*sub_frames;
                uint32_t len=(sub_frames*(uint32_t)sequence_config.pattern_gate)/100u;
                uint8_t octave=(uint8_t)(pos/n);
                if(len<1u) len=1u;
                if((uint16_t)on.pitch+(uint16_t)octave*12u>127u) continue;
                on.pitch=(uint8_t)(on.pitch+octave*12u);
                on.target_frame=start;
                on.musical_tick=tick+(uint32_t)slot*sub_ticks;
                on.duration_frames=len;
                on.duration_ticks=(sub_ticks*(uint32_t)sequence_config.pattern_gate)/100u;
                on.source=ORCH_EVENT_SOURCE_ARP;
                on.parent_event_id=intents[order[idx]].source_event_id;
                on.source_event_id=arp_state.next_source_event_id++;
                on.note_id=arp_state.next_note_id++;
                if(arp_state.next_note_id<0x8000u) arp_state.next_note_id=0x8000u;
                off=on; off.type=ORCH_EVENT_NOTE_OFF;
                off.target_frame=start+len; off.duration_frames=0u; off.duration_ticks=0u;
                if(queued+2u>ORCH_PATTERN_MAX_EVENTS) break;
                pattern_events[queued++]=on;
                pattern_events[queued++]=off;
            }
        }
        { uint8_t count=queued; queued=0u;
          for(i=0u;i<count;i++) {
            if(orch_enqueue_event(&pattern_events[i])) { sequence_stats.queued_events++; queued++; }
            else sequence_stats.rejected_events++;
          }
        }
    } else {
        for(i=0u;i<n;i++) {
            uint8_t lane=intents[i].section;
            orch_arp_context_t context;
            uint8_t produced;
            if(lane>=ORCH_TONNETZ_LANES) continue;
            context.tonnetz_distance=distance;
            context.harmonic_tension=tension;
            context.voice_movement=movement;
            context.phrase_position=(uint8_t)(tonnetz_state.step_index);
            context.family=sequence_config.family[lane];
            produced=orch_arp_articulate(&arp_state,&sequence_config.arp,&context,
                                         &intents[i],lane_events[lane],ORCH_ARP_MAX_EVENTS);
            lane_count[lane]=produced;
            sequence_stats.generated_intents++;
        }
        /* Merge the four sorted articulation streams by target frame. */
        {
            uint8_t cursor[ORCH_TONNETZ_LANES]={0u,0u,0u,0u};
            for(;;) {
                int best=-1;
                uint8_t lane;
                for(lane=0u;lane<ORCH_TONNETZ_LANES;lane++) {
                    if(cursor[lane]>=lane_count[lane]) continue;
                    if(best<0 || sequence_frame_before(lane_events[lane][cursor[lane]].target_frame,
                        lane_events[(uint8_t)best][cursor[(uint8_t)best]].target_frame)) best=(int)lane;
                }
                if(best<0) break;
                if(orch_enqueue_event(&lane_events[(uint8_t)best][cursor[(uint8_t)best]])) {
                    queued++; sequence_stats.queued_events++;
                } else sequence_stats.rejected_events++;
                cursor[(uint8_t)best]++;
            }
        }
    }
    sequence_stats.steps++;
    return queued;
}
void orch_sequence_get_metrics(uint8_t *distance,uint8_t *tension,uint8_t *movement)
{
    orch_tonnetz_get_metrics(&tonnetz_state,distance,tension,movement);
}
void orch_sequence_get_stats(orch_sequence_stats_t *out)
{
    if(out) *out=sequence_stats;
}
