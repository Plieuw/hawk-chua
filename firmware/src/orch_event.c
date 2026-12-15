/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_event.h"
#if defined(__GNUC__) || defined(__clang__)
/* Match the FM1 core's RING_PUBLISH contract: compiler ordering on its single core. */
#define ORCH_BARRIER() __asm__ volatile("" ::: "memory")
#else
#define ORCH_BARRIER() do { } while (0)
#endif
#define ORCH_SET_ALL_OFF(q) ((q)->all_off_pending = 1u)
#define ORCH_TAKE_ALL_OFF(q) ((q)->all_off_pending ? ((q)->all_off_pending = 0u, 1u) : 0u)
static int frame_due(uint32_t now, uint32_t target) { return (int32_t)(now-target) >= 0; }
void orch_event_queue_init(orch_event_queue_t *q)
{
    if (!q) return;
    q->write_index=0u; q->read_index=0u; q->all_off_pending=0u;
    q->overflow_count=0u; q->rejected_order_count=0u;
    q->last_target_frame=0u; q->has_last_target=0u;
}
int orch_event_queue_push(orch_event_queue_t *q, const orch_event_t *e)
{
    uint8_t w, next, r;
    if (!q || !e || e->type<ORCH_EVENT_NOTE_ON || e->type>ORCH_EVENT_ALL_OFF) return 0;
    if (q->has_last_target && (int32_t)(e->target_frame-q->last_target_frame)<0) {
        q->rejected_order_count++; return 0;
    }
    w=q->write_index; next=(uint8_t)((w+1u)&ORCH_EVENT_QUEUE_MASK);
    ORCH_BARRIER(); r=q->read_index;
    if (next==r) {
        q->overflow_count++;
        if (e->type==ORCH_EVENT_NOTE_OFF || e->type==ORCH_EVENT_ALL_OFF) {
            ORCH_SET_ALL_OFF(q); ORCH_BARRIER(); return 1;
        }
        return 0;
    }
    q->events[w]=*e; q->last_target_frame=e->target_frame; q->has_last_target=1u;
    ORCH_BARRIER(); q->write_index=next; return 1;
}
int orch_event_queue_pop_due(orch_event_queue_t *q, uint32_t now, orch_event_t *e)
{
    uint8_t r,w;
    if (!q || !e) return 0;
    if (ORCH_TAKE_ALL_OFF(q)) {
        /* A fail-safe release invalidates queued attacks as well as current voices. */
        q->read_index=q->write_index;
        ORCH_BARRIER();
        e->target_frame=now; e->musical_tick=0u; e->duration_frames=0u; e->duration_ticks=0u;
        e->source_event_id=0u; e->parent_event_id=0u; e->note_id=0u; e->controller=0u; e->value=0;
        e->type=ORCH_EVENT_ALL_OFF; e->source=ORCH_EVENT_SOURCE_PERFORMANCE;
        e->pitch=0u; e->velocity=0u; e->channel=0u; e->part=0u;
        e->section=0u; e->player=0u; e->articulation=0u; e->priority=255u;
        return 1;
    }
    r=q->read_index; ORCH_BARRIER(); w=q->write_index;
    if (r==w || !frame_due(now,q->events[r].target_frame)) return 0;
    *e=q->events[r]; ORCH_BARRIER();
    q->read_index=(uint8_t)((r+1u)&ORCH_EVENT_QUEUE_MASK); return 1;
}
