/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_arp_pattern.h"
#include "orch_string.h"

void orch_arp_pattern_config_init(orch_arp_pattern_config_t *c)
{
 if(!c) return;
 memset(c,0,sizeof(*c));
 c->mode=ORCH_ARP_PATTERN_UP;
 c->gate=90u;
 c->step_frames=5512u;
 c->step_ticks=12u;
}
void orch_arp_pattern_init(orch_arp_pattern_state_t *s)
{
 if(!s) return;
 memset(s,0,sizeof(*s));
 s->next_note_id=0x9000u;
 s->next_event_id=0x30000000u;
 s->direction=1u;
}
/* Four-step phrase tables are read only at event-generation time. They
 * describe chord-tone order, never new harmony. Octave lifts are optional
 * and remain subject to the configured span and MIDI/register validation. */
static const uint8_t s_family_order[3][4] = {
 {0u,1u,2u,1u}, /* strings: connected bowing arc */
 {0u,2u,1u,2u}, /* woodwinds: breath-shaped leap and return */
 {0u,0u,2u,1u}  /* brass: anchored opening, then response */
};
static const uint8_t s_family_octave[3][4] = {
 {0u,0u,1u,0u},
 {0u,0u,0u,1u},
 {0u,1u,0u,0u}
};

static uint8_t select_index(orch_arp_pattern_state_t *s,
 const orch_arp_pattern_config_t *c,uint8_t count,uint8_t *octave)
{
 uint8_t idx=0u;
 uint8_t span=c->octave_span>3u?3u:c->octave_span;
 uint16_t period;
 *octave=0u;
 switch((orch_arp_pattern_mode_t)c->mode) {
 case ORCH_ARP_PATTERN_STRINGS:
 case ORCH_ARP_PATTERN_WOODWINDS:
 case ORCH_ARP_PATTERN_BRASS: {
  uint8_t family=(uint8_t)(c->mode-ORCH_ARP_PATTERN_STRINGS);
  uint8_t step=(uint8_t)(s->cursor&3u);
  idx=(uint8_t)(s_family_order[family][step]%count);
  *octave=s_family_octave[family][step];
  if(*octave>span) *octave=0u;
  break;
 }
 case ORCH_ARP_PATTERN_DOWN:
  idx=(uint8_t)(count-1u-(s->cursor%count));
  *octave=(uint8_t)((s->cursor/count)%(span+1u));
  break;
 case ORCH_ARP_PATTERN_UP_DOWN:
  if(count==1u) idx=0u;
  else {
   period=(uint16_t)(2u*count-2u);
   idx=(uint8_t)(s->cursor%period);
   if(idx>=count) idx=(uint8_t)(period-idx);
  }
  break;
 case ORCH_ARP_PATTERN_ROTATE:
  idx=(uint8_t)(s->cursor%count);
  break;
 case ORCH_ARP_PATTERN_AS_PLAYED:
  idx=(uint8_t)(s->cursor%count);
  break;
 case ORCH_ARP_PATTERN_UP:
 default:
  idx=(uint8_t)(s->cursor%count);
  *octave=(uint8_t)((s->cursor/count)%(c->octave_span+1u));
  break;
 }
 s->cursor++;
 return idx;
}
uint8_t orch_arp_pattern_generate(orch_arp_pattern_state_t *s,
 const orch_arp_pattern_config_t *c,const orch_event_t *chord,uint8_t count,
 uint32_t frame,uint32_t tick,uint8_t steps,orch_event_t *out,uint8_t cap)
{
 orch_arp_pattern_state_t next;
 uint8_t order[4u],i,j,n=0u,gate;
 uint32_t note_frames,note_ticks;
 if(!s||!c||!chord||!out||!count||count>4u||
    !steps||!c->step_frames||!c->step_ticks) return 0u;
 for(i=0u;i<count;i++) if(chord[i].type!=ORCH_EVENT_NOTE_ON) return 0u;
 if(steps>ORCH_ARP_PATTERN_MAX_STEPS) steps=ORCH_ARP_PATTERN_MAX_STEPS;
 if((uint16_t)steps*2u>cap) steps=(uint8_t)(cap/2u);
 if(!steps) return 0u;
 next=*s;
 for(i=0u;i<count;i++) order[i]=i;
 if(c->mode!=ORCH_ARP_PATTERN_AS_PLAYED) {
  for(i=0u;i<count;i++) for(j=(uint8_t)(i+1u);j<count;j++)
   if(chord[order[j]].pitch<chord[order[i]].pitch) {
    uint8_t t=order[i]; order[i]=order[j]; order[j]=t;
   }
 }
 gate=c->gate>100u?100u:c->gate;
 note_frames=((uint32_t)c->step_frames*gate)/100u;
 note_ticks=((uint32_t)c->step_ticks*gate)/100u;
 for(i=0u;i<steps;i++) {
  uint8_t octave,idx=select_index(&next,c,count,&octave);
  const orch_event_t *parent=&chord[order[idx]];
  uint16_t pitch=(uint16_t)parent->pitch+(uint16_t)octave*12u;
  uint32_t start=frame+(uint32_t)i*c->step_frames;
  uint32_t mtick=tick+(uint32_t)i*c->step_ticks;
  uint32_t id,ev;
  orch_event_t *on,*off;
  /* Never clamp an arp octave onto a different pitch: reject atomically. */
  if(pitch>127u) return 0u;
  id=next.next_note_id++; ev=next.next_event_id++;
  on=&out[n++];
  off=&out[n++];
  *on=*parent;
  on->type=ORCH_EVENT_NOTE_ON; on->source=ORCH_EVENT_SOURCE_ARP;
  on->pitch=(uint8_t)pitch;
  on->target_frame=start; on->musical_tick=mtick;
  on->duration_frames=note_frames; on->duration_ticks=note_ticks;
  on->note_id=id; on->source_event_id=ev; on->parent_event_id=parent->source_event_id;
  *off=*on;
  off->type=ORCH_EVENT_NOTE_OFF;
  off->target_frame=start+note_frames;
  off->duration_frames=0u; off->duration_ticks=0u;
 }
 *s=next;
 return n;
}
