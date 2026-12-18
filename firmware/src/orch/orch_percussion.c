/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_percussion.h"
#include "orch_string.h"

/* GM percussion pitches; zero denotes an empty slot. */
static const uint8_t patterns[ORCH_PERCUSSION_PRESET_COUNT][16][3] = {
 {{36,0,0},{0,0,0},{0,42,0},{0,0,0},{36,0,0},{0,0,0},{38,42,0},{0,0,0},
  {36,0,0},{0,0,0},{0,42,0},{0,0,0},{36,0,0},{0,0,0},{38,49,0},{0,0,0}},
 {{36,42,0},{0,0,0},{38,42,0},{0,0,0},{36,42,0},{0,0,0},{38,42,0},{0,0,0},
  {36,42,0},{0,0,0},{38,42,0},{0,0,0},{36,42,0},{0,0,0},{38,42,0},{0,0,0}},
 {{47,0,0},{0,0,0},{0,0,0},{0,0,0},{47,0,0},{0,0,0},{50,0,0},{0,0,0},
  {47,0,0},{0,0,0},{0,0,0},{0,0,0},{47,0,0},{0,0,0},{50,0,0},{0,0,0}},
 {{0,42,0},{0,0,0},{0,81,0},{0,0,0},{36,42,0},{0,0,0},{0,81,0},{0,0,0},
  {0,42,0},{0,0,0},{0,81,0},{0,0,0},{36,42,0},{0,0,0},{0,81,0},{0,0,0}},
 {{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},
  {38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0},{38,0,0}}
};

void orch_percussion_config_init(orch_percussion_config_t *c,
                                 orch_percussion_preset_t preset,
                                 uint8_t part)
{
 uint8_t i,j;
 if(!c) return;
 memset(c,0,sizeof(*c));
 if((unsigned)preset >= (unsigned)ORCH_PERCUSSION_PRESET_COUNT)
  preset=ORCH_PERCUSSION_ORCHESTRAL;
 c->part=part; c->preset=(uint8_t)preset; c->subdivisions=1u; c->gate=72u; c->swing=0u;
 for(i=0u;i<16u;i++) for(j=0u;j<3u;j++) {
  c->hits[i][j].pitch=patterns[preset][i][j];
  c->hits[i][j].velocity=patterns[preset][i][j] ?
   (j==0u?104u:78u):0u;
 }
}

int orch_percussion_set_hit(orch_percussion_config_t *c,uint8_t step,
 uint8_t slot,uint8_t pitch,uint8_t velocity,uint8_t offset)
{
 orch_percussion_hit_t *hit;
 if(!c||step>=ORCH_PERCUSSION_STEPS||slot>=ORCH_PERCUSSION_HITS_PER_STEP||
    pitch==0u||pitch>127u||velocity==0u||velocity>127u||offset>15u)
  return 0;
 hit=&c->hits[step][slot];
 hit->pitch=pitch; hit->velocity=velocity; hit->offset=offset;
 return 1;
}
void orch_percussion_clear_hit(orch_percussion_config_t *c,uint8_t step,
 uint8_t slot)
{
 if(!c||step>=ORCH_PERCUSSION_STEPS||slot>=ORCH_PERCUSSION_HITS_PER_STEP) return;
 memset(&c->hits[step][slot],0,sizeof(c->hits[step][slot]));
}
int orch_percussion_toggle_hit(orch_percussion_config_t *c,uint8_t step,
                               uint8_t slot)
{
 static const uint8_t defaults[ORCH_PERCUSSION_PRESET_COUNT][3]={
  {36u,49u,47u}, {36u,38u,42u}, {47u,50u,53u},
  {42u,81u,49u}, {38u,38u,38u}
 };
 orch_percussion_hit_t *hit;
 uint8_t preset;
 if(!c||step>=ORCH_PERCUSSION_STEPS||slot>=ORCH_PERCUSSION_HITS_PER_STEP)
  return 0;
 hit=&c->hits[step][slot];
 if(hit->pitch) { memset(hit,0,sizeof(*hit)); return 1; }
 preset=c->preset<ORCH_PERCUSSION_PRESET_COUNT?c->preset:0u;
 hit->pitch=defaults[preset][slot];
 hit->velocity=slot==0u?104u:78u;
 hit->offset=0u;
 return 1;
}
void orch_percussion_state_init(orch_percussion_state_t *s)
{
 if(!s) return;
 memset(s,0,sizeof(*s));
 s->next_note_id=0xa000u; s->next_event_id=0x50000000u;
}

