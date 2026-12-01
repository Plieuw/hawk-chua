/* SPDX-License-Identifier: GPL-3.0-only
 * BLE-MIDI application adapter for Hawk-Chua / standalone Felucca.
 *
 * The stack callbacks run from the BLE radio interrupt context. They only
 * copy fixed-size events into bounded single-producer/single-consumer rings.
 * TIMER5 routes channel events to Felucca's MIDI queue and realtime clock events
 * to a separate bounded sample-timeline queue.
 * This adapter is included in the stub and hardware compile checks; radio lifecycle is still deferred.
 */
#include "ble/ble.h"
#include "ble_clock.h"

#define BAQ 32u                    /* 32 MIDI events each way: bounded burst room within the FM-1 RAM budget */
#define BA_RX_PER_POLL 8u
#define BA_RELEASE_SCAN_PER_POLL 32u
#define BA_RELEASE_NOTES_PER_POLL 8u

typedef struct {
    uint32_t pkt;
    uint32_t when_ms;
} ble_app_event_t;

static ble_app_event_t ba_in[BAQ] BLE_POOL;
static volatile uint32_t bai_w, bai_r;
static ble_app_event_t ba_out[BAQ] BLE_POOL;
static volatile uint32_t bao_w, bao_r;
static volatile uint8_t ba_live;
static uint8_t ba_held[16][16] BLE_POOL;
static volatile uint32_t ba_rx_drop, ba_tx_drop;
static ble_clock_t ba_clock BLE_POOL;

static uint32_t ble_app_when(uint16_t ts)
{
    /* Map the sender's wrapping 13-bit millisecond clock onto fm1_ms.
       Keep the quickest observed offset to minimize transport jitter. */
    static uint32_t offset, sampled_at;
    static uint8_t have;
    uint32_t now = fm1_ms;
    uint32_t d = (now - (uint32_t)(ts & 8191u)) & 8191u;
    uint32_t late = (d - offset) & 8191u;
    if (!have || late > 4096u) {
        offset = d;
        sampled_at = now;
        have = 1;
        late = 0;
    } else if (now - sampled_at > 2000u) {
        offset = (offset + 1u) & 8191u;
        sampled_at = now;
        late = late ? late - 1u : 0u;
    }
    if (late > 50u)
        late = 50u;
    return now - late;
}

/* Stack -> firmware callbacks. All are bounded and allocation-free. */
BLE_API int ble_app_midi_peek(uint32_t *pkt, uint32_t *t_ms)
{
    if (bao_r == bao_w)
        return 0;
    *pkt = ba_out[bao_r % BAQ].pkt;
    *t_ms = ba_out[bao_r % BAQ].when_ms;
    return 1;
}

BLE_API void ble_app_midi_pop(void)
{
    if (bao_r != bao_w)
        bao_r++;
}

BLE_API void ble_app_midi_in(uint32_t pkt, uint16_t ts, uint16_t last_ts)
{
    uint32_t at;
    (void)last_ts;
    if (bai_w - bai_r >= BAQ) {
        ba_rx_drop++;
        return;
    }
    at = bai_w % BAQ;
    ba_in[at].pkt = pkt;
    ba_in[at].when_ms = ble_app_when(ts);
    RING_PUBLISH();
    bai_w++;
}

BLE_API void ble_app_state(void)
{
    ba_live = (uint8_t)(ble_midi_ready() != 0);
}

/* Audio ISR -> BLE stack. The radio interrupt is the sole consumer. */
static void ble_app_midi_out(uint32_t pkt, uint32_t ms)
{
    uint32_t at;
    if (!ba_live)
        return;
    if (bao_w - bao_r >= BAQ) {
        ba_tx_drop++;
        return;
    }
    at = bao_w % BAQ;
    ba_out[at].pkt = pkt;
    ba_out[at].when_ms = ms;
    RING_PUBLISH();
    bao_w++;
}

static uint32_t ble_app_clock_sample(uint32_t when_ms);

