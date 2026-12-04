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
#include "ble/ble_util.h"
#include "ble_clock.h"
#define BLE_APP_LINKED 1                         /* (arp.c: the clock and SEQ's scale to the other FM-1) */
#if FELUCCA_BLE_RUNTIME
#include "../hal/fm1_power.h"
#include "ble/ble_scan.h"
static void ble_app_service(void);
#endif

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
static ble_clock_t ba_clock[BLE_CLOCK_MAX_SOURCES] BLE_POOL;

#if FELUCCA_BLE_RUNTIME
/* The radio stays initialized after first use, but every boot starts Off.
   These are the Felucca/FOMA fallback trims; the full vendor RF calibration
   routine is deliberately not run (its startup path is not hardware-safe). */
static struct ble_rf_trims ba_trims = {{0x0B, 0x0B}, {1, 7, 4, 7, 11, 1, 7}, {0}, {0}};
static uint8_t ba_addr[6];
static uint8_t ba_up, ba_on, ba_mode, ba_scan_pending;
static uint8_t ba_pw_was, ba_pw_moved;   /* (the supplies before: VDC14 << 4 | SYSVDD; the DC-DC moved)
                                         */
static int8_t ba_clk = 9;               /* the radio's start: 1 the supplies raised to M-VAVE's, 0 they were (9 not started) */
static uint32_t ba_adv_at, ba_aged;
#if BLE_CENTRAL
static struct ble_scan_tab ba_scan BLE_POOL;
static struct ble_peer ba_peer BLE_POOL; /* last peer selected by the user; RAM-only */
static uint8_t ba_peer_valid, ba_reconnect;
static uint32_t ba_reconnect_at;
#endif
/* ON (BLE_APP_AUTO): seen by phones and computers as a DEVICE most of the time, and every 2-3 s a HOST for 1.2 s,
 * looking for another FM-1 that is ON. Two that see each other link by themselves: the one with the lower address
 * connects, the other stays a DEVICE until it is found. Nothing to choose, on either. */
static uint8_t ba_auto, ba_auto_ph;      /* (the phase: 0 seen, 1 looking, 2 seen and waiting: the other connects) */
static uint32_t ba_auto_at, ba_auto_len;
#endif

void ble_app_init(void)
{
    uint32_t i;
    for (i = 0; i < BLE_CLOCK_MAX_SOURCES; i++)
        ble_clock_init(&ba_clock[i]);
    bai_w = bai_r = bao_w = bao_r = 0u;
    ba_live = 0u;
    ba_rx_drop = ba_tx_drop = 0u;
    ble_zero((uint8_t *)ba_held, sizeof ba_held);
#if FELUCCA_BLE_RUNTIME
    ba_up = ba_on = ba_mode = ba_scan_pending = 0u;
    ba_adv_at = ba_aged = 0u;
#if BLE_CENTRAL
    ble_zero((uint8_t *)&ba_peer, sizeof ba_peer);
    ba_peer_valid = ba_reconnect = 0u;
    ba_reconnect_at = 0u;
#endif
#endif
}

#define BA_PLAYOUT_MS 15u                        /* (a clock from Bluetooth: its sender's time + this; > an 11.25 ms
                                                  * interval and the polls, so every tick is early, none late) */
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
    return now - late + BA_PLAYOUT_MS;           /* (a clock played at its sender's time + a fixed wait: no jitter left,
                                                  * the same delay every tick; ble_clock.h holds it till then) */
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

