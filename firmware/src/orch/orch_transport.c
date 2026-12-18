/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_transport.h"
#include "orch_instrument_preset.h"
#include "orch_string.h"
#define ORCH_TRANSPORT_CHORD_EVENTS 4u
#define ORCH_TRANSPORT_ARP_EVENTS (ORCH_ARP_PATTERN_MAX_STEPS * 2u)
#define ORCH_TRANSPORT_BATCH_EVENTS (ORCH_TRANSPORT_ARP_EVENTS + ORCH_PERCUSSION_MAX_EVENTS)

/* The conductor shapes melodic NOTE_ON velocity after table selection. It
 * never edits pitches, timing, note IDs or the stored Tonnetz/ARP tables. */
static void apply_melodic_dynamics(orch_event_t *events,uint8_t count,
                                   const orch_conductor_cue_t *cue)
{
 uint8_t i;
 if(!events||!cue) return;
 for(i=0u;i<count;i++) if(events[i].type==ORCH_EVENT_NOTE_ON)
  events[i].velocity=(uint8_t)(((uint16_t)events[i].velocity*cue->dynamics)/127u);
}

void orch_transport_init(orch_transport_t *t,orch_tonnetz_config_t *tc,
 orch_tonnetz_state_t *ts,orch_arp_pattern_config_t *ac,
 orch_arp_pattern_state_t *as,orch_scheduler_t *scheduler)
{
 if(!t) return;
 memset(t,0,sizeof(*t));
 t->tonnetz_config=tc; t->tonnetz_state=ts;
 t->arp_config=ac; t->arp_state=as; t->scheduler=scheduler;
 t->arp_steps_per_chord=4u;
 t->chord_ticks=192u;
 t->arp_part=6u;
}

void orch_transport_set_conductor_cue(orch_transport_t *t,
 const orch_conductor_cue_t *cue)
{
 if(!t) return;
 if(cue) { t->conductor_cue=*cue; t->conductor_cue_valid=1u; }
 else { memset(&t->conductor_cue,0,sizeof(t->conductor_cue)); t->conductor_cue_valid=0u; }
}

int orch_transport_set_part_preset(orch_transport_t *t,
 uint8_t part,uint8_t preset_id)
{
 if(!t||part>=8u||!orch_preset_phrase_profile((orch_preset_id_t)preset_id)) return 0;
 t->part_preset[part]=preset_id;
 t->part_preset_mask=(uint8_t)(t->part_preset_mask|(uint8_t)(1u<<part));
 return 1;
}

/* Downbeat accents are preset-specific and event-rate only. They are applied
 * after conductor dynamics and phrase shaping, never to NOTE_OFF or percussion. */
static void apply_conductor_downbeat_accents(orch_transport_t *t,
 orch_event_t *events,uint8_t count)
{
 uint8_t i;
 if(!t||!events||!t->conductor_cue_valid||!t->conductor_cue.downbeat) return;
 for(i=0u;i<count;i++) {
  orch_event_t *event=&events[i];
  if(event->type!=ORCH_EVENT_NOTE_ON||event->part>=8u||
     !(t->part_preset_mask&(uint8_t)(1u<<event->part))) continue;
  (void)orch_preset_apply_downbeat_accent(event,
       (orch_preset_id_t)t->part_preset[event->part]);
 }
}

/* Preset phrase shaping is event-rate only. For ARP batches, keep the
 * explicit NOTE_OFF paired to its NOTE_ON after the profile changes gate. */
