/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_scheduler.h"
#include "orch_string.h"

static uint8_t is_note_off_in_batch(const orch_event_t *events, uint8_t count,
                                    uint32_t note_id)
{
    uint8_t i;
    for (i = 0u; i < count; ++i)
        if (events[i].type == ORCH_EVENT_NOTE_OFF &&
            events[i].note_id == note_id) return 1u;
    return 0u;
}

static uint8_t event_before(const orch_event_t *a, const orch_event_t *b)
{
    if (a->target_frame != b->target_frame)
        return (int32_t)(a->target_frame - b->target_frame) < 0;
    /* Release old ownership before starting a note at the same sample. */
    if (a->type != b->type)
        return a->type == ORCH_EVENT_NOTE_OFF;
    return 0u;
}

void orch_scheduler_init(orch_scheduler_t *s)
{
    if (s) memset(s, 0, sizeof(*s));
}

int orch_scheduler_enqueue(orch_scheduler_t *s,
                           const orch_event_t *events, uint8_t count)
{
    uint8_t i, needed = count;
    if (!s || (!events && count)) return 0;
    for (i = 0u; i < count; ++i) {
        if (events[i].type != ORCH_EVENT_NOTE_ON &&
            events[i].type != ORCH_EVENT_NOTE_OFF) return 0;
        if (events[i].type == ORCH_EVENT_NOTE_ON &&
            events[i].duration_frames &&
            !is_note_off_in_batch(events, count, events[i].note_id)) {
            if (needed == 255u) return 0;
            ++needed;
        }
    }
    if ((uint16_t)s->count + needed > ORCH_SCHEDULER_CAPACITY) {
        ++s->dropped_batches;
        return 0;
    }
    for (i = 0u; i < count; ++i) {
        orch_event_t e = events[i];
        uint8_t j;
        if (e.type == ORCH_EVENT_NOTE_ON && e.duration_frames &&
            !is_note_off_in_batch(events, count, e.note_id)) {
            orch_event_t off = e;
            off.type = ORCH_EVENT_NOTE_OFF;
            off.target_frame = e.target_frame + e.duration_frames;
            off.duration_frames = 0u;
            off.duration_ticks = 0u;
            /* Insert generated release immediately; ordering is sorted below. */
            s->events[s->count++] = off;
        }
        s->events[s->count++] = e;
        /* Stable insertion sort of the newly appended item. */
        j = (uint8_t)(s->count - 1u);
        while (j > 0u && event_before(&s->events[j], &s->events[j - 1u])) {
            orch_event_t tmp = s->events[j];
            s->events[j] = s->events[j - 1u];
            s->events[j - 1u] = tmp;
            --j;
        }
    }
    /* Explicit paired note-offs may have been inserted before their NOTE_ON;
       equal-frame ordering is intentional, later-frame ordering is preserved. */
    return 1;
}

static uint8_t scheduler_dispatch_internal(orch_scheduler_t *s,
                                            orch_engine_t *e,
                                            orch_performance_t *p,
                                            uint32_t frame,
                                            uint8_t max_events)
{
    uint8_t done = 0u;
    if (!s || !e) return 0u;
    while (s->count && done < max_events &&
           (int32_t)(frame - s->events[0].target_frame) >= 0) {
        orch_event_t event = s->events[0];
        uint8_t i, assigned = 1u;
        for (i = 1u; i < s->count; ++i) s->events[i - 1u] = s->events[i];
        --s->count;
        if (p) assigned = (uint8_t)orch_performance_assign_player_event(p, &event);
        if (assigned && event.part < ORCH_MAX_PARTS) {
            (void)orch_engine_set_part_section(e, event.part, event.section);
            if (event.type == ORCH_EVENT_NOTE_OFF) {
                orch_engine_note_off(e, event.note_id);
            } else {
                uint8_t family = e->part_family[event.part];
                int started;
                if (family >= ORCH_FAMILY_COUNT) family = ORCH_FAMILY_STRINGS;
                started = orch_engine_note_on_articulated(e, event.note_id, event.pitch,
                                                           event.velocity, event.part,
                                                           event.player,
                                                           (orch_family_t)family,
                                                           (orch_articulation_t)event.articulation);
                /* A rejected audio voice must not permanently occupy a player. */
                if (!started && p) {
                    orch_event_t release = event;
                    release.type = ORCH_EVENT_NOTE_OFF;
                    (void)orch_performance_assign_player_event(p, &release);
                }
            }
        }
        ++done;
        ++s->dispatched_events;
    }
    return done;
}

uint8_t orch_scheduler_dispatch(orch_scheduler_t *s, orch_engine_t *e,
                                uint32_t frame, uint8_t max_events)
{
    return scheduler_dispatch_internal(s, e, NULL, frame, max_events);
}

uint8_t orch_scheduler_dispatch_performance(orch_scheduler_t *s,
                                            orch_engine_t *e,
                                            orch_performance_t *p,
                                            uint32_t frame,
                                            uint8_t max_events)
{
    if (!p) return 0u;
    return scheduler_dispatch_internal(s, e, p, frame, max_events);
}

uint8_t orch_scheduler_pending(const orch_scheduler_t *s)
{
    return s ? s->count : 0u;
}