static uint32_t ba_air_q8;                       /* SYNC: how long a clock waits here for the air, ms Q8 (averaged) */
BLE_API void ble_app_midi_pop(void)
{
    if (bao_r != bao_w) {
        uint32_t at = bao_r % BAQ, d = fm1_ms - ba_out[at].when_ms;
        if (((ba_out[at].pkt >> 8) & 255u) == 0xF8u && d < 100u)   /* (the radio takes it for an event: now) */
            ba_air_q8 = ba_air_q8 ? ba_air_q8 + (int32_t)((d << 8) - ba_air_q8) / 16 : d << 8;
        bao_r++;
    }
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

/* One SPSC clock queue per transport preserves each source's own timestamp order.
   All three producers run serially in TIMER5; the audio ISR merges the queues. */
static int ble_app_clock_enqueue(uint32_t pkt, uint32_t source, uint32_t when_ms)
{
    uint32_t status = (pkt >> 8) & 255u;
    if (status != 0xF8u && status != 0xFAu &&
        status != 0xFBu && status != 0xFCu)
        return 0;
    uint32_t slot;
    if (source == 1u) slot = 0u;          /* USB */
    else if (source == 2u) slot = 1u;     /* TRS */
    else if (source == 3u) slot = 2u;     /* BLE */
    else return 0;
    return ble_clock_push_sample_source(&ba_clock[slot], (uint8_t)source,
                                        (uint8_t)status,
                                        ble_app_clock_sample(when_ms));
}

/* Audio ISR: collect each source independently, then merge by sample offset.
   Equal-offset ties remain deterministic: USB, TRS, then BLE. */
static uint32_t ble_app_clock_collect(uint32_t block_start, uint32_t frames,
                                      ble_clock_due_t *out, uint32_t capacity)
{
    return ble_clock_collect_merge(ba_clock, BLE_CLOCK_MAX_SOURCES, block_start, frames, out, capacity);
}

static uint32_t ble_app_clock_sample(uint32_t when_ms)
{
    /* Anchor the adapter's local-ms timestamp to the current audio sample
       counter. Signed modular subtraction handles a timestamp a little late. */
    int32_t delta_ms = (int32_t)(when_ms - fm1_ms);
    int64_t delta_samples = (int64_t)delta_ms * FS / 1000;
    return audio_sample_clock + (uint32_t)delta_samples;
}

/* TIMER5 poll: bounded MIDI transfer to source 3. Disconnect note releases are spread
   over multiple polls so one lost BLE link cannot monopolize this interrupt. */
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


#if FELUCCA_BLE_RUNTIME
static void ble_app_make_addr(void)
{
    /* A per-boot static-random address. The FM-1 HAL exposes no portable
       unique-ID API; the address is regenerated only when radio starts. */
    uint32_t a = fm1_ticks() ^ (fm1_ms * 2654435761u);
    uint32_t b = (fm1_ticks() + 0x9E3779B9u) * 2246822519u;
    uint32_t i;
    for (i = 0; i < 5u; i++) {
        a = (a ^ (b >> 13)) * 16777619u;
        b = (b ^ (a >> 11)) * 2246822519u;
        ba_addr[i] = (uint8_t)(a ^ (b >> 16));
    }
    ba_addr[5] = (uint8_t)(((b >> 24) & 0x3Fu) | 0xC0u);
}

/* SYNC: this FM-1's ARP and KARMA notes played late by the link's delay (arp.c gen_play: the notes, not the sound;
   the keys played by hand stay at once), so an FM-1 that follows its clock over Bluetooth plays with it; only while
   a link is up and this FM-1's clock is the one sent (CLOCK INTERNAL). How much:
   - another HAWK CHUA follows: measured. Each second a ping (CC 104, its number) goes with the clock; HAWK CHUA
     answers at once (CC 105); half the shortest of the last eight round trips is the way there, and the follower
     plays its clock BA_PLAYOUT_MS after the sender's time (ble_app_when): so that, plus BA_PLAYOUT_MS;
   - any other device with a clock: what this side knows, how long a clock waits here for the radio (ba_air_q8,
     measured as each one leaves), + 5 ms for the other side (an estimate);
   and SYNC's own offset (knob 2: -20 .. +30 ms, saved) on either. 0 .. 40 ms in all. Pings are CCs nothing else
   uses here (others ignore them). */
static int8_t ba_sync_adj;
static uint8_t ba_ping_seq, ba_rtt_n, ba_rtt[8];
static uint32_t ba_ping_ms, ba_pong_ms;
static int ble_app_sync_hawk(void) { return ba_rtt_n && fm1_ms - ba_pong_ms < 5000u; }
static uint32_t ble_app_sync_total(void)
{
    int32_t t;
    if (ble_app_sync_hawk()) {
        uint32_t i, m = 255u;
        for (i = 0; i < ba_rtt_n; i++)
            m = ba_rtt[i] < m ? ba_rtt[i] : m;
        t = (int32_t)(m / 2u + BA_PLAYOUT_MS);
    } else
        t = (int32_t)((ba_air_q8 + 128u) >> 8) + 5;
    t += ba_sync_adj;
    return (uint32_t)(t < 0 ? 0 : t > 40 ? 40 : t);
}
static void ble_app_ping(uint32_t ch)            /* (arp.c clk_share, the audio interrupt: the FM-1 sending the clock) */
{
    if (!ba_live || fm1_ms - ba_ping_ms < 1000u)
        return;
    ba_ping_seq = (uint8_t)((ba_ping_seq + 1u) & 127u);
    ba_ping_ms = fm1_ms;
    ble_app_midi_out(0x0Bu | (0xB0u | (ch & 15u)) << 8 | 104u << 16 | (uint32_t)ba_ping_seq << 24, fm1_ms);
}
static void ble_app_ping_in(uint32_t cc, uint32_t v, uint32_t ch)   /* (keys.c, the audio interrupt: CC 104 / 105 in) */
{
    if (cc == 104u)                              /* (a ping: back at once) */
        ble_app_midi_out(0x0Bu | (0xB0u | (ch & 15u)) << 8 | 105u << 16 | (v & 127u) << 24, fm1_ms);
    else if (v == ba_ping_seq && fm1_ms - ba_ping_ms < 200u) {
        ba_rtt[ba_rtt_n < 8u ? ba_rtt_n : (uint8_t)(ba_ping_seq & 7u)] = (uint8_t)(fm1_ms - ba_ping_ms);
        if (ba_rtt_n < 8u)
            ba_rtt_n++;
        ba_pong_ms = fm1_ms;
    }
}
static uint32_t ble_app_sync_samples(void)     /* (arp.c, the audio interrupt: how late its notes play, samples) */
{
    return ba_up && ba_live && sys.clk_int ? ble_app_sync_total() * FS / 1000u : 0u;
}
int ble_app_sync_ms(int step)                    /* SYNC's offset moved by step; -> the delay in all */
{
    int v = (int)ba_sync_adj + step;
    ba_sync_adj = (int8_t)(v < -20 ? -20 : v > 30 ? 30 : v);
    return (int)ble_app_sync_total();
}
int ble_app_sync_adj(int set, int v)             /* (the settings: SYNC's own offset, read or set) */
{
    if (set)
        ba_sync_adj = (int8_t)(v < -20 ? -20 : v > 30 ? 30 : v);
    return ba_sync_adj;
}
int ble_app_sync_hawk_on(void) { return ble_app_sync_hawk(); }
int ble_app_name(char name[24])                  /* (ble_host.c's GAP name, "Optimist A1B2") */
{
    const uint8_t *p;
    uint32_t k, n = ba_up ? ble_gap_name(&p) : 0u;
    for (k = 0; k < n && k < 23u; k++)
        name[k] = (char)p[k];
    name[k] = 0;
    return k ? 0 : -1;
}


static void ble_app_radio_start(void)
{
    uint32_t icfg;
    ble_app_make_addr();

    /* Attach the two WL82 vectors only on first explicit enable. FOMA found
       attaching them during boot could crash the FM-1. */
    icfg = fm1_icfg();
    fm1_irq_off();
    fm1_guard_unlock_top();
    ble_hw_wl82_attach();
    fm1_guard_lock_top();
    fm1_icfg_set(icfg);
    if (icfg & 0x100u)
        fm1_irq_on();

    ble_init(ba_addr, 1u);
    /* The supplies as M-VAVE's own firmware sets them (fm1_power.h): VDC14 7 (1.60 V), SYSVDD 15 (1.38 V), the 1.3 V
       supply on its DC-DC, VDDIO 3.2 V. The boot loader leaves them lower and the always-on P33 keeps whatever ran
       last; an FM-1 that has not run V15 lately lacks them, and under the radio's calibration current its flash and
       SRAM reads come back wrong (SIDOU's notes, 2026-11-07; this FM-1's crashes and freezes, 2026-12-02/03, every
       one code read wrong). SIDOU sets them at every boot; here when BLE is first chosen. Interrupts off, as SIDOU. */
    icfg = fm1_icfg();
    fm1_irq_off();
    ba_pw_was = (uint8_t)(fm1_vdc14() << 4 | fm1_sysvdd());
    fm1_vdc14_raise(7u);
    fm1_sysvdd_raise(15u);
    ba_pw_moved = (uint8_t)fm1_power_stock();
    fm1_icfg_set(icfg);
    if (icfg & 0x100u)
        fm1_irq_on();
    fm1_rf_cal_on = 1u;              /* measured, as SIDOU and fm1-base, where this radio code runs on FM-1s */
    ba_clk = (int8_t)(ba_pw_was != (7u << 4 | 15u) || ba_pw_moved);
    fm1_wdt_arm(0x0Fu);               /* 32 s while the radio's timed startup runs */
    /* The radio's start-up as fm1-base runs it on an FM-1: the interrupts on and the audio running (the
       calibration runs with the interrupts on, as JieLi's SDK: held, it froze the FM-1, 2026-12-02; its bursts that
       must not be interrupted hold them themselves, fm1_ble_rf.h) */
    ble_hw_wl82_start(&ba_trims);
    fm1_wdt_arm(0x0Du);               /* restore the normal Felucca watchdog */
    ba_up = 1u;
}

static int ble_app_set_role(uint8_t mode)
{
    if (!ba_up)
        ble_app_radio_start();
    if (!ba_up)
        return -1;

    fm1_ble_irqs_hold(1);
#if BLE_CENTRAL
    /* Stop the previous role first. Set scan_want BEFORE re-enabling:
       ll_idle() then enters Central scanning directly for Host. Calling
       ble_enable(1) first would briefly advertise as a Peripheral. */
    ble_central_cancel();
#endif
    if (ble_connected() && ble_central_state() == BLE_CS_IDLE)
        ble_ll_disconnect(BLE_ERR_REMOTE_USER);
    ble_enable(0);
#if BLE_CENTRAL
    ble_ll_scan(mode == BLE_APP_HOST);
#endif
    ble_enable(1);
    fm1_ble_irqs_hold(0);

    ba_mode = mode;
    ba_on = 1u;
    ba_adv_at = fm1_ms;
    /* Host scanning is started synchronously by ll_idle() above. */
    ba_scan_pending = 0u;
#if BLE_CENTRAL
    ba_reconnect = (uint8_t)(mode == BLE_APP_HOST && ba_peer_valid);
    ba_reconnect_at = fm1_ms;
#endif
    return 0;
}

int ble_app_set_mode(uint8_t mode)
{
    if (mode > BLE_APP_AUTO)
        return -1;
    if (mode == BLE_APP_AUTO) {
        int r;
        if (ba_auto && ba_on)
            return 0;
        r = ble_app_set_role(BLE_APP_DEVICE);
        if (r == 0) {
            ba_auto = 1u;
            ba_auto_ph = 0u;
            ba_auto_at = fm1_ms;
            ba_auto_len = 1500u;
        }
        return r;
    }
    ba_auto = 0u;
    if (mode == BLE_APP_OFF) {
#if BLE_CENTRAL
        ba_reconnect = 0u;
#endif
        if (ba_up) {
            fm1_ble_irqs_hold(1);
#if BLE_CENTRAL
            ble_central_cancel();
            ble_ll_scan(0);
#endif
            if (ble_connected() && ble_central_state() == BLE_CS_IDLE)
                ble_ll_disconnect(BLE_ERR_REMOTE_USER);
            ble_enable(0);
            fm1_ble_irqs_hold(0);
        }
        ba_mode = BLE_APP_OFF;
        ba_on = 0u;
        ba_scan_pending = 0u;
        return 0;
    }
#if !BLE_CENTRAL
    if (mode == BLE_APP_HOST)
        return -1;
#endif
    if (mode == ba_mode && ba_on)
        return 0;
    return ble_app_set_role(mode);
}

uint8_t ble_app_mode(void) { return ba_auto && ba_on ? (uint8_t)BLE_APP_AUTO : ba_mode; }
int ble_app_clock(void) { return ba_clk; }

uint8_t ble_app_status(void)
{
    if (!ba_on || ba_mode == BLE_APP_OFF)
        return BLE_APP_ST_OFF;
    if (ba_live)
        return BLE_APP_ST_READY;
    if (ble_connected())
        return BLE_APP_ST_CONNECTED;
#if BLE_CENTRAL
    if (ble_central_state() == BLE_CS_CONNECTING || ble_central_state() == BLE_CS_SETUP)
        return BLE_APP_ST_CONNECTING;
    if (ble_ll_scanning())
        return BLE_APP_ST_SCANNING;
    if (ble_central_fail() != 0u)
        return BLE_APP_ST_ERROR;
#endif
    return BLE_APP_ST_ADVERTISING;
}

int ble_app_scan_start(void)
{
#if BLE_CENTRAL
    if (!ba_up || !ba_on || ba_mode != BLE_APP_HOST)
        return -1;
    if (fm1_ms - ba_adv_at < 250u)
        return -2;
    if (ble_connected())
        return -3;
    ble_scan_clear(&ba_scan);
    fm1_ble_irqs_hold(1);
    ble_ll_scan(1);
    fm1_ble_irqs_hold(0);
    return 0;
#else
    return -1;
#endif
}

uint8_t ble_app_scan_count(void)
{
#if BLE_CENTRAL
    uint8_t idx[BLE_SCAN_N];
    return (uint8_t)(ba_up ? ble_scan_list(&ba_scan, idx) : 0u);
#else
    return 0u;
#endif
}

int ble_app_scan_device(uint8_t index, char name[24], int *rssi)
{
#if BLE_CENTRAL
    uint8_t idx[BLE_SCAN_N];
    uint32_t n = ba_up ? ble_scan_list(&ba_scan, idx) : 0u, k;
    const struct ble_found *e;
    if (index >= n)
        return -1;
    e = &ba_scan.e[idx[index]];
    if (name) {
        for (k = 0; k < 23u && e->name[k]; k++)
            name[k] = e->name[k];
        name[k] = 0;
    }
    if (rssi)
        *rssi = -100 + 20 * (int)ble_scan_bars(&ba_scan, idx[index]);
    return 0;
#else
    (void)index; if (name) name[0] = 0; if (rssi) *rssi = 0;
    return -1;
#endif
}

int ble_app_connect(uint8_t index)
{
#if BLE_CENTRAL
    uint8_t idx[BLE_SCAN_N];
    uint32_t n = ba_up && ba_on ? ble_scan_list(&ba_scan, idx) : 0u;
    struct ble_peer peer;
    int ok;
    if (ba_mode != BLE_APP_HOST || index >= n)
        return -1;
    if (fm1_ms - ba_adv_at < 250u)
        return -2;
    if (ble_connected())
        return -3;
    ble_zero((uint8_t *)&peer, sizeof peer);
    ble_cpy(peer.addr, ba_scan.e[idx[index]].addr, 6u);
    peer.addr_rand = ba_scan.e[idx[index]].addr_rand;
    fm1_ble_irqs_hold(1);
    ok = ble_central_connect(&peer);
    fm1_ble_irqs_hold(0);
    ba_adv_at = fm1_ms;
    if (ok) {
        ba_peer = peer;
        ba_peer_valid = 1u;
        ba_reconnect = 1u;
        ba_reconnect_at = fm1_ms;
    }
    return ok ? 0 : -2;
#else
    (void)index;
    return -1;
#endif
}

void ble_app_disconnect(void)
{
#if BLE_CENTRAL
    /* An explicit user disconnect must not trigger the automatic reconnect. */
    ba_reconnect = 0u;
    ba_peer_valid = 0u;
#endif
    if (!ba_up)
        return;
    fm1_ble_irqs_hold(1);
#if BLE_CENTRAL
    ble_central_cancel();
    ble_ll_scan(0);
#endif
    if (ble_connected() && ble_central_state() == BLE_CS_IDLE)
        ble_ll_disconnect(BLE_ERR_REMOTE_USER);
    fm1_ble_irqs_hold(0);
    ba_adv_at = fm1_ms;
    ba_scan_pending = (uint8_t)(ba_mode == BLE_APP_HOST);
}

#if BLE_CENTRAL
/* Reconnect only to the peer explicitly selected by the user. Wait for a
   fresh advertisement after a drop and back off between failed attempts. */
static void ble_app_reconnect_task(void)
{
    uint8_t idx[BLE_SCAN_N];
    uint32_t n, i;
    if (!ba_peer_valid || !ba_reconnect || !ba_on ||
        ba_mode != BLE_APP_HOST || ble_connected() ||
        ble_central_state() != BLE_CS_IDLE || !ble_ll_scanning() ||
        fm1_ms - ba_reconnect_at < 1000u)
        return;
    n = ble_scan_list(&ba_scan, idx);
    for (i = 0; i < n; i++) {
        const struct ble_found *e = &ba_scan.e[idx[i]];
        if (e->addr_rand != ba_peer.addr_rand ||
            fm1_ms - e->seen_ms > 2000u ||
            !ble_eq(e->addr, ba_peer.addr, 6u))
            continue;
        fm1_ble_irqs_hold(1);
        if (ble_central_connect(&ba_peer))
            ba_reconnect_at = fm1_ms;
        fm1_ble_irqs_hold(0);
        return;
    }
}
#endif

#if BLE_CENTRAL
static int ba_addr_lower(const uint8_t *o)       /* (ours below the other's, most significant octet first) */
{
    uint32_t i = 6u;
    while (i--)
        if (ba_addr[i] != o[i])
            return ba_addr[i] < o[i];
    return 0;
}

static void ble_app_auto_task(void)
{
    uint32_t t;
    if (!ba_auto || !ba_on || !ba_up)
        return;
    if (ble_connected() || ble_central_state() != BLE_CS_IDLE) {
        ba_auto_at = fm1_ms;                     /* (linked or linking: the phases wait) */
        return;
    }
    t = fm1_ms - ba_auto_at;
    if (ba_auto_ph == 1u) {
        uint32_t i;
        for (i = 0; i < BLE_SCAN_N; i++) {
            const struct ble_found *e = &ba_scan.e[i];
            if (!e->used || !(e->kind & BLE_KIND_FM1) || fm1_ms - e->seen_ms > 1500u)
                continue;
            if (ba_addr_lower(e->addr)) {        /* (ours lower: this one connects) */
                struct ble_peer peer;
                int ok;
                ble_zero((uint8_t *)&peer, sizeof peer);
                ble_cpy(peer.addr, e->addr, 6u);
                peer.addr_rand = e->addr_rand;
                fm1_ble_irqs_hold(1);
                ok = ble_central_connect(&peer);
                fm1_ble_irqs_hold(0);
                if (ok) {
                    ba_peer = peer;
                    ba_peer_valid = 1u;
                    ba_reconnect = 1u;
                    ba_reconnect_at = fm1_ms;
                }
                ba_auto_at = fm1_ms;
                return;
            }
            ba_auto_ph = 2u;                     /* (the other's lower: be found, for 15 s) */
            ba_auto_len = 15000u;
            ba_auto_at = fm1_ms;
            (void)ble_app_set_role(BLE_APP_DEVICE);
            return;
        }
        if (t >= 1200u) {
            ba_auto_ph = 0u;
            ba_auto_len = 1800u + ((fm1_ms ^ ba_addr[0] * 37u) & 1023u);   /* (two FM-1s' phases drift apart) */
            ba_auto_at = fm1_ms;
            (void)ble_app_set_role(BLE_APP_DEVICE);
        }
    } else if (t >= ba_auto_len) {
        ba_auto_ph = 1u;
        ba_auto_at = fm1_ms;
        ba_peer_valid = 0u;                      /* (no old peer: the one seen now) */
        ble_scan_clear(&ba_scan);
        (void)ble_app_set_role(BLE_APP_HOST);
    }
}
#endif

static void ble_app_service(void)
{
#if BLE_CENTRAL
    uint8_t pdu[40];
    uint16_t rssi;
    uint8_t n;
    if (!ba_up)
        return;
    while ((n = ble_ll_scan_take(pdu, &rssi)) != 0u)
        ble_scan_add(&ba_scan, pdu, n, rssi, fm1_ms);
    if (fm1_ms - ba_aged > 1000u) {
        ba_aged = fm1_ms;
        ble_scan_age(&ba_scan, fm1_ms);
    }
    if (ba_scan_pending && ba_mode == BLE_APP_HOST && ba_on) {
        if (ble_connected())
            ba_scan_pending = 0u;
        else if (fm1_ms - ba_adv_at >= 250u) {
            ba_scan_pending = 0u;
            (void)ble_app_scan_start();
        }
    }
    /* Host is a continuous Central role: keep scanning when idle and resume
       after a failed attempt or disconnect, rather than advertising in between. */
    if (ba_mode == BLE_APP_HOST && ba_on && !ba_scan_pending &&
        !ble_connected() && !ble_ll_scanning() &&
        ble_central_state() == BLE_CS_IDLE && fm1_ms - ba_adv_at >= 250u)
        ba_scan_pending = 1u;
    ble_app_reconnect_task();
#endif
}

/* Main-loop task: scanning, result-table maintenance and reconnect policy do
   not run in TIMER5 or in the audio/radio interrupt handlers. */
void ble_app_task(void)
{
#if BLE_CENTRAL
    ble_app_auto_task();
#endif
    ble_app_service();
}
#else
/* Stub and compile-check builds expose the UI API without ever starting the radio. */
void ble_app_task(void) {}
int ble_app_set_mode(uint8_t mode) { (void)mode; return -1; }
uint8_t ble_app_mode(void) { return BLE_APP_OFF; }
int ble_app_clock(void) { return 9; }
int ble_app_sync_ms(int step) { (void)step; return -1; }
int ble_app_sync_adj(int set, int v) { (void)set; (void)v; return 0; }
int ble_app_sync_hawk_on(void) { return 0; }
int ble_app_name(char name[24]) { name[0] = 0; return -1; }
uint8_t ble_app_status(void) { return BLE_APP_ST_OFF; }
int ble_app_scan_start(void) { return -1; }
uint8_t ble_app_scan_count(void) { return 0u; }
int ble_app_scan_device(uint8_t index, char name[24], int *rssi)
{ (void)index; if (name) name[0] = 0; if (rssi) *rssi = 0; return -1; }
int ble_app_connect(uint8_t index) { (void)index; return -1; }
void ble_app_disconnect(void) {}
#endif