static void apply_preset_phrasing(orch_transport_t *t,orch_event_t *events,
 uint8_t count,const orch_event_t *chord,uint8_t chord_count)
{
 uint8_t i,phrase_step=0u,arp_step[8]={0u,0u,0u,0u,0u,0u,0u,0u};
 if(!t||!events) return;
 if(t->conductor_cue_valid)
  phrase_step=(uint8_t)(((uint16_t)t->conductor_cue.phrase_phase*4u)/128u);
 for(i=0u;i<count;i++) {
  orch_event_t *on=&events[i];
  uint8_t j;
  const orch_instrument_phrase_profile_t *profile;
  const orch_instrument_preset_t *preset;
  if(on->type!=ORCH_EVENT_NOTE_ON||on->part>=8u||
     !(t->part_preset_mask&(uint8_t)(1u<<on->part))) continue;
  profile=orch_preset_phrase_profile((orch_preset_id_t)t->part_preset[on->part]);
  preset=orch_preset_get((orch_preset_id_t)t->part_preset[on->part]);
  if(!profile||!preset) continue;
  if(on->source==ORCH_EVENT_SOURCE_ARP&&chord&&chord_count) {
   const orch_event_t *candidate=0;
   uint8_t order=profile->arp_order[(uint8_t)((arp_step[on->part]+phrase_step)&3u)];
   uint8_t k;
   /* Select an existing Tonnetz chord tone in this preset's playable range.
    * The source chord is tiny (at most four notes); insertion sort is bounded. */
   {
    const orch_event_t *sorted[4];
    uint8_t n=0u;
    for(k=0u;k<chord_count&&k<4u;k++) {
     uint8_t q;
     if(chord[k].type!=ORCH_EVENT_NOTE_ON||chord[k].pitch<preset->range_low||
        chord[k].pitch>preset->range_high) continue;
     q=n;
     while(q>0u&&sorted[q-1u]->pitch>chord[k].pitch) {
      sorted[q]=sorted[q-1u]; q--;
     }
     sorted[q]=&chord[k]; n++;
    }
    if(n) {
     candidate=sorted[(uint8_t)(order%n)];
     on->pitch=candidate->pitch;
     on->parent_event_id=candidate->source_event_id;
     if(profile->octave_lift[(uint8_t)((arp_step[on->part]+phrase_step)&3u)]) {
      uint16_t lifted=(uint16_t)on->pitch+12u;
      if(lifted<=preset->range_high&&lifted<=127u) on->pitch=(uint8_t)lifted;
     }
    }
   }
   arp_step[on->part]++;
  }
  if(!orch_preset_shape_phrase_event(on,
       (orch_preset_id_t)t->part_preset[on->part],phrase_step)) continue;
  if(on->source!=ORCH_EVENT_SOURCE_ARP) continue;
  for(j=0u;j<count;j++) {
   orch_event_t *off=&events[j];
   if(off->type==ORCH_EVENT_NOTE_OFF&&off->note_id==on->note_id) {
    off->pitch=on->pitch;
    off->parent_event_id=on->parent_event_id;
    off->target_frame=on->target_frame+on->duration_frames;
    off->musical_tick=on->musical_tick+on->duration_ticks;
    break;
   }
  }
 }
}

void orch_transport_bind_percussion(orch_transport_t *t,
 orch_percussion_config_t *config,orch_percussion_state_t *state)
{
 if(!t) return;
 t->percussion_config=config; t->percussion_state=state;
}

void orch_transport_set_sequence_running(orch_transport_t *t,uint8_t running)
{
 if(t) t->sequence_running=(uint8_t)(running!=0u);
}
void orch_transport_set_arp_running(orch_transport_t *t,uint8_t running)
{
 if(!t) return;
 running=(uint8_t)(running!=0u);
 if(running&&!t->arp_running&&t->arp_state) orch_arp_pattern_init(t->arp_state);
 t->arp_running=running;
}
void orch_transport_set_arp_steps_per_chord(orch_transport_t *t,uint8_t steps)
{
 if(!t) return;
 if(steps<1u) steps=1u;
 if(steps>ORCH_ARP_PATTERN_MAX_STEPS) steps=ORCH_ARP_PATTERN_MAX_STEPS;
 t->arp_steps_per_chord=steps;
}

int orch_transport_submit_chord(orch_transport_t *t,const orch_event_t *chord,
 uint8_t count,uint32_t frame,uint32_t tick)
{
 orch_event_t generated[ORCH_TRANSPORT_ARP_EVENTS];
 orch_arp_pattern_state_t saved;
 uint8_t i,n;
 if(!t||!t->scheduler||!chord||!count||count>ORCH_TRANSPORT_CHORD_EVENTS) return 0;
 for(i=0u;i<count;i++) if(chord[i].type!=ORCH_EVENT_NOTE_ON) return 0;
 if(!t->arp_running) return orch_scheduler_enqueue(t->scheduler,chord,count);
 if(!t->arp_config||!t->arp_state) return 0;
 saved=*t->arp_state;
 n=orch_arp_pattern_generate(t->arp_state,t->arp_config,chord,count,frame,tick,
  t->arp_steps_per_chord,generated,ORCH_TRANSPORT_ARP_EVENTS);
 if(n) {
  if(t->conductor_cue_valid) apply_melodic_dynamics(generated,n,&t->conductor_cue);
  apply_preset_phrasing(t,generated,n,chord,count);
  apply_conductor_downbeat_accents(t,generated,n);
 }
 if(!n||!orch_scheduler_enqueue(t->scheduler,generated,n)) {
  *t->arp_state=saved; ++t->rejected_batches; return 0;
 }
 ++t->arp_chords;
 return 1;
}

