/* SPDX-License-Identifier: GPL-3.0-only
 * Timestamped MIDI realtime event scheduler.
 *
 * The producer may run in a transport/adapter context; the consumer runs at
 * the audio-block boundary. No allocation, locks, or unbounded work.
 *
 * Timestamps are local monotonic milliseconds (after transport-clock mapping).
 * The caller supplies the sample rate and absolute audio sample position.
 * This module schedules events; it deliberately does not implement ARP policy.
 */
#ifndef HAWK_CHUA_BLE_CLOCK_H
#define HAWK_CHUA_BLE_CLOCK_H

#include <stdint.h>

#ifndef RING_PUBLISH
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#endif

#define BLE_CLOCK_Q 32u
#define BLE_CLOCK_MAX_BLOCK_EVENTS 8u

typedef struct {
    uint8_t status;
    uint8_t source;
    uint8_t late;
    uint16_t reserved;
    uint32_t sample;
} ble_clock_event_t;

typedef struct {
    ble_clock_event_t q[BLE_CLOCK_Q];
    volatile uint32_t w, r;
    uint32_t last_sample;
    uint32_t last_clock_sample;
    uint8_t have_last;
    uint8_t have_clock;
    uint32_t dropped;
    uint32_t late;
    uint32_t reordered;
    uint32_t accepted;
    uint32_t max_late_samples;
    uint32_t high_water;
} ble_clock_t;

typedef struct {
    uint8_t status;
    uint8_t source;
    uint8_t late;
    uint16_t offset;
    uint32_t sample;
} ble_clock_due_t;

static inline void ble_clock_init(ble_clock_t *c)
{
    uint32_t i;
    c->w = c->r = 0u;
    c->last_sample = 0u;
    c->last_clock_sample = 0u;
    c->have_last = 0u;
    c->have_clock = 0u;
    c->dropped = c->late = c->reordered = 0u;
    c->accepted = c->max_late_samples = c->high_water = 0u;
    for (i = 0; i < BLE_CLOCK_Q; ++i) {
        c->q[i].status = 0u;
        c->q[i].source = 0u;
        c->q[i].late = 0u;
        c->q[i].reserved = 0u;
        c->q[i].sample = 0u;
    }
}

/* Convert local milliseconds to the caller's sample domain. Unsigned wrap is
   intentional; all comparisons below use signed modular differences. */
static inline uint32_t ble_clock_ms_to_sample(uint32_t ms, uint32_t rate)
{
    return (uint32_t)(((uint64_t)ms * rate) / 1000u);
}

/* Single producer. Out-of-order timestamps are clamped to the last accepted
   event, preserving FIFO order rather than reordering realtime messages. */
static inline int ble_clock_push_sample_source(ble_clock_t *c, uint8_t source, uint8_t status, uint32_t sample)
{
    uint32_t w = c->w;
    if (w - c->r >= BLE_CLOCK_Q) {
        c->dropped++;
        return 0;
    }
    if (c->have_last && (int32_t)(sample - c->last_sample) < 0) {
        sample = c->last_sample;
        c->reordered++;
    }
    c->q[w % BLE_CLOCK_Q].status = status;
    c->q[w % BLE_CLOCK_Q].source = source;
    c->q[w % BLE_CLOCK_Q].sample = sample;
    c->q[w % BLE_CLOCK_Q].late = 0u;
    c->q[w % BLE_CLOCK_Q].reserved = 0u;
    c->last_sample = sample;
    c->have_last = 1u;
    if (status == 0xF8u) {
        c->last_clock_sample = sample;
        c->have_clock = 1u;
    }
    c->accepted++;
    RING_PUBLISH();
    c->w = w + 1u;
    {
        uint32_t depth = (w + 1u) - c->r;
        if (depth > c->high_water)
            c->high_water = depth;
    }
    return 1;
}

