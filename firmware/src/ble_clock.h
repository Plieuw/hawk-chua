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

/* Single consumer at an audio-block boundary. block_start is the absolute
   first sample in this block. Events at block_end belong to the next block.
   A bounded number are returned; late events are clamped to offset zero. */
static inline uint32_t ble_clock_collect(ble_clock_t *c, uint32_t block_start,
                                         uint32_t frames, ble_clock_due_t *out,
                                         uint32_t capacity)
{
    uint32_t n = 0u;
    if (capacity > BLE_CLOCK_MAX_BLOCK_EVENTS)
        capacity = BLE_CLOCK_MAX_BLOCK_EVENTS;
    /* Acquire the producer's published slot contents before reading them. */
    RING_PUBLISH();
    while (c->r != c->w && n < capacity) {
        ble_clock_event_t *e = &c->q[c->r % BLE_CLOCK_Q];
        int32_t rel = (int32_t)(e->sample - block_start);
        if (rel >= (int32_t)frames)
            break;
        out[n].status = e->status;
        out[n].source = e->source;
        out[n].late = (uint8_t)(rel < 0);
        out[n].offset = (uint16_t)(rel < 0 ? 0 : rel);
        if (rel < 0) {
            uint32_t age = (uint32_t)(-(int64_t)rel);
            c->late++;
            if (age > c->max_late_samples)
                c->max_late_samples = age;
        }
        n++;
        c->r++;
    }
    return n;
}

/* Diagnostic only: this never changes clock mode or starts an internal clock. */
static inline int ble_clock_lost(const ble_clock_t *c, uint32_t now_sample,
                                 uint32_t timeout_samples)
{
    return !c->have_clock ||
           (uint32_t)(now_sample - c->last_clock_sample) >= timeout_samples;
}

#endif
