/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "orch_tonnetz.h"
int main(void)
{
    orch_tonnetz_config_t c;
    orch_tonnetz_state_t s;
    orch_event_t e[ORCH_TONNETZ_LANES];
    uint8_t n,i,d,t,m;
    orch_tonnetz_config_init(&c);
    c.root_pc=0u; c.minor=0u; c.step_count=3u;
    c.steps[0].transform=ORCH_TONNETZ_HOLD;
    c.steps[1].transform=ORCH_TONNETZ_L;
    c.steps[2].transform=ORCH_TONNETZ_R;
    for(i=0u;i<3u;i++) { c.steps[i].velocity=100u; c.steps[i].gate=80u; }
    orch_tonnetz_init(&s,&c);
    n=orch_tonnetz_next_step(&s,&c,1000u,0u,1000u,24u,e,ORCH_TONNETZ_LANES);
    assert(n==4u && s.root_pc==0u && s.minor==0u);
    for(i=0u;i<n;i++) {
        assert(e[i].type==ORCH_EVENT_NOTE_ON);
        assert(e[i].source==ORCH_EVENT_SOURCE_TONNETZ);
        assert(e[i].duration_frames==800u && e[i].duration_ticks==19u);
        assert(e[i].note_id>=0x4000u && e[i].note_id<0x8000u);
        assert(e[i].source_event_id>=0x10000000u);
        if(i) assert(e[i-1u].pitch<e[i].pitch);
    }
    n=orch_tonnetz_next_step(&s,&c,2000u,24u,1000u,24u,e,ORCH_TONNETZ_LANES);
    assert(n==4u && s.root_pc==4u && s.minor==1u);
    orch_tonnetz_get_metrics(&s,&d,&t,&m);
    assert(d==4u && t==72u);
    n=orch_tonnetz_next_step(&s,&c,3000u,48u,1000u,24u,e,ORCH_TONNETZ_LANES);
    assert(n==4u && s.root_pc==7u && s.minor==0u);
    c.lane_mask=0x05u;
    n=orch_tonnetz_next_step(&s,&c,4000u,72u,1000u,24u,e,ORCH_TONNETZ_LANES);
    assert(n==2u);
    assert(e[0].part==0u && e[1].part==2u);
    puts("ORCH Tonnetz: P/L/R harmony, deterministic voicing, lane routing, metrics: ok");
    return 0;
}
