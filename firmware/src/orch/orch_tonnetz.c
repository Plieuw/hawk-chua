/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_tonnetz.h"
#include "orch_string.h"

static uint16_t role_cost(orch_part_role_t role,uint8_t pc,uint8_t root,uint8_t third,uint8_t fifth)
{
 if(pc==root) {
  if(role==ORCH_ROLE_LOW_FOUNDATION) return 0u;
  if(role==ORCH_ROLE_COUNTERLINE || role==ORCH_ROLE_INNER_HARMONY ||
     role==ORCH_ROLE_UPPER_MELODY || role==ORCH_ROLE_BREATHING_LINE) return 4u;
  if(role==ORCH_ROLE_BRASS_SUPPORT) return 2u;
  return 0u;
 }
 if(pc==third) {
  if(role==ORCH_ROLE_INNER_HARMONY || role==ORCH_ROLE_UPPER_MELODY ||
     role==ORCH_ROLE_BREATHING_LINE) return 0u;
  if(role==ORCH_ROLE_COUNTERLINE || role==ORCH_ROLE_BRASS_SUPPORT) return 2u;
  return 5u;
 }
 if(pc==fifth) {
  if(role==ORCH_ROLE_COUNTERLINE || role==ORCH_ROLE_BRASS_SUPPORT ||
     role==ORCH_ROLE_UPPER_MELODY) return 0u;
  if(role==ORCH_ROLE_INNER_HARMONY || role==ORCH_ROLE_BREATHING_LINE) return 1u;
  return 3u;
 }
 return 8u;
}

/* The cue only colours chord-tone ties; it cannot overcome one semitone of
 * voice-leading movement (16 points versus at most 12 points of colour). */
static uint8_t conductor_tone_bonus(orch_part_role_t role,uint8_t pc,
                                    uint8_t root,uint8_t third,uint8_t fifth,
                                    const orch_conductor_cue_t *cue)
{
 if(!cue) return 0u;
 if(cue->downbeat) {
  if(pc==root && (role==ORCH_ROLE_LOW_FOUNDATION ||
                  role==ORCH_ROLE_BRASS_SUPPORT ||
                  role==ORCH_ROLE_UPPER_MELODY)) return 4u;
  return 0u;
 }
 if(cue->phrase_phase<20u || cue->phrase_phase>=108u) {
  if(pc==root && (role==ORCH_ROLE_LOW_FOUNDATION ||
                  role==ORCH_ROLE_BRASS_SUPPORT)) return 4u;
  return 0u;
 }
 if(cue->phrase_phase>=40u && cue->phrase_phase<=88u) {
  if((pc==third || pc==fifth) &&
     (role==ORCH_ROLE_UPPER_MELODY ||
      role==ORCH_ROLE_BREATHING_LINE ||
      role==ORCH_ROLE_BRASS_SUPPORT)) return 4u;
 }
 return 0u;
}