static uint8_t percussion_generate_step(orch_percussion_state_t *s,
 const orch_percussion_config_t *c,uint8_t step_index,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 const orch_conductor_cue_t *cue,orch_event_t *out,uint8_t capacity)
{
 uint8_t div,gate,swing,slot,sub,n=0u,needed=0u;
 uint8_t index=(uint8_t)(step_index%ORCH_PERCUSSION_STEPS);
 if(!s||!c||!out||!step_frames||!step_ticks||c->part>=8u) return 0u;
 div=(c->subdivisions==2u||c->subdivisions==4u)?c->subdivisions:1u;
 gate=c->gate<1u?1u:(c->gate>100u?100u:c->gate);
 swing=c->swing>50u?50u:c->swing;
 for(slot=0u;slot<3u;slot++)
  if(c->hits[index][slot].pitch) needed=(uint8_t)(needed+div*2u);
 if(!needed||needed>capacity||needed>ORCH_PERCUSSION_MAX_EVENTS) return 0u;
 for(slot=0u;slot<3u;slot++) {
  const orch_percussion_hit_t *hit=&c->hits[index][slot];
  if(!hit->pitch) continue;
  for(sub=0u;sub<div;sub++) {
   uint32_t sf=step_frames/div, st=step_ticks/div;
   uint32_t of=((uint32_t)hit->offset*step_frames)/16u;
   uint32_t ot=((uint32_t)hit->offset*step_ticks)/16u;
   uint32_t swf=(sub&1u)?(sf*swing)/100u:0u;
   uint32_t swt=(sub&1u)?(st*swing)/100u:0u;
   uint32_t at=frame+(uint32_t)sub*sf+of+swf;
   uint32_t mt=tick+(uint32_t)sub*st+ot+swt;
   uint32_t dur=(sf*gate)/100u;
   uint16_t velocity=hit->velocity;
   uint32_t id=s->next_note_id++,eid=s->next_event_id++;
   /* The table remains authoritative for pitch and base velocity. */
   if(cue) velocity=(uint16_t)((velocity*cue->dynamics)/127u);
   if(cue && cue->downbeat && slot==0u) velocity=(uint16_t)((velocity*108u)/100u);
   if(velocity>127u) velocity=127u;
   orch_event_t *on=&out[n++],*off=&out[n++];
   memset(on,0,sizeof(*on));
   on->type=ORCH_EVENT_NOTE_ON; on->source=ORCH_EVENT_SOURCE_PERCUSSION;
   on->midi_channel=10u; on->pitch=hit->pitch;
   on->velocity=(uint8_t)velocity;
   on->part=c->part; on->target_frame=at; on->musical_tick=mt;
   on->duration_frames=dur; on->duration_ticks=(st*gate)/100u;
   on->source_event_id=eid; on->parent_event_id=eid; on->note_id=id;
   *off=*on; off->type=ORCH_EVENT_NOTE_OFF;
   off->target_frame=at+dur; off->musical_tick=mt+on->duration_ticks;
   off->duration_frames=0u; off->duration_ticks=0u;
  }
 }
 ++s->generated_steps;
 return n;
}

uint8_t orch_percussion_generate_step_cued(orch_percussion_state_t *s,
 const orch_percussion_config_t *c,uint8_t step_index,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 const orch_conductor_cue_t *cue,orch_event_t *out,uint8_t capacity)
{
 return percussion_generate_step(s,c,step_index,frame,tick,step_frames,
                                 step_ticks,cue,out,capacity);
}

uint8_t orch_percussion_generate_step(orch_percussion_state_t *s,
 const orch_percussion_config_t *c,uint8_t step_index,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 orch_event_t *out,uint8_t capacity)
{
 return percussion_generate_step(s,c,step_index,frame,tick,step_frames,
                                 step_ticks,0,out,capacity);
}