/* TIMER5 producer: route all transports' realtime messages into one
   timestamped queue. Source arbitration happens only in the audio ISR. */
static int ble_app_clock_enqueue(uint32_t pkt, uint32_t source, uint32_t when_ms)
{
    uint32_t status = (pkt >> 8) & 255u;
    if (status != 0xF8u && status != 0xFAu &&
        status != 0xFBu && status != 0xFCu)
        return 0;
    return ble_clock_push_sample_source(&ba_clock, (uint8_t)source,
                                        (uint8_t)status,
                                        ble_app_clock_sample(when_ms));
}

/* Audio ISR: collect timestamped realtime events for this exact block. */
static uint32_t ble_app_clock_collect(uint32_t block_start, uint32_t frames,
                                      ble_clock_due_t *out, uint32_t capacity)
{
    return ble_clock_collect(&ba_clock, block_start, frames, out, capacity);
}

static uint32_t ble_app_clock_sample(uint32_t when_ms)
{
    /* Anchor the adapter's local-ms timestamp to the current audio sample
       counter. Signed modular subtraction handles a timestamp a little late. */
    int32_t delta_ms = (int32_t)(when_ms - fm1_ms);
    int64_t delta_samples = (int64_t)delta_ms * FS / 1000;
    return audio_sample_clock + (uint32_t)delta_samples;
}

/* TIMER5: bounded transfer to source 3. Disconnect note releases are spread
   over multiple polls so one lost BLE link cannot monopolize an interrupt. */
static void ble_app_poll(void)
{
    static uint8_t was_live, release_pending;
    static uint16_t release_cursor;
    uint8_t live = ba_live;
    uint32_t budget = BA_RX_PER_POLL;

    while (bai_r != bai_w && budget--) {
        uint32_t at = bai_r % BAQ;
        uint32_t pkt = ba_in[at].pkt;
        uint32_t when_ms = ba_in[at].when_ms;
        uint32_t cin = pkt & 15u;
        uint32_t st = (pkt >> 8) & 255u;
        bai_r++;
        if (cin == 0xFu && (st == 0xF8u || st == 0xFAu || st == 0xFBu || st == 0xFCu)) {
            if (!ble_app_clock_enqueue(pkt, 3u, when_ms))
                ba_rx_drop++;
        } else if (cin >= 8u && cin <= 0xEu && (st >> 4) == cin) {
            uint32_t ch = st & 15u;
            uint32_t note = (pkt >> 16) & 127u;
            if (cin == 9u && ((pkt >> 24) & 127u))
                ba_held[ch][note >> 3] |= (uint8_t)(1u << (note & 7u));
            else if (cin == 8u || cin == 9u)
                ba_held[ch][note >> 3] &= (uint8_t)~(1u << (note & 7u));
            if (!midi_enqueue_at(pkt, 3u, when_ms))
                midi_in_overflow = 1;
        }
    }

    if (was_live && !live) {
        release_pending = 1u;
        release_cursor = 0u;
    }
    was_live = live;

    if (release_pending) {
        uint32_t scanned = 0, released = 0;
        while (release_cursor < 2048u &&
               scanned < BA_RELEASE_SCAN_PER_POLL &&
               released < BA_RELEASE_NOTES_PER_POLL) {
            uint32_t ch = release_cursor >> 7;
            uint32_t note = release_cursor & 127u;
            uint8_t mask = (uint8_t)(1u << (note & 7u));
            scanned++;
            release_cursor++;
            if (ba_held[ch][note >> 3] & mask) {
                uint32_t pkt = 8u | (0x80u | ch) << 8 | note << 16;
                ba_held[ch][note >> 3] &= (uint8_t)~mask;
                if (!midi_enqueue_at(pkt, 3u, fm1_ms))
                    midi_in_overflow = 1;
                released++;
            }
        }
        if (release_cursor >= 2048u)
            release_pending = 0u;
    }
}