int orch_transport_sequence_step(orch_transport_t *t,uint32_t frame,
 uint32_t tick,uint32_t step_frames,uint32_t step_ticks)
{
 orch_event_t chord[ORCH_TRANSPORT_CHORD_EVENTS];
 orch_event_t batch[ORCH_TRANSPORT_BATCH_EVENTS];
 orch_tonnetz_state_t saved_tonnetz;
 orch_arp_pattern_state_t saved_arp;
 orch_percussion_state_t saved_percussion;
 uint8_t chord_count,arp_count=0u,percussion_count=0u,total=0u;
 uint8_t percussion_bound=0u;
 if(!t||!t->sequence_running||!t->tonnetz_config||!t->tonnetz_state||
    !t->scheduler||!step_frames||!step_ticks) return 0;

 saved_tonnetz=*t->tonnetz_state;
 if(t->arp_running) {
  if(!t->arp_config||!t->arp_state) return 0;
  saved_arp=*t->arp_state;
 }
 if(t->percussion_config||t->percussion_state) {
  if(!t->percussion_config||!t->percussion_state||
     t->percussion_config->part>=8u) return 0;
  saved_percussion=*t->percussion_state;
  percussion_bound=1u;
 }

 chord_count=orch_tonnetz_next_step_cued(t->tonnetz_state,t->tonnetz_config,
  t->conductor_cue_valid?&t->conductor_cue:0,frame,tick,step_frames,step_ticks,
  chord,ORCH_TRANSPORT_CHORD_EVENTS);
 if(!chord_count) return 0;

 if(t->arp_running) {
  arp_count=orch_arp_pattern_generate(t->arp_state,t->arp_config,chord,
   chord_count,frame,tick,t->arp_steps_per_chord,batch,
   ORCH_TRANSPORT_ARP_EVENTS);
  if(!arp_count) goto rollback;
  total=arp_count;
 } else {
  uint8_t i;
  for(i=0u;i<chord_count;i++) batch[total++]=chord[i];
 }

 if(t->conductor_cue_valid) apply_melodic_dynamics(batch,total,&t->conductor_cue);
 apply_preset_phrasing(t,batch,total,chord,chord_count);
 apply_conductor_downbeat_accents(t,batch,total);

 if(percussion_bound) {
  percussion_count=orch_percussion_generate_step_cued(t->percussion_state,
   t->percussion_config,(uint8_t)saved_tonnetz.step_index,frame,tick,
   step_frames,step_ticks,t->conductor_cue_valid?&t->conductor_cue:0,
   batch+total,
   (uint8_t)(ORCH_TRANSPORT_BATCH_EVENTS-total));
  /* A zero count is a valid rest step; invalid configuration was checked above. */
  total=(uint8_t)(total+percussion_count);
 }
 if(!orch_scheduler_enqueue(t->scheduler,batch,total)) goto rollback;
 ++t->sequence_steps;
 if(t->arp_running) ++t->arp_chords;
 if(percussion_bound&&percussion_count) ++t->percussion_steps;
 return 1;

rollback:
 *t->tonnetz_state=saved_tonnetz;
 if(t->arp_running) *t->arp_state=saved_arp;
 if(percussion_bound) *t->percussion_state=saved_percussion;
 ++t->rejected_batches;
 return 0;
}

/* ---- the one musical clock ---------------------------------------------- */

