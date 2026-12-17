/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_EVENT_H
#define ORCH_EVENT_H
#include <stdint.h>
static inline void orch_event_zero(void *ptr,uint32_t bytes)
{
    uint8_t *p=(uint8_t *)ptr;
    while(bytes--) *p++=0u;
}
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_EVENT_QUEUE_CAPACITY 128u
#define ORCH_EVENT_QUEUE_MASK (ORCH_EVENT_QUEUE_CAPACITY - 1u)
typedef enum { ORCH_EVENT_NOTE_ON=1, ORCH_EVENT_NOTE_OFF, ORCH_EVENT_CONTROL, ORCH_EVENT_ARTICULATION, ORCH_EVENT_ALL_OFF } orch_event_type_t;
typedef enum { ORCH_EVENT_SOURCE_LIVE=0, ORCH_EVENT_SOURCE_MIDI, ORCH_EVENT_SOURCE_TONNETZ, ORCH_EVENT_SOURCE_USER_SEQUENCE, ORCH_EVENT_SOURCE_EXTERNAL_SEQUENCE, ORCH_EVENT_SOURCE_ARP, ORCH_EVENT_SOURCE_SEQ, ORCH_EVENT_SOURCE_PERFORMANCE } orch_event_source_t;
typedef struct {
    uint32_t target_frame;
    uint32_t musical_tick;
    uint32_t duration_frames;
    uint32_t duration_ticks;
    uint32_t source_event_id;
    uint32_t parent_event_id;
    uint16_t note_id;
    uint16_t controller;
    int16_t value;
    uint8_t type, source, pitch, velocity, channel, part, section, player, articulation, priority;
} orch_event_t;
typedef struct {
    orch_event_t event;
    uint32_t order;
} orch_event_queue_entry_t;
typedef struct {
    orch_event_queue_entry_t heap[ORCH_EVENT_QUEUE_CAPACITY];
    uint32_t next_order;
    uint32_t overflow_count, rejected_order_count;
    uint16_t count;
    uint8_t all_off_pending;
} orch_event_queue_t;
void orch_event_queue_init(orch_event_queue_t *queue);
/* Fixed min-heap. All producer calls are serialized on the FM1 audio core; out-of-order
   target frames are accepted and sorted. This is not a cross-core lock-free queue. */
int orch_event_queue_push(orch_event_queue_t *queue, const orch_event_t *event);
int orch_event_queue_pop_due(orch_event_queue_t *queue, uint32_t now_frame, orch_event_t *event);
#ifdef __cplusplus
}
#endif
#endif
