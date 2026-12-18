/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_arp.h"
#include "orch_string.h"

void orch_arp_init(orch_arp_state_t *s)
{
 if(!s) return;
 memset(s,0,sizeof(*s));
 s->random_state=0x6d2b79f5u; s->next_note_id=0x8000u; s->next_event_id=0x20000000u;
}
void orch_arp_config_init(orch_arp_config_t *c)
{
 if(!c) return;
 memset(c,0,sizeof(*c));
 c->probability=64u;
 c->ornament_density=0u; c->segments=4u; c->neighbor_interval=2u; c->gate=90u;
}
uint8_t orch_arp_family_capabilities(orch_arp_family_t f)
{
 switch(f) {
 case ORCH_ARP_FAMILY_STRINGS: return (uint8_t)(ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO));
 case ORCH_ARP_FAMILY_WOODWINDS: return (uint8_t)(ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_TRILL));
 case ORCH_ARP_FAMILY_BRASS: return (uint8_t)(ORCH_ARP_MASK(ORCH_ARP_ARTIC_LEGATO)|ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO));
 case ORCH_ARP_FAMILY_PERCUSSION: return ORCH_ARP_MASK(ORCH_ARP_ARTIC_TREMOLO);
 default: return 0u;
 }
}
static uint32_t random_next(orch_arp_state_t *s)
{
 uint32_t x=s->random_state; x^=x<<13; x^=x>>17; x^=x<<5; s->random_state=x; return x;
}
static void emit(orch_event_t *o,const orch_event_t *in,uint8_t type,uint8_t pitch,
 uint32_t frame,uint32_t duration,uint32_t id,uint32_t sourceid,uint8_t source)
{
 *o=*in; o->type=type; o->pitch=pitch; o->target_frame=frame;
 o->duration_frames=duration; o->note_id=id; o->source_event_id=sourceid;
 o->source=source; o->parent_event_id=in->source_event_id;
}
uint8_t orch_arp_articulate(orch_arp_state_t *s,const orch_arp_config_t *c,
 const orch_arp_context_t *x,const orch_event_t *in,orch_event_t *out,uint8_t cap)
{
 uint8_t art,segments,i,n=0u,pitch,neighbor,accepted=0u;
 uint32_t duration,id,ev;
 if(!s||!c||!x||!in||!out||cap<2u||in->type!=ORCH_EVENT_NOTE_ON) return 0u;
 art=0u;
 for(i=1u;i<ORCH_ARP_ARTIC_COUNT;i++)
  if((c->enabled_mask&ORCH_ARP_MASK(i)) &&
     (orch_arp_family_capabilities((orch_arp_family_t)x->family)&ORCH_ARP_MASK(i))) { art=i; break; }
 if(art && c->ornament_density) {
  uint32_t roll=random_next(s)%128u;
  accepted=(uint8_t)(roll<c->probability && (random_next(s)%128u)<c->ornament_density);
 }
 if(!accepted || art==ORCH_ARP_ARTIC_LEGATO) {
  emit(&out[0],in,ORCH_EVENT_NOTE_ON,in->pitch,in->target_frame,in->duration_frames,
       in->note_id,in->source_event_id,in->source);
  out[0].articulation=accepted?art:ORCH_ARP_ARTIC_NONE;
  emit(&out[1],in,ORCH_EVENT_NOTE_OFF,in->pitch,in->target_frame+in->duration_frames,0u,
       in->note_id,in->source_event_id,in->source);
  out[1].parent_event_id=in->source_event_id;
  return 2u;
 }
 segments=c->segments; if(segments<2u) segments=2u;
 if(segments>4u) segments=4u;
 if((uint16_t)segments*2u>cap) segments=(uint8_t)(cap/2u);
 if(segments<2u) return 0u;
 duration=in->duration_frames/segments; pitch=in->pitch;
 neighbor=(uint8_t)(pitch+c->neighbor_interval);
 for(i=0u;i<segments;i++) {
  uint32_t start=in->target_frame+(uint32_t)i*duration;
  uint32_t len=(i==(uint8_t)(segments-1u)) ?
    (in->target_frame+in->duration_frames-start) :
    (duration*(uint32_t)(c->gate>100u?100u:c->gate))/100u;
  uint8_t p=(art==ORCH_ARP_ARTIC_TRILL && (i&1u))?neighbor:pitch;
  uint8_t source=(i==0u)?in->source:ORCH_EVENT_SOURCE_ARP;
  id=(i==0u)?in->note_id:s->next_note_id++;
  ev=(i==0u)?in->source_event_id:s->next_event_id++;
  emit(&out[n++],in,ORCH_EVENT_NOTE_ON,p,start,len,id,ev,source);
  out[n-1u].articulation=art;
  emit(&out[n++],in,ORCH_EVENT_NOTE_OFF,p,start+len,0u,id,ev,source);
 }
 return n;
}
