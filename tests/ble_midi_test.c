/* SPDX-License-Identifier: GPL-3.0-only OR MPL-2.0 */
/* Host tests for the BLE-MIDI <-> USB-MIDI packet codec. No radio or FM-1 hardware. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../firmware/src/ble/ble_midi.c"

typedef struct {
    uint32_t pkt[16];
    uint16_t ts[16];
    uint32_t n;
} capture_t;

static void capture(void *ctx, uint32_t pkt, uint16_t ts)
{
    capture_t *c = (capture_t *)ctx;
    if (c->n < 16u) {
        c->pkt[c->n] = pkt;
        c->ts[c->n] = ts;
    }
    c->n++;
}

static int check(const char *name, int ok)
{
    printf("%-58s %s\n", name, ok ? "ok" : "FAIL");
    return ok ? 0 : 1;
}

int main(void)
{
    uint8_t bytes[64];
    struct ble_midi_enc enc;
    struct ble_midi_dec dec;
    capture_t got;
    uint32_t bad = 0;
    static const uint8_t want_wrap[] = {0xBF, 0xFE, 0x90, 60, 100, 0x80, 62, 101};

    /* The encoder must carry the 13-bit millisecond clock through 8191 -> 0. */
    ble_midi_enc_begin(&enc, bytes, sizeof bytes);
    bad += (uint32_t)check("encoder: first note before 13-bit wrap",
        ble_midi_enc_add(&enc, 9u | 0x90u << 8 | 60u << 16 | 100u << 24, 8190u) == 1);
    bad += (uint32_t)check("encoder: running-status note after 8191 -> 0",
        ble_midi_enc_add(&enc, 9u | 0x90u << 8 | 62u << 16 | 101u << 24, 0u) == 1);
    bad += (uint32_t)check("encoder: exact BLE packet bytes across wrap",
        ble_midi_enc_len(&enc) == sizeof want_wrap && !memcmp(bytes, want_wrap, sizeof want_wrap));

    /* Decode the same packet and retain both event timestamps, including zero. */
    memset(&got, 0, sizeof got);
    ble_midi_dec_reset(&dec);
    bad += (uint32_t)check("decoder: valid packet accepted",
        ble_midi_dec(&dec, bytes, ble_midi_enc_len(&enc), capture, &got) == 1);
    bad += (uint32_t)check("decoder: running status reconstructs both USB-MIDI events",
        got.n == 2u &&
        got.pkt[0] == (9u | 0x90u << 8 | 60u << 16 | 100u << 24) &&
        got.pkt[1] == (9u | 0x90u << 8 | 62u << 16 | 101u << 24));
    bad += (uint32_t)check("decoder: timestamps are 8190 then 0",
        got.n == 2u && got.ts[0] == 8190u && got.ts[1] == 0u);
    bad += (uint32_t)check("last timestamp helper: wraps to zero",
        ble_midi_last_ts(bytes, ble_midi_enc_len(&enc)) == 0u);

    /* A real-time message may be interleaved without cancelling running status. */
    {
        static const uint8_t p[] = {0x80, 0x81, 0x90, 60, 100, 0x81, 0xF8, 0x81, 61, 110};
        memset(&got, 0, sizeof got);
        ble_midi_dec_reset(&dec);
        (void)ble_midi_dec(&dec, p, sizeof p, capture, &got);
        bad += (uint32_t)check("decoder: realtime interleaving preserves running status",
            got.n == 3u && got.pkt[0] == (9u | 0x90u << 8 | 60u << 16 | 100u << 24) &&
            got.pkt[1] == (15u | 0xF8u << 8) &&
            got.pkt[2] == (9u | 0x90u << 8 | 61u << 16 | 110u << 24));
    }

    /* Reject malformed input without invoking the sink. */
    memset(&got, 0, sizeof got);
    bad += (uint32_t)check("decoder: invalid packet header is ignored",
        ble_midi_dec(&dec, (const uint8_t *)"\x00", 1u, capture, &got) == 0 && got.n == 0u);
    bad += (uint32_t)check("encoder: invalid USB-MIDI CIN is rejected",
        ble_midi_enc_add(&enc, 1u, 1u) == -1);

    printf("%s\n", bad ? "BLE MIDI CODEC TEST FAILED" : "BLE MIDI codec tests passed");
    return (int)bad;
}
