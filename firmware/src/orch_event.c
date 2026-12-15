/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_event.h"
#include <string.h>
static int frame_before(uint32_t a,uint32_t b) { return (int32_t)(a-b)<0; }
static int entry_before(const orch_event_queue_entry_t *a,const orch_event_queue_entry_t *b)
{
    if(a->event.target_frame!=b->event.target_frame)
        return frame_before(a->event.target_frame,b->event.target_frame);
    return a->order<b->order;
}
static void swap_entry(orch_event_queue_entry_t *a,orch_event_queue_entry_t *b)
{
    orch_event_queue_entry_t t=*a; *a=*b; *b=t;
}
void orch_event_queue_init(orch_event_queue_t *q)
{
    if(!q) return;
    memset(q,0,sizeof(*q));
}
int orch_event_queue_push(orch_event_queue_t *q,const orch_event_t *e)
{
    uint16_t i,parent;
    if(!q||!e||e->type<ORCH_EVENT_NOTE_ON||e->type>ORCH_EVENT_ALL_OFF) return 0;
    if(e->type==ORCH_EVENT_ALL_OFF) {
        q->count=0u;
        q->all_off_pending=1u;
        return 1;
    }
    if(q->all_off_pending) return e->type==ORCH_EVENT_NOTE_OFF;
    if(q->count>=ORCH_EVENT_QUEUE_CAPACITY) {
        q->overflow_count++;
        if(e->type==ORCH_EVENT_NOTE_OFF||e->type==ORCH_EVENT_ALL_OFF) {
            q->all_off_pending=1u;
            return 1;
        }
        return 0;
    }
    i=q->count++;
    q->heap[i].event=*e;
    q->heap[i].order=q->next_order++;
    while(i) {
        parent=(uint16_t)((i-1u)/2u);
        if(!entry_before(&q->heap[i],&q->heap[parent])) break;
        swap_entry(&q->heap[i],&q->heap[parent]);
        i=parent;
    }
    return 1;
}
static void emit_all_off(orch_event_t *e,uint32_t now)
{
    memset(e,0,sizeof(*e));
    e->target_frame=now;
    e->type=ORCH_EVENT_ALL_OFF;
    e->source=ORCH_EVENT_SOURCE_PERFORMANCE;
    e->priority=255u;
}
int orch_event_queue_pop_due(orch_event_queue_t *q,uint32_t now,orch_event_t *e)
{
    uint16_t i,left,right,best;
    if(!q||!e) return 0;
    if(q->all_off_pending) {
        q->all_off_pending=0u;
        q->count=0u;
        emit_all_off(e,now);
        return 1;
    }
    if(!q->count||!((int32_t)(now-q->heap[0].event.target_frame)>=0)) return 0;
    *e=q->heap[0].event;
    q->count--;
    if(!q->count) return 1;
    q->heap[0]=q->heap[q->count];
    i=0u;
    for(;;) {
        left=(uint16_t)(i*2u+1u);
        right=(uint16_t)(left+1u);
        if(left>=q->count) break;
        best=left;
        if(right<q->count&&entry_before(&q->heap[right],&q->heap[left])) best=right;
        if(!entry_before(&q->heap[best],&q->heap[i])) break;
        swap_entry(&q->heap[best],&q->heap[i]);
        i=best;
    }
    return 1;
}
