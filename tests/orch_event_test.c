/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "orch_event.h"
static orch_event_t make_event(uint32_t f,uint8_t t,uint32_t id)
{
    orch_event_t e; memset(&e,0,sizeof e); e.target_frame=f; e.musical_tick=f*4u;
    e.source_event_id=id; e.note_id=(uint16_t)id; e.type=t;
    e.source=ORCH_EVENT_SOURCE_MIDI; e.pitch=60u; e.velocity=100u;
    e.part=2u; e.section=1u; e.player=3u; return e;
}
int main(void)
{
    orch_event_queue_t q; orch_event_t in,out; unsigned i;
    orch_event_queue_init(&q);
    in=make_event(100u,ORCH_EVENT_NOTE_ON,11u); assert(orch_event_queue_push(&q,&in));
    in=make_event(100u,ORCH_EVENT_NOTE_OFF,12u); assert(orch_event_queue_push(&q,&in));
    assert(!orch_event_queue_pop_due(&q,99u,&out));
    assert(orch_event_queue_pop_due(&q,100u,&out));
    assert(out.type==ORCH_EVENT_NOTE_ON && out.source_event_id==11u);
    assert(out.part==2u && out.section==1u && out.player==3u);
    assert(orch_event_queue_pop_due(&q,100u,&out));
    assert(out.type==ORCH_EVENT_NOTE_OFF && out.source_event_id==12u);
    assert(!orch_event_queue_pop_due(&q,100u,&out));
    orch_event_queue_init(&q);
    in=make_event(0xfffffff0u,ORCH_EVENT_NOTE_ON,21u); assert(orch_event_queue_push(&q,&in));
    in=make_event(4u,ORCH_EVENT_NOTE_OFF,22u); assert(orch_event_queue_push(&q,&in));
    assert(orch_event_queue_pop_due(&q,0xfffffff5u,&out) && out.source_event_id==21u);
    assert(!orch_event_queue_pop_due(&q,3u,&out));
    assert(orch_event_queue_pop_due(&q,4u,&out) && out.source_event_id==22u);
    orch_event_queue_init(&q);
    in=make_event(200u,ORCH_EVENT_NOTE_ON,31u); assert(orch_event_queue_push(&q,&in));
    in=make_event(199u,ORCH_EVENT_NOTE_OFF,32u); assert(orch_event_queue_push(&q,&in));
    assert(q.rejected_order_count==0u);
    assert(orch_event_queue_pop_due(&q,199u,&out) && out.source_event_id==32u);
    assert(orch_event_queue_pop_due(&q,200u,&out) && out.source_event_id==31u);
    orch_event_queue_init(&q);
    in=make_event(100u,ORCH_EVENT_NOTE_ON,77u); assert(orch_event_queue_push(&q,&in));
    in=make_event(0u,ORCH_EVENT_ALL_OFF,78u); assert(orch_event_queue_push(&q,&in));
    in=make_event(1u,ORCH_EVENT_NOTE_ON,79u); assert(!orch_event_queue_push(&q,&in));
    assert(orch_event_queue_pop_due(&q,0u,&out) && out.type==ORCH_EVENT_ALL_OFF);
    assert(!orch_event_queue_pop_due(&q,100u,&out));
    orch_event_queue_init(&q);
    for(i=0u;i<ORCH_EVENT_QUEUE_CAPACITY;i++) {
        in=make_event(300u+i,ORCH_EVENT_NOTE_ON,40u+i); assert(orch_event_queue_push(&q,&in));
    }
    in=make_event(500u,ORCH_EVENT_NOTE_ON,99u); assert(!orch_event_queue_push(&q,&in));
    in=make_event(500u,ORCH_EVENT_NOTE_OFF,100u); assert(orch_event_queue_push(&q,&in));
    assert(orch_event_queue_pop_due(&q,500u,&out));
    assert(out.type==ORCH_EVENT_ALL_OFF && out.priority==255u);
    assert(q.overflow_count==2u);
    puts("ORCH event model: ordering, timing, wrap, identity, overflow safety: ok");
    return 0;
}