void orch_transport_clock_reset(orch_transport_t *t,uint32_t frame)
{
 if(!t) return;
 t->clock_tick=0u;
 t->clock_frame_q8=frame<<8;
}
void orch_transport_set_chord_ticks(orch_transport_t *t,uint16_t ticks)
{
 if(!t) return;
 if(ticks<24u) ticks=24u;
 if(ticks>768u) ticks=768u;
 t->chord_ticks=(uint16_t)((ticks/24u)*24u);   /* whole sixteenths */
}
int orch_transport_set_arp_part(orch_transport_t *t,uint8_t part)
{
 if(!t||part>=8u) return 0;
 t->arp_part=part; return 1;
}
void orch_transport_set_live_chord(orch_transport_t *t,const uint8_t *p,uint8_t n)
{
 uint8_t i,j;
 if(!t) return;
 if(!p) n=0u;
 if(n>ORCH_TONNETZ_LANES) n=ORCH_TONNETZ_LANES;
 for(i=0u;i<n;i++) t->live_pitch[i]=p[i];
 for(i=0u;i<n;i++) for(j=(uint8_t)(i+1u);j<n;j++)
  if(t->live_pitch[j]<t->live_pitch[i]) {
   uint8_t x=t->live_pitch[i]; t->live_pitch[i]=t->live_pitch[j]; t->live_pitch[j]=x;
  }
 t->live_count=n;
}
void orch_transport_cue_harmony(orch_transport_t *t,uint8_t root,uint8_t minor)
{
 if(!t) return;
 t->cue_root=(uint8_t)(root%12u); t->cue_minor=(uint8_t)(minor!=0u);
 t->cue_pending=1u;
}

/* An ARP pitch folded by octaves into the ARP part's instrument register. */
static uint8_t fold_to_part(const orch_transport_t *t,uint8_t part,uint16_t pitch)
{
 const orch_instrument_preset_t *p=0;
 if(t->part_preset_mask&(uint8_t)(1u<<part))
  p=orch_preset_get((orch_preset_id_t)t->part_preset[part]);
 if(!p||p->range_high<p->range_low+12u) return (uint8_t)(pitch>127u?127u:pitch);
 while(pitch>p->range_high) pitch=(uint16_t)(pitch-12u);
 while(pitch<p->range_low) pitch=(uint16_t)(pitch+12u);
 return (uint8_t)pitch;
}

static uint8_t clock_seq_step(orch_transport_t *t,uint32_t frame,uint32_t fpt_q8,
 orch_event_t *batch,uint8_t cap)
{
 orch_tonnetz_config_t cfg;
 orch_event_t chord[ORCH_TRANSPORT_CHORD_EVENTS];
 uint32_t step_frames=(uint32_t)(((uint32_t)t->chord_ticks*fpt_q8)>>8);
 uint8_t n,i;
 cfg=*t->tonnetz_config;
 if(t->cue_pending) {                 /* the musician's chord: played as is */
  t->tonnetz_state->root_pc=t->cue_root; t->tonnetz_state->minor=t->cue_minor;
  if(cfg.step_count)
   cfg.steps[t->tonnetz_state->step_index%cfg.step_count].transform=ORCH_TONNETZ_HOLD;
  t->cue_pending=0u;
 }
 n=orch_tonnetz_next_step_cued(t->tonnetz_state,&cfg,
  t->conductor_cue_valid?&t->conductor_cue:0,frame,t->clock_tick,
  step_frames?step_frames:1u,t->chord_ticks,chord,ORCH_TRANSPORT_CHORD_EVENTS);
 if(!n||n>cap) return 0u;
 t->harmony_count=n;
 for(i=0u;i<n;i++) { t->harmony_pitch[i]=chord[i].pitch; batch[i]=chord[i]; }
 if(t->conductor_cue_valid) apply_melodic_dynamics(batch,n,&t->conductor_cue);
 apply_preset_phrasing(t,batch,n,chord,n);
 apply_conductor_downbeat_accents(t,batch,n);
 ++t->sequence_steps;
 return n;
}