static inline int ble_clock_push_sample(ble_clock_t *c, uint8_t status, uint32_t sample)
{
    return ble_clock_push_sample_source(c, 0u, status, sample);
}

static inline int ble_clock_push(ble_clock_t *c, uint8_t status, uint32_t ms, uint32_t rate)
{
    return ble_clock_push_sample(c, status, ble_clock_ms_to_sample(ms, rate));
}

/* Peek at the next event without consuming it. This lets several
   per-source SPSC queues be merged without losing events beyond capacity. */
static inline int ble_clock_peek_due(ble_clock_t *c, uint32_t block_start,
                                     uint32_t frames, ble_clock_due_t *out)
{
    ble_clock_event_t *e;
    int32_t rel;
    RING_PUBLISH();
    if (c->r == c->w)
        return 0;
    e = &c->q[c->r % BLE_CLOCK_Q];
    rel = (int32_t)(e->sample - block_start);
    if (rel >= (int32_t)frames)
        return 0;
    out->status = e->status;
    out->source = e->source;
    out->late = (uint8_t)(rel < 0);
    out->offset = (uint16_t)(rel < 0 ? 0 : rel);
    out->sample = e->sample;
    return 1;
}

/* Consume the head previously returned by ble_clock_peek_due(). */
static inline void ble_clock_pop_due(ble_clock_t *c, uint32_t block_start)
{
    ble_clock_event_t *e = &c->q[c->r % BLE_CLOCK_Q];
    int32_t rel = (int32_t)(e->sample - block_start);
    if (rel < 0) {
        uint32_t age = (uint32_t)(-(int64_t)rel);
        c->late++;
        if (age > c->max_late_samples)
            c->max_late_samples = age;
    }
    c->r++;
}

/* Merge up to three independent source queues by sample offset. Equal-offset
   events use queue order as a deterministic tie-break. Events not returned
   because capacity was reached remain queued for the next audio block. */
#define BLE_CLOCK_MAX_SOURCES 3u
static inline uint32_t ble_clock_collect_merge(ble_clock_t *queues,
                                               uint32_t queue_count,
                                               uint32_t block_start,
                                               uint32_t frames,
                                               ble_clock_due_t *out,
                                               uint32_t capacity)
{
    ble_clock_due_t head[BLE_CLOCK_MAX_SOURCES];
    uint32_t n = 0u, i;
    if (queue_count > BLE_CLOCK_MAX_SOURCES)
        queue_count = BLE_CLOCK_MAX_SOURCES;
    if (capacity > BLE_CLOCK_MAX_BLOCK_EVENTS)
        capacity = BLE_CLOCK_MAX_BLOCK_EVENTS;
    while (n < capacity) {
        uint32_t best = BLE_CLOCK_MAX_SOURCES;
        for (i = 0; i < queue_count; i++)
            if (ble_clock_peek_due(&queues[i], block_start, frames, &head[i]) &&
                (best == BLE_CLOCK_MAX_SOURCES || head[i].offset < head[best].offset))
                best = i;
        if (best == BLE_CLOCK_MAX_SOURCES)
            break;
        out[n++] = head[best];
        ble_clock_pop_due(&queues[best], block_start);
    }
    return n;
}

/* Single-source convenience wrapper. Events at block_end belong to the next
   block; late events are clamped to offset zero. */
static inline uint32_t ble_clock_collect(ble_clock_t *c, uint32_t block_start,
                                         uint32_t frames, ble_clock_due_t *out,
                                         uint32_t capacity)
{
    return ble_clock_collect_merge(c, 1u, block_start, frames, out, capacity);
}

/* Diagnostic only: this never changes clock mode or starts an internal clock. */
static inline int ble_clock_lost(const ble_clock_t *c, uint32_t now_sample,
                                 uint32_t timeout_samples)
{
    return !c->have_clock ||
           (uint32_t)(now_sample - c->last_clock_sample) >= timeout_samples;
}

#endif
