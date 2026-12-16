/* SPDX-License-Identifier: GPL-3.0-only */
/* Host tests for timestamped realtime scheduling; no hardware required. */
#include <stdint.h>
#include <stdio.h>
#define RING_PUBLISH() __asm__ volatile("" ::: "memory")
#include "../firmware/src/ble_clock.h"

static int check(const char *name, int ok)
{
    printf("%-58s %s\n", name, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

int main(void)
{
    ble_clock_t c, sources[3];
    ble_clock_due_t due[8], merged[8];
    uint32_t n, bad = 0u;

    ble_clock_init(&c);
    bad += (uint32_t)check("millisecond conversion uses sample-rate domain",
        ble_clock_ms_to_sample(1000u, 44100u) == 44100u);

    /* 32-bit millisecond wrap is represented in the modular sample domain. */
    bad += (uint32_t)check("enqueue event before sample-counter wrap",
        ble_clock_push(&c, 0xF8u, 97391549u, 44100u));
    n = ble_clock_collect(&c, ble_clock_ms_to_sample(97391548u, 44100u), 64u, due, 8u);
    bad += (uint32_t)check("sample-counter wrap keeps event at the correct offset",
        n == 1u && due[0].status == 0xF8u && due[0].offset == 44u && !due[0].late);

    ble_clock_init(&c);
    bad += (uint32_t)check("queue accepts Start, Clock and Stop",
        ble_clock_push(&c, 0xFAu, 100u, 44100u) &&
        ble_clock_push(&c, 0xF8u, 101u, 44100u) &&
        ble_clock_push(&c, 0xFCu, 102u, 44100u));
    n = ble_clock_collect(&c, ble_clock_ms_to_sample(100u, 44100u), 128u, due, 8u);
    bad += (uint32_t)check("events retain FIFO order and sample offsets",
        n == 3u && due[0].status == 0xFAu && due[0].offset == 0u &&
        due[1].status == 0xF8u && due[1].offset == 44u &&
        due[2].status == 0xFCu && due[2].offset == 88u);

    ble_clock_init(&c);
    bad += (uint32_t)check("shared scheduler accepts distinct USB and BLE sources",
        ble_clock_push_sample_source(&c, 1u, 0xF8u, 5000u) &&
        ble_clock_push_sample_source(&c, 3u, 0xFAu, 5017u));
    n = ble_clock_collect(&c, 5000u, 32u, due, 8u);
    bad += (uint32_t)check("shared scheduler preserves source IDs and event offsets",
        n == 2u && due[0].source == 1u && due[0].status == 0xF8u &&
        due[1].source == 3u && due[1].status == 0xFAu &&
        due[1].offset == 17u);

    for (uint32_t s = 0; s < 3u; ++s)
        ble_clock_init(&sources[s]);
    for (uint32_t i = 0; i < 4u; ++i) {
        ble_clock_push_sample_source(&sources[0], 1u, 0xF8u, 5000u + i * 3u);
        ble_clock_push_sample_source(&sources[1], 2u, 0xF8u, 5001u + i * 3u);
        ble_clock_push_sample_source(&sources[2], 3u, 0xF8u, 5002u + i * 3u);
    }
    n = ble_clock_collect_merge(sources, 3u, 5000u, 32u, merged, 8u);
    bad += (uint32_t)check("multi-source merge returns earliest eight events in timestamp order",
        n == 8u && merged[0].offset == 0u && merged[0].source == 1u &&
        merged[1].offset == 1u && merged[1].source == 2u &&
        merged[2].offset == 2u && merged[2].source == 3u &&
        merged[7].offset == 7u && merged[7].source == 2u &&
        merged[0].sample == 5000u && merged[7].sample == 5007u);
    n = ble_clock_collect_merge(sources, 3u, 5000u, 32u, merged, 8u);
    bad += (uint32_t)check("multi-source merge retains the remaining four events without loss",
        n == 4u && merged[0].offset == 8u && merged[1].offset == 9u &&
        merged[2].offset == 10u && merged[3].offset == 11u &&
        merged[0].source == 3u && merged[3].source == 3u);

    ble_clock_init(&c);
    ble_clock_push(&c, 0xF8u, 200u, 44100u);
    ble_clock_push(&c, 0xFAu, 199u, 44100u); /* timestamp went backwards */
    n = ble_clock_collect(&c, ble_clock_ms_to_sample(200u, 44100u), 64u, due, 8u);
    bad += (uint32_t)check("out-of-order timestamp is clamped, not reordered",
        n == 2u && due[0].status == 0xF8u && due[1].status == 0xFAu &&
        due[1].offset == due[0].offset && c.reordered == 1u);

    ble_clock_init(&c);
    bad += (uint32_t)check("sample-domain enqueue accepts an audio-anchored event",
        ble_clock_push_sample(&c, 0xFAu, 1000u + 17u));
    n = ble_clock_collect(&c, 1000u, 32u, due, 8u);
    bad += (uint32_t)check("audio-anchored event retains its intra-block offset",
        n == 1u && due[0].status == 0xFAu && due[0].offset == 17u &&
        due[0].sample == 1017u && !due[0].late);

    ble_clock_init(&c);
    ble_clock_push(&c, 0xF8u, 300u, 44100u);
    n = ble_clock_collect(&c, ble_clock_ms_to_sample(301u, 44100u), 32u, due, 8u);
    bad += (uint32_t)check("late event is delivered at offset zero and counted",
        n == 1u && due[0].late && due[0].offset == 0u && c.late == 1u);

    ble_clock_init(&c);
    /* Use sample-domain enqueue: millisecond timestamps cannot represent an
       arbitrary 32-sample block boundary at 44.1 kHz. */
    ble_clock_push_sample(&c, 0xF8u, 4032u);
    n = ble_clock_collect(&c, 4000u, 32u, due, 8u);
    bad += (uint32_t)check("event exactly at block end stays queued",
        n == 0u && c.r != c.w);
    n = ble_clock_collect(&c, 4032u, 32u, due, 8u);
    bad += (uint32_t)check("future event is delivered at next block start",
        n == 1u && due[0].offset == 0u && !due[0].late);

    ble_clock_init(&c);
    for (uint32_t i = 0; i < BLE_CLOCK_Q; ++i)
        ble_clock_push(&c, 0xF8u, i, 44100u);
    bad += (uint32_t)check("bounded queue reports overflow without overwriting unread events",
        !ble_clock_push(&c, 0xF8u, BLE_CLOCK_Q, 44100u) && c.dropped == 1u);

    ble_clock_init(&c);
    ble_clock_push(&c, 0xF8u, 500u, 44100u);
    ble_clock_push(&c, 0xF8u, 501u, 44100u);
    n = ble_clock_collect(&c, ble_clock_ms_to_sample(502u, 44100u), 32u, due, 8u);
    bad += (uint32_t)check("diagnostics count accepted, late and maximum lateness",
        n == 2u && c.accepted == 2u && c.late == 2u &&
        c.max_late_samples == 88u);

    ble_clock_init(&c);
    for (uint32_t i = 0; i < 5u; ++i)
        ble_clock_push(&c, 0xF8u, 600u + i, 44100u);
    bad += (uint32_t)check("queue high-water mark tracks peak occupancy",
        c.high_water == 5u);
    bad += (uint32_t)check("clock-loss detector stays active within timeout",
        !ble_clock_lost(&c, ble_clock_ms_to_sample(604u, 44100u), 22050u));
    bad += (uint32_t)check("clock-loss detector reports silence after timeout",
        ble_clock_lost(&c, c.last_sample + 22050u, 22050u));

    printf("%s\n", bad ? "BLE CLOCK TEST FAILED" : "BLE clock tests passed");
    return (int)bad;
}