static uint8_t clock_arp_step(orch_transport_t *t,uint32_t frame,uint32_t fpt_q8,
 orch_event_t *out,uint8_t cap)
{
 orch_event_t chord[ORCH_TONNETZ_LANES];
 orch_arp_pattern_config_t c;
 const uint8_t *src; uint8_t count,i,n;
 if(cap<2u||!t->arp_config||!t->arp_state) return 0u;
 if(t->sequence_running) { src=t->harmony_pitch; count=t->harmony_count; }
 else { src=t->live_pitch; count=t->live_count; }
 if(!count) return 0u;
 memset(chord,0,sizeof(chord));
 for(i=0u;i<count;i++) {
  chord[i].type=ORCH_EVENT_NOTE_ON; chord[i].pitch=src[i];
  chord[i].velocity=t->sequence_running?96u:100u; chord[i].part=t->arp_part;
  chord[i].source_event_id=0x60000000u+t->arp_notes;
 }
 c=*t->arp_config;
 if(!c.step_ticks) c.step_ticks=24u;
 c.step_frames=(uint16_t)((((uint32_t)c.step_ticks*fpt_q8)>>8) ? (((uint32_t)c.step_ticks*fpt_q8)>>8) : 1u);
 n=orch_arp_pattern_generate(t->arp_state,&c,chord,count,frame,t->clock_tick,1u,out,cap);
 for(i=0u;i<n;i++) {
  out[i].part=t->arp_part;
  out[i].pitch=fold_to_part(t,t->arp_part,out[i].pitch);
 }
 if(n&&t->conductor_cue_valid) apply_melodic_dynamics(out,n,&t->conductor_cue);
 if(n&&(t->part_preset_mask&(uint8_t)(1u<<t->arp_part))) {
  uint8_t cell=t->conductor_cue_valid?(uint8_t)(((uint16_t)t->conductor_cue.phrase_phase*4u)/128u):0u;
  for(i=0u;i<n;i++) if(out[i].type==ORCH_EVENT_NOTE_ON) {
   uint8_t j;
   (void)orch_preset_shape_phrase_event(&out[i],(orch_preset_id_t)t->part_preset[t->arp_part],cell);
   for(j=0u;j<n;j++) if(out[j].type==ORCH_EVENT_NOTE_OFF&&out[j].note_id==out[i].note_id) {
    out[j].pitch=out[i].pitch;
    out[j].target_frame=out[i].target_frame+out[i].duration_frames;
   }
  }
 }
 if(n) ++t->arp_notes;
 return n;
}

uint16_t orch_transport_advance(orch_transport_t *t,uint32_t frame,
 uint32_t frames,uint32_t fpt_q8)
{
 orch_event_t batch[ORCH_TRANSPORT_BATCH_EVENTS];
 uint16_t total=0u;
 uint32_t end_q8=(frame+frames)<<8;
 uint8_t guard=0u;
 if(!t||!t->scheduler||!fpt_q8) return 0u;
 if(!t->sequence_running&&!t->arp_running) {
  /* Stopped: the clock waits at the start of the next block. */
  t->clock_frame_q8=end_q8;
  return 0u;
 }
 /* Never fall behind by more than a block (a tempo jump or a late call). */
 if((int32_t)(t->clock_frame_q8-(frame<<8))<0) t->clock_frame_q8=frame<<8;
 while((int32_t)(t->clock_frame_q8-end_q8)<0&&guard<32u) {
  uint32_t at=t->clock_frame_q8>>8;
  uint8_t n=0u;
  uint16_t aticks;
  if(t->sequence_running&&t->chord_ticks&&(t->clock_tick%t->chord_ticks)==0u)
   n=(uint8_t)(n+clock_seq_step(t,at,fpt_q8,batch+n,(uint8_t)(ORCH_TRANSPORT_BATCH_EVENTS-n)));
  if(t->sequence_running&&t->percussion_config&&t->percussion_state&&
     (t->clock_tick%24u)==0u&&t->percussion_config->part<8u) {
   uint8_t k=orch_percussion_generate_step_cued(t->percussion_state,t->percussion_config,
    (uint8_t)((t->clock_tick/24u)%ORCH_PERCUSSION_STEPS),at,t->clock_tick,
    (uint32_t)((24u*fpt_q8)>>8),24u,t->conductor_cue_valid?&t->conductor_cue:0,
    batch+n,(uint8_t)(ORCH_TRANSPORT_BATCH_EVENTS-n));
   if(k) ++t->percussion_steps;
   n=(uint8_t)(n+k);
  }
  aticks=t->arp_config&&t->arp_config->step_ticks?t->arp_config->step_ticks:24u;
  if(t->arp_running&&(t->clock_tick%aticks)==0u)
   n=(uint8_t)(n+clock_arp_step(t,at,fpt_q8,batch+n,(uint8_t)(ORCH_TRANSPORT_BATCH_EVENTS-n)));
  if(n) {
   if(orch_scheduler_enqueue(t->scheduler,batch,n)) total=(uint16_t)(total+n);
   else ++t->rejected_batches;
  }
  ++t->clock_tick;
  t->clock_frame_q8+=fpt_q8;
  ++guard;
 }
 return total;
}
