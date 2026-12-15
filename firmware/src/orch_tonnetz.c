/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_tonnetz.h"
#include <stddef.h>
static uint8_t pc12(int v) { return (uint8_t)((v%12+12)%12); }
void orch_tonnetz_config_init(orch_tonnetz_config_t *c)
{
    uint8_t i;
    if(!c) return;
    orch_event_zero(c,0,sizeof(*c));
    c->root_pc=0u; c->minor=0u; c->step_count=4u; c->lane_mask=0x0Fu;
    for(i=0u;i<ORCH_TONNETZ_LANES;i++) {
        c->part[i]=i;
        c->low[i]=(uint8_t)(i==0u?36u:i==1u?48u:i==2u?55u:64u);
        c->high[i]=(uint8_t)(i==0u?55u:i==1u?67u:i==2u?76u:88u);
    }
    for(i=0u;i<ORCH_TONNETZ_STEPS;i++) {
        c->steps[i].transform=ORCH_TONNETZ_HOLD;
        c->steps[i].velocity=96u;
        c->steps[i].gate=80u;
    }
}
void orch_tonnetz_init(orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c)
{
    uint8_t i;
    if(!s) return;
    orch_event_zero(s,0,sizeof(*s));
    s->root_pc=c?pc12(c->root_pc):0u;
    s->minor=c?(uint8_t)(c->minor!=0u):0u;
    s->next_note_id=0x4000u;
    s->next_source_event_id=0x10000000u;
    for(i=0u;i<ORCH_TONNETZ_LANES;i++) s->last_pitch[i]=-1;
}
static void apply_transform(orch_tonnetz_state_t *s,uint8_t tr)
{
    uint8_t old=s->root_pc;
    if(tr==ORCH_TONNETZ_P) s->minor=(uint8_t)!s->minor;
    else if(tr==ORCH_TONNETZ_L) {
        s->root_pc=pc12((int)s->root_pc+(s->minor?8:4));
        s->minor=(uint8_t)!s->minor;
    } else if(tr==ORCH_TONNETZ_R) {
        s->root_pc=pc12((int)s->root_pc+(s->minor?3:9));
        s->minor=(uint8_t)!s->minor;
    }
    {
        uint8_t d=(uint8_t)((s->root_pc+12u-old)%12u);
        s->tonnetz_distance=d>6u?(uint8_t)(12u-d):d;
        s->harmonic_tension=(tr==ORCH_TONNETZ_HOLD)?0u:
                            tr==ORCH_TONNETZ_P?24u:
                            tr==ORCH_TONNETZ_L?72u:88u;
    }
}
static int abs_i(int x) { return x<0?-x:x; }
static uint8_t chord_pcs(const orch_tonnetz_state_t *s,uint8_t pcs[3])
{
    pcs[0]=s->root_pc;
    pcs[1]=pc12((int)s->root_pc+(s->minor?3:4));
    pcs[2]=pc12((int)s->root_pc+7);
    return 3u;
}
static uint8_t make_candidates(uint8_t lo,uint8_t hi,const uint8_t *pcs,
                               int target,int cand[3])
{
    int best_cost[3]={32767,32767,32767};
    uint8_t n=0u,p,j;
    if(lo>hi) return 0u;
    for(p=lo;p<=hi;p++) {
        uint8_t k,ok=0u;
        for(k=0u;k<3u;k++) if((p%12u)==pcs[k]) {ok=1u;break;}
        if(!ok) continue;
        for(j=0u;j<3u;j++) {
            int cost=abs_i((int)p-target);
            if(cost<best_cost[j]) {
                uint8_t z;
                for(z=2u;z>j;z--) {best_cost[z]=best_cost[z-1u];cand[z]=cand[z-1u];}
                best_cost[j]=cost; cand[j]=(int)p;
                if(n<3u) n++;
                break;
            }
        }
        if(p==127u) break;
    }
    return n;
}
static int choose_voicing(const orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c,
                          const uint8_t pcs[3],int chosen[4])
{
    int cand[4][3],target[4],best[4]={-1,-1,-1,-1};
    uint8_t count[4],i,a,b,d,e;
    int best_cost=0x7fffffff;
    for(i=0u;i<4u;i++) {
        uint8_t lo=c->low[i],hi=c->high[i];
        if(hi>127u) hi=127u;
        if(lo>hi) {lo=(uint8_t)(i==0u?36u:48u);hi=(uint8_t)(i==0u?55u:88u);}
        target[i]=s->last_valid[i]?s->last_pitch[i]:(int)(lo+hi)/2;
        count[i]=make_candidates(lo,hi,pcs,target[i],cand[i]);
        if(!count[i]) return 0;
    }
    for(a=0u;a<count[0];a++) for(b=0u;b<count[1];b++)
    for(d=0u;d<count[2];d++) for(e=0u;e<count[3];e++) {
        int v[4]={cand[0][a],cand[1][b],cand[2][d],cand[3][e]};
        int cost=0,valid=1;
        for(i=0u;i<4u;i++) {
            cost+=abs_i(v[i]-target[i])*(s->last_valid[i]?4:1);
            if(i && v[i]<=v[i-1u]) valid=0;
        }
        if(!valid) continue;
        /* Avoid extreme adjacent spacing while retaining register constraints. */
        for(i=1u;i<4u;i++) {
            int gap=v[i]-v[i-1u];
            if(gap<3) cost+=(3-gap)*18;
            if(gap>19) cost+=(gap-19)*3;
        }
        if(cost<best_cost) {best_cost=cost;for(i=0u;i<4u;i++)best[i]=v[i];}
    }
    if(best[0]<0) {
        for(i=0u;i<4u;i++) best[i]=cand[i][0];
    }
    for(i=0u;i<4u;i++) chosen[i]=best[i];
    return 1;
}
uint8_t orch_tonnetz_next_step(orch_tonnetz_state_t *s,const orch_tonnetz_config_t *c,
                               uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
                               orch_event_t *out,uint8_t capacity)
{
    uint8_t i,n=0u,pcs[3],count,active=0u;
    int pitch[4],movement=0,moved=0;
    const orch_tonnetz_step_t *st;
    uint8_t required=0u;
    if(!s||!c||!out||!capacity||!c->step_count) return 0u;
    for(i=0u;i<ORCH_TONNETZ_LANES;i++) if(c->lane_mask&(1u<<i)) required++;
    if(capacity<required) return 0u;
    count=c->step_count>ORCH_TONNETZ_STEPS?ORCH_TONNETZ_STEPS:c->step_count;
    st=&c->steps[s->step_index%count];
    apply_transform(s,st->transform);
    chord_pcs(s,pcs);
    if(!choose_voicing(s,c,pcs,pitch)) return 0u;
    for(i=0u;i<ORCH_TONNETZ_LANES && n<capacity;i++) {
        orch_event_t *e;
        uint8_t vel,gate;
        if(!(c->lane_mask&(1u<<i))) continue;
        vel=st->velocity?st->velocity:96u;
        if(vel>127u) vel=127u;
        gate=st->gate<5u?5u:st->gate>100u?100u:st->gate;
        e=&out[n++]; orch_event_zero(e,0,sizeof(*e));
        e->target_frame=frame; e->musical_tick=tick;
        e->duration_frames=(uint32_t)(((uint64_t)step_frames*gate)/100u);
        if(!e->duration_frames) e->duration_frames=1u;
        e->duration_ticks=(uint32_t)(((uint64_t)step_ticks*gate)/100u);
        e->source_event_id=s->next_source_event_id++;
        e->note_id=s->next_note_id++;
        if(s->next_note_id<0x4000u || s->next_note_id>=0x8000u) s->next_note_id=0x4000u;
        e->type=ORCH_EVENT_NOTE_ON; e->source=ORCH_EVENT_SOURCE_TONNETZ;
        e->pitch=(uint8_t)pitch[i]; e->velocity=vel; e->part=c->part[i]<4u?c->part[i]:i;
        e->section=i; e->player=i; e->articulation=0u; e->priority=128u;
        if(s->last_valid[i]) {movement+=abs_i(pitch[i]-s->last_pitch[i]);moved++;}
        s->last_pitch[i]=(int16_t)pitch[i]; s->last_valid[i]=1u; active++;
    }
    s->active_lanes=active;
    s->voice_movement=moved?(uint8_t)(movement/moved>127?127:movement/moved):0u;
    s->step_index=(uint8_t)((s->step_index+1u)%count);
    return n;
}
void orch_tonnetz_get_metrics(const orch_tonnetz_state_t *s,uint8_t *distance,uint8_t *tension,uint8_t *movement)
{
    if(!s) return;
    if(distance) *distance=s->tonnetz_distance;
    if(tension) *tension=s->harmonic_tension;
    if(movement) *movement=s->voice_movement;
}
