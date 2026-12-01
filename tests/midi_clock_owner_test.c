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
    return (int)bad;
}