static void transform(uint8_t *root, uint8_t *minor, uint8_t op)
{
 uint8_t r=*root, m=*minor;
 if(op==ORCH_TONNETZ_P) m=(uint8_t)!m;
 else if(op==ORCH_TONNETZ_L) {
  if(!m) r=(uint8_t)((r+4u)%12u); else r=(uint8_t)((r+8u)%12u);
  m=(uint8_t)!m;
 } else if(op==ORCH_TONNETZ_R) {
  if(!m) r=(uint8_t)((r+9u)%12u); else r=(uint8_t)((r+3u)%12u);
  m=(uint8_t)!m;
 }
 *root=r; *minor=m;
}
void orch_tonnetz_config_init(orch_tonnetz_config_t *c)
{
 uint8_t i; if(!c) return; memset(c,0,sizeof(*c));
 c->step_count=1u; c->lane_mask=0x0fu;
 {
  static const uint8_t low[4]={28u,36u,48u,55u};
  static const uint8_t high[4]={55u,67u,76u,88u};
  static const uint8_t center[4]={43u,52u,60u,69u};
  static const orch_part_role_t role[4]={ORCH_ROLE_LOW_FOUNDATION,ORCH_ROLE_COUNTERLINE,ORCH_ROLE_INNER_HARMONY,ORCH_ROLE_UPPER_MELODY};
  for(i=0u;i<ORCH_TONNETZ_LANES;i++) {
   c->lane_low[i]=low[i]; c->lane_high[i]=high[i];
   c->lane_center[i]=center[i]; c->lane_part[i]=i; c->lane_role[i]=role[i];
  }
 }
 for(i=0u;i<ORCH_TONNETZ_MAX_STEPS;i++) {
  c->steps[i].transform=ORCH_TONNETZ_HOLD;
  c->steps[i].velocity=100u; c->steps[i].gate=80u; c->steps[i].lane_mask=0x0fu;
 }
}
int orch_tonnetz_set_lane_range(orch_tonnetz_config_t *c,uint8_t lane,
                                uint8_t low,uint8_t high,uint8_t center)
{
 if(!c || lane>=ORCH_TONNETZ_LANES || low>high ||
    center<low || center>high || high>127u) return 0;
 c->lane_low[lane]=low; c->lane_high[lane]=high; c->lane_center[lane]=center;
 return 1;
}
int orch_tonnetz_set_lane_part(orch_tonnetz_config_t *c,uint8_t lane,uint8_t part)
{
 if(!c || lane>=ORCH_TONNETZ_LANES || part>=8u) return 0;
 c->lane_part[lane]=part;
 return 1;
}
int orch_tonnetz_set_lane_role(orch_tonnetz_config_t *c,uint8_t lane,orch_part_role_t role)
{
 if(!c || lane>=ORCH_TONNETZ_LANES || (unsigned)role>(unsigned)ORCH_ROLE_PERCUSSIVE_ACCENT) return 0;
 c->lane_role[lane]=role; return 1;
}
void orch_tonnetz_init(orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c)
{
 if(!s) return;
 memset(s,0,sizeof(*s));
 if(c) { s->root_pc=(uint8_t)(c->root_pc%12u); s->minor=(uint8_t)(c->minor!=0u); }
 s->next_note_id=0x4000u; s->next_event_id=0x10000000u;
}
int orch_tonnetz_reset_lane_history(orch_tonnetz_state_t *s,uint8_t lane)
{
 uint8_t bit;
 if(!s || lane>=ORCH_TONNETZ_LANES) return 0;
 bit=(uint8_t)(1u<<lane);
 s->voiced_lane_mask=(uint8_t)(s->voiced_lane_mask&(uint8_t)~bit);
 s->previous_pitch[lane]=0u;
 s->has_voicing=(uint8_t)(s->voiced_lane_mask!=0u);
 return 1;
}
uint8_t orch_tonnetz_next_step_cued(orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c,
 const orch_conductor_cue_t *cue,uint32_t frame,uint32_t tick,
 uint32_t step_frames,uint32_t step_ticks,orch_event_t *out,uint8_t capacity)
{
 orch_tonnetz_state_t next;
 uint8_t i,n=0u,required=0u,step,root,minor,vel,gate,lane_mask;
 uint8_t intervals[3], pitches[ORCH_TONNETZ_LANES];
 uint32_t duration_frames,duration_ticks;
 if(!s||!c||!out||!c->step_count||!step_frames||!step_ticks) return 0u;
 /* Atomic generation: no partial chord and no musical-state advance on failure. */
 next=*s;
 step=(uint8_t)(next.step_index%c->step_count);
 lane_mask=(uint8_t)(c->lane_mask&c->steps[step].lane_mask&0x0fu);
 for(i=0u;i<ORCH_TONNETZ_LANES;i++) if(lane_mask&(uint8_t)(1u<<i)) ++required;
 /* A step with no active lanes is invalid rather than silently advancing. */
 if(!required || capacity<required) return 0u;
 root=next.root_pc; minor=next.minor;
 transform(&root,&minor,c->steps[step].transform);
 next.root_pc=root; next.minor=minor;
 next.step_index++;
 next.transition_count=(uint8_t)(next.transition_count+1u);
 next.metric_motion=(uint8_t)(next.transition_count*36u);
 intervals[0]=0u; intervals[1]=minor?3u:4u; intervals[2]=7u;
 /*
  * Bounded greedy voice-leading. Only enabled lanes participate in ordering.
  * If any enabled lane has no legal chord tone in its instrument register,
  * reject the whole chord instead of inventing an out-of-range fallback pitch.
  */
 {
  uint8_t lane,previous=0u,has_previous=0u;
  for(lane=0u;lane<ORCH_TONNETZ_LANES;lane++) {
   uint8_t pc[3],best=0u,found=0u;
   uint16_t best_cost=0xffffu,k;
   uint8_t j;
   pitches[lane]=0u;
   if(!(lane_mask&(uint8_t)(1u<<lane))) continue;
   for(k=0u;k<3u;k++) pc[k]=(uint8_t)((root+intervals[k])%12u);
   for(k=c->lane_low[lane];k<=c->lane_high[lane];k++) {
    uint8_t chord_tone=0u;
    uint16_t cost,target;
    if(has_previous && k<=(uint16_t)previous+2u) continue;
    for(j=0u;j<3u;j++) if((k%12u)==pc[j]) chord_tone=1u;
    if(!chord_tone) continue;
    target=(next.voiced_lane_mask&(uint8_t)(1u<<lane))?
        next.previous_pitch[lane]:c->lane_center[lane];
    /*
     * Smooth voice-leading is the primary objective: one semitone of
     * movement costs more than the complete 0..8 role-colour preference.
     * Role remains a deterministic tie-breaker, not a reason to leap away
     * from a shared chord tone.
     */
    cost=(uint16_t)(((k>target)?(k-target):(target-k))*16u);
    cost=(uint16_t)(cost+role_cost(c->lane_role[lane],(uint8_t)(k%12u),pc[0],pc[1],pc[2]));
    {
     uint8_t bonus=conductor_tone_bonus(c->lane_role[lane],
       (uint8_t)(k%12u),pc[0],pc[1],pc[2],cue);
     cost=(cost>bonus)?(uint16_t)(cost-bonus):0u;
    }
    if(has_previous && (uint16_t)(k-previous)>19u) cost=(uint16_t)(cost+4u);
    if(!found || cost<best_cost) { best=(uint8_t)k; best_cost=cost; found=1u; }
   }
   if(!found) return 0u;
   pitches[lane]=best;
   previous=best;
   has_previous=1u;
   next.previous_pitch[lane]=best;
   next.voiced_lane_mask=(uint8_t)(next.voiced_lane_mask|(uint8_t)(1u<<lane));
  }
  next.has_voicing=1u;
 }
 vel=c->steps[step].velocity; gate=c->steps[step].gate;
 if(gate>100u) gate=100u;
 duration_frames=(step_frames*(uint32_t)gate)/100u;
 duration_ticks=(step_ticks*(uint32_t)gate)/100u;
 for(i=0u;i<ORCH_TONNETZ_LANES;i++) {
  uint32_t id;
  if(!(lane_mask&(uint8_t)(1u<<i))) continue;
  id=next.next_note_id++;
  if(next.next_note_id>=0x8000u) next.next_note_id=0x4000u;
  memset(&out[n],0,sizeof(out[n]));
  out[n].type=ORCH_EVENT_NOTE_ON; out[n].source=ORCH_EVENT_SOURCE_TONNETZ;
  out[n].target_frame=frame; out[n].musical_tick=tick;
  out[n].duration_frames=duration_frames; out[n].duration_ticks=duration_ticks;
  out[n].source_event_id=next.next_event_id++; out[n].note_id=id;
  out[n].pitch=pitches[i]; out[n].velocity=vel; out[n].part=c->lane_part[i];
  n++;
 }
 next.last_degree=root;
 *s=next;
 return n;
}

uint8_t orch_tonnetz_next_step(orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 orch_event_t *out,uint8_t capacity)
{
 return orch_tonnetz_next_step_cued(s,c,0,frame,tick,step_frames,step_ticks,
                                    out,capacity);
}

void orch_tonnetz_get_metrics(const orch_tonnetz_state_t *s,uint8_t *degree,uint8_t *transitions,uint8_t *motion)
{
 if(!s) return;
 if(degree) *degree=s->root_pc;
 if(transitions) *transitions=s->metric_motion;
 if(motion) *motion=s->minor;
}
