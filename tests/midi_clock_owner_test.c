/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests for deterministic external MIDI clock source ownership. */
#include <stdint.h>
#include <stdio.h>
#include "../firmware/src/midi_clock_owner.h"

static int check(const char *name, int ok)
{
    printf("%-58s %s\n", name, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

int main(void)
{
    midi_clock_owner_t o;
    uint32_t bad = 0u;
    midi_clock_owner_init(&o);
    bad += (uint32_t)check("first USB clock pulse acquires ownership",
        midi_clock_owner_accept(&o, MIDI_CLOCK_USB, 100u, 22050u) &&
        o.source == MIDI_CLOCK_USB);
    bad += (uint32_t)check("same source continues to own the clock",
        midi_clock_owner_accept(&o, MIDI_CLOCK_USB, 200u, 22050u));
    bad += (uint32_t)check("TRS cannot steal a live USB clock",
        !midi_clock_owner_accept(&o, MIDI_CLOCK_TRS, 300u, 22050u) &&
        o.source == MIDI_CLOCK_USB);
    bad += (uint32_t)check("late BLE pulse cannot steal ownership or move time backwards",
        !midi_clock_owner_accept(&o, MIDI_CLOCK_BLE, 150u, 22050u) &&
        o.source == MIDI_CLOCK_USB && o.last_sample == 200u);
    midi_clock_owner_release(&o, MIDI_CLOCK_BLE);
    bad += (uint32_t)check("disconnecting a non-owner leaves ownership intact",
        o.have_pulse && o.source == MIDI_CLOCK_USB);
    bad += (uint32_t)check("BLE can acquire after owner timeout",
        midi_clock_owner_accept(&o, MIDI_CLOCK_BLE, 22750u, 22050u) &&
        o.source == MIDI_CLOCK_BLE);
    midi_clock_owner_release(&o, MIDI_CLOCK_USB);
    bad += (uint32_t)check("old owner's disconnect cannot release new owner",
        o.have_pulse && o.source == MIDI_CLOCK_BLE);
    midi_clock_owner_release(&o, MIDI_CLOCK_BLE);
    bad += (uint32_t)check("owner disconnect releases clock ownership",
        !o.have_pulse && o.source == MIDI_CLOCK_NONE);
    bad += (uint32_t)check("unknown source cannot acquire ownership",
        !midi_clock_owner_accept(&o, 9u, 30000u, 22050u));
    midi_clock_owner_init(&o);
    bad += (uint32_t)check("Start is accepted before the first clock pulse",
        midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFAu, 100u, 22050u));
    bad += (uint32_t)check("Continue is accepted before the first clock pulse",
        midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFBu, 101u, 22050u));
    bad += (uint32_t)check("Stop is ignored before a source owns the clock",
        !midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFCu, 102u, 22050u));
    bad += (uint32_t)check("first clock pulse establishes the transport owner",
        midi_clock_event_accept(&o, MIDI_CLOCK_USB, 0xF8u, 200u, 22050u));
    bad += (uint32_t)check("non-owner Start and Stop are rejected",
        !midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFAu, 201u, 22050u) &&
        !midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFCu, 201u, 22050u));
    bad += (uint32_t)check("owner Continue and Stop are accepted",
        midi_clock_event_accept(&o, MIDI_CLOCK_USB, 0xFBu, 202u, 22050u) &&
        midi_clock_event_accept(&o, MIDI_CLOCK_USB, 0xFCu, 203u, 22050u));
    bad += (uint32_t)check("transport messages do not refresh clock timeout",
        o.last_sample == 200u);
    bad += (uint32_t)check("Start alone cannot steal ownership after owner timeout",
        !midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFAu, 22250u, 22050u) &&
        o.source == MIDI_CLOCK_USB);
    bad += (uint32_t)check("new source acquires only when its own F8 arrives",
        midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xF8u, 22250u, 22050u) &&
        o.source == MIDI_CLOCK_BLE);
    bad += (uint32_t)check("new owner transport is accepted after its F8",
        midi_clock_event_accept(&o, MIDI_CLOCK_BLE, 0xFAu, 22251u, 22050u));
    return (int)bad;
}
