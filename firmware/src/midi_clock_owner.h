/* SPDX-License-Identifier: GPL-3.0-only
 * Source ownership for external MIDI clock arbitration.
 *
 * Call only from the audio/control consumer context. This helper does not
 * route events or change ARP mode; it decides which transport may own clock.
 */
#ifndef HAWK_CHUA_MIDI_CLOCK_OWNER_H
#define HAWK_CHUA_MIDI_CLOCK_OWNER_H

#include <stdint.h>

enum {
    MIDI_CLOCK_NONE = 0u,
    MIDI_CLOCK_USB  = 1u,
    MIDI_CLOCK_TRS  = 2u,
    MIDI_CLOCK_BLE  = 3u
};

typedef struct {
    uint32_t last_sample;
    uint8_t source;
    uint8_t have_pulse;
} midi_clock_owner_t;

static inline void midi_clock_owner_init(midi_clock_owner_t *o)
{
    o->last_sample = 0u;
    o->source = MIDI_CLOCK_NONE;
    o->have_pulse = 0u;
}

/* A source acquires ownership on its first F8. Other sources are ignored
   until the owner is silent for timeout_samples. Modular sample arithmetic
   assumes comparisons are made within half the 32-bit sample-counter range. */
static inline int midi_clock_owner_accept(midi_clock_owner_t *o, uint8_t source,
                                          uint32_t sample, uint32_t timeout_samples)
{
    if (source < MIDI_CLOCK_USB || source > MIDI_CLOCK_BLE)
        return 0;
    if (!o->have_pulse) {
        o->source = source;
        o->last_sample = sample;
        o->have_pulse = 1u;
        return 1;
    }
    {
        int32_t age = (int32_t)(sample - o->last_sample);
        if (age < 0)
            return 0; /* A late pulse cannot steal ownership or move time back. */
        if ((uint32_t)age >= timeout_samples) {
            o->source = source;
            o->last_sample = sample;
            return 1;
        }
    }
    if (o->source != source)
        return 0;
    o->last_sample = sample;
    return 1;
}

/* Disconnecting a non-owner must never release the active clock source. */
static inline void midi_clock_owner_release(midi_clock_owner_t *o, uint8_t source)
{
    if (o->have_pulse && o->source == source) {
        o->source = MIDI_CLOCK_NONE;
        o->have_pulse = 0u;
    }
}

/* Apply source ownership to the complete realtime stream. Start/Continue may
   precede the first clock pulse; Stop is accepted only from an established
   owner. Clock pulses alone acquire or refresh ownership. */
static inline int midi_clock_event_accept(midi_clock_owner_t *o, uint8_t source,
                                          uint8_t status, uint32_t sample,
                                          uint32_t timeout_samples)
{
    if (status == 0xF8u)
        return midi_clock_owner_accept(o, source, sample, timeout_samples);
    if (status == 0xFAu || status == 0xFBu)
        return !o->have_pulse || o->source == source;
    if (status == 0xFCu)
        return o->have_pulse && o->source == source;
    return 0;
}

#endif
