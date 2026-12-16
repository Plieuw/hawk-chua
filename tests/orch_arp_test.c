/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "orch_arp.h"
int main(void)
{
    orch_arp_state_t s;
    orch_arp_config_t c;
    orch_arp_context_t x;
    orch_event_t in,out[ORCH_ARP_MAX_EVENTS];
    uint8_t n,i;
    memset(&in,0,sizeof in); memset(&x,0,sizeof x);
    in.type=ORCH_EVENT_NOTE_ON; in.source=ORCH_EVENT_SOURCE_TONNETZ;
    in.target_frame=1000u; in.musical_tick=96u;
    in.duration_frames=1200u; in.duration_ticks=48u;
    in.source_event_id=0x10000001u; in.note_id=0x4001u;
    in.pitch=60u; in.velocity=104u; in.part=1u; in.section=2u; in.player=2u;
    x.family=ORCH_ARP_FAMILY_STRINGS;
    orch_arp_init(&s); orch_arp_config_init(&c);
    n=orch_arp_articulate(&s,&c,&x,&in,out,ORCH_ARP_MAX_EVENTS);
    assert(n==2u);
    assert(out[0].type==ORCH_EVENT_NOTE_ON && out[1].type==ORCH_EVENT_NOTE_OFF);
    assert(out[0].source==ORCH_EVENT_SOURCE_TONNETZ && out[0].note_id==in.note_id);
    assert(out[1].target_frame==2200u && out[0].articulation==ORCH_ARP_ARTIC_NONE);
    c.enabled_mask=ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL);
    c.probability=127u; c.ornament_density=127u; c.segments=4u; c.neighbor_interval=2u;
    orch_arp_init(&s);
    n=orch_arp_articulate(&s,&c,&x,&in,out,ORCH_ARP_MAX_EVENTS);
    assert(n==8u);
    assert(out[0].source==ORCH_EVENT_SOURCE_TONNETZ && out[0].note_id==in.note_id);
    assert(out[0].target_frame==in.target_frame);
    assert(out[1].type==ORCH_EVENT_NOTE_OFF && out[1].target_frame==out[2].target_frame);
    assert(out[2].source==ORCH_EVENT_SOURCE_ARP && out[2].parent_event_id==in.source_event_id);
    assert(out[2].pitch==62u && out[4].pitch==60u && out[6].pitch==62u);
    for(i=0u;i<n;i+=2u) {
        assert(out[i].type==ORCH_EVENT_NOTE_ON);
        assert(out[i+1u].type==ORCH_EVENT_NOTE_OFF);
        assert(out[i].note_id==out[i+1u].note_id);
        assert(out[i].source_event_id==out[i+1u].source_event_id);
        if(i) assert(out[i-1u].target_frame<=out[i].target_frame);
    }
    assert(out[n-1u].target_frame==in.target_frame+in.duration_frames);
    assert(orch_arp_family_capabilities(ORCH_ARP_FAMILY_PERCUSSION)&ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO));
    assert(!(orch_arp_family_capabilities(ORCH_ARP_FAMILY_PERCUSSION)&ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL)));
    c.enabled_mask=ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO);
    c.ornament_density=0u;
    orch_arp_init(&s);
    n=orch_arp_articulate(&s,&c,&x,&in,out,ORCH_ARP_MAX_EVENTS);
    assert(n==2u && out[0].articulation==ORCH_ARP_ARTIC_NONE);
    c.ornament_density=127u;
    c.probability=127u;
    orch_arp_init(&s);
    n=orch_arp_articulate(&s,&c,&x,&in,out,ORCH_ARP_MAX_EVENTS);
    assert(n==2u && out[0].articulation==ORCH_ARP_ARTIC_LEGATO);
    puts("ORCH ARP: opt-in articulations, instrument capability, parent trace, timing: ok");
    return 0;
}
