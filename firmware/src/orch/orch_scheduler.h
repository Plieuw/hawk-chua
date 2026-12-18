/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_SCHEDULER_H
#define ORCH_SCHEDULER_H
#include <stdint.h>
#include "orch_engine.h"
#include "orch_performance.h"
#include "orch_event.h"
#define ORCH_SCHEDULER_CAPACITY 64u
typedef struct {
    orch_event_t events[ORCH_SCHEDULER_CAPACITY];
    uint8_t count;
    uint32_t dropped_batches;
    uint32_t dispatched_events;
} orch_scheduler_t;
void orch_scheduler_init(orch_scheduler_t *scheduler);
/* Atomic batch insert: either every event and generated NOTE_OFF fits, or none do. */
int orch_scheduler_enqueue(orch_scheduler_t *scheduler,
                           const orch_event_t *events, uint8_t count);
/* Dispatch at most max_events due events. Call from the bounded control/audio-block boundary. */
uint8_t orch_scheduler_dispatch(orch_scheduler_t *scheduler,
                                orch_engine_t *engine, uint32_t frame,
                                uint8_t max_events);
/* Orchestral dispatch adds per-part divisi/player allocation at event time. */
uint8_t orch_scheduler_dispatch_performance(orch_scheduler_t *scheduler,
                                            orch_engine_t *engine,
                                            orch_performance_t *performance,
                                            uint32_t frame,
                                            uint8_t max_events);
uint8_t orch_scheduler_pending(const orch_scheduler_t *scheduler);
#endif
