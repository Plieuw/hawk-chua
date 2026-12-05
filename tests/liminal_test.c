/* SPDX-License-Identifier: GPL-3.0-only */
/* Host test of the LIMINAL basis app: the keyboard and MIDI in (keys.c), the event layer (events.c) and the synth
 * (synth.c), the same sources as the firmware. The second core is played by this program: off, run at once, or a
 * real second thread (under ThreadSanitizer: run_tests.sh). Writes build/host/liminal.wav when given a path. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define memset felucca_memset              /* (libc.c's own, beside the host's) */
#define memcpy felucca_memcpy
#define memcmp felucca_memcmp
#include "../firmware/src/libc.c"
#undef memset
#undef memcpy
#undef memcmp
static struct { volatile uint32_t notes, buttons; } fm1_in;

#include "../firmware/src/core.h"

/* the MIDI rings of usb.c */
#define MQ 64u
static uint32_t midi_in_q[MQ];
static uint8_t midi_in_source[MQ];             /* 1 USB, 2 TRS */
static volatile uint32_t mi_w, mi_r;
static volatile uint8_t midi_in_overflow;
static uint32_t out_log[256], out_n;
static void midi_out_event(uint32_t pkt) { if (out_n < 256u) out_log[out_n++] = pkt; }
static void midi_in(uint32_t src, uint32_t st, uint32_t d1, uint32_t d2)
{
    midi_in_q[mi_w % MQ] = (st >> 4) | st << 8 | d1 << 16 | d2 << 24;
    midi_in_source[mi_w % MQ] = (uint8_t)src;
    mi_w++;
}

/* the second core: 0 off, 1 run at once, 2 a real thread, 3 it stops answering (core 0 takes its voices back) */
#include <pthread.h>
static int c1_mode;
static void (*c1_fn)(uint32_t);
static uint32_t c1_arg, c1_jobs;
static pthread_t c1_thread;
static void *c1_thread_main(void *p) { (void)p; c1_fn(c1_arg); return 0; }
static int c1_run(void (*fn)(uint32_t), uint32_t arg)
{
    c1_fn = fn;
    c1_arg = arg;
    c1_jobs++;
    if (c1_mode == 1)
        fn(arg);
    else if (c1_mode == 2)
        pthread_create(&c1_thread, 0, c1_thread_main, 0);
    return 1;
}
static int c1_wait(void)
{
    if (c1_mode == 2)
        pthread_join(c1_thread, 0);
    return c1_mode == 3 ? -1 : 0;
}
#define C1_ON() (c1_mode != 0)
#define C1_RUN(fn, arg) c1_run(fn, arg)
#define C1_WAIT() c1_wait()
#include "../firmware/src/synth.c"
#include "../firmware/src/events.c"
#include "../firmware/src/keys.c"

static int bad;
static void check(const char *what, int ok)
{
    printf("%-66s %s\n", what, ok ? "ok" : "FAIL");
    bad += !ok;
}

static int32_t buf[2 * CTL];
static int32_t peak;
static FILE *wav;
static void block(void)                      /* audio.c's audio_block, minus the USB tap */
{
    uint32_t i;
    keys_block();
    synth_render(buf, CTL);
    for (i = 0; i < 2u * CTL; i++) {
        int32_t a = buf[i] < 0 ? -buf[i] : buf[i];
        if (a > peak)
            peak = a;
    }
    if (wav)
        for (i = 0; i < CTL; i++) {
            int16_t s[2] = {(int16_t)buf[2 * i], (int16_t)buf[2 * i + 1]};
            fwrite(s, 2, 2, wav);
        }
}
static void run_ms(uint32_t ms)
{
    uint32_t n = ms * FS / 1000u / CTL + 1u;
    while (n--)
        block();
}
static uint32_t sounding(void) { uint32_t i, n = 0; for (i = 0; i < NVOICE; i++) n += voice[i].stage != ST_OFF; return n; }
static uint32_t held(void) { uint32_t i, n = 0; for (i = 0; i < NVOICE; i++) n += voice[i].stage == ST_ATK || voice[i].stage == ST_SUS; return n; }
static uint32_t key_of_c4(void) { return 60u - KEY_BASE_NOTE; }
static void reset(void)
{
    synth_kill();
    keys_init();
    fm1_in.notes = 0;
    mi_r = mi_w = 0;
    out_n = 0;
    sys.octave = 0;
    run_ms(5);
}

/* one second of a held note: upward zero crossings */
static uint32_t measure_hz(uint32_t note)
{
    uint32_t frames = 0, cross = 0, i;
    int32_t prev = 0;
    reset();
    synth_note_on(note, 127);
    while (frames < (uint32_t)FS) {
        synth_render(buf, CTL);
        for (i = 0; i < CTL; i++, frames++) {
            if (prev < 0 && buf[2 * i] >= 0)
                cross++;
            prev = buf[2 * i];
        }
    }
    synth_kill();
    return cross;
}

/* a fixed passage, its output hashed: the same on one core, two, a thread, and a core that stops */
static uint64_t passage(int mode)
{
    uint64_t h = 1469598103934665603ull;
    uint32_t b, i;
    c1_mode = mode;
    reset();
    for (b = 0; b < 3000u; b++) {
        if (b % 40u == 0u)
            fm1_in.notes ^= 1u << ((b / 40u * 7u) % NKEYS);
        if (b == 900u)
            midi_in(1, 0x90, 60, 90);
        if (b == 1500u)
            midi_in(2, 0x80, 60, 0);
        keys_block();
        synth_render(buf, CTL);
        for (i = 0; i < 2u * CTL; i++)
            h = (h ^ (uint32_t)buf[i]) * 1099511628211ull;
    }
    fm1_in.notes = 0;
    c1_mode = 0;
    return h;
}

int main(int argc, char **argv)
{
    uint32_t k, hz;
    if (argc > 1)
        wav = fopen(argv[1], "wb");
    if (wav) {                                   /* (a WAV header for 2 x 16 bit; sizes left open) */
        static const uint8_t H[44] = {'R','I','F','F',0xFF,0xFF,0xFF,0x7F,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,
                                      0x5C,0xAC,0,0,0x70,0xB1,2,0,4,0,16,0,'d','a','t','a',0xFF,0xFF,0xFF,0x7F};
        fwrite(H, 1, 44, wav);
    }
    sys.master_q12 = 4096;
    c1_mode = 1;

    reset();
    fm1_in.notes = 1u << key_of_c4();
    run_ms(10);
    check("a key plays a voice", held() == 1u && sys.last_note == 60u);
    check("its note on goes out on USB MIDI (ch 1, vel 100)", out_n == 1u && out_log[0] == (0x09u | 0x90u << 8 | 60u << 16 | 100u << 24));
    fm1_in.notes = 0;
    run_ms(10);
    check("letting go releases it, its note off goes out", held() == 0u && out_n == 2u && ((out_log[1] >> 8) & 0xF0u) == 0x80u);
    run_ms(1000);
    check("the release ends", sounding() == 0u);

    reset();
    sys.octave = 2;
    fm1_in.notes = 1u << key_of_c4();
    run_ms(5);
    sys.octave = -1;                             /* (changed while held) */
    fm1_in.notes = 0;
    run_ms(5);
    check("OCT +2: C6; the octave changed under the key leaves nothing hanging", sys.last_note == 84u && held() == 0u);

    reset();
    midi_in(1, 0x90, 64, 80);
    run_ms(2);
    check("USB MIDI note on plays", held() == 1u && sys.last_note == 64u && sys.last_vel == 80u);
    midi_in(2, 0x90, 64, 0);
    run_ms(2);
    check("TRS note on with velocity 0 is a note off", held() == 0u);

    reset();
    fm1_in.notes = 1u << key_of_c4();            /* the key and MIDI on the same note: one voice, held till the last */
    midi_in(1, 0x90, 60, 100);
    run_ms(3);
    check("a key and MIDI on one note: one voice", held() == 1u);
    fm1_in.notes = 0;
    run_ms(3);
    check("the key let go, MIDI still holds it", held() == 1u);
    midi_in(1, 0x80, 60, 0);
    run_ms(3);
    check("MIDI's off ends it", held() == 0u);
    midi_in(1, 0x80, 60, 0);
    run_ms(3);
    check("a stray note off does nothing", held() == 0u && ev_held[60] == 0u);

    reset();
    for (k = 0; k < 12u; k++)
        midi_in(1, 0x90, 48 + k, 100);
    run_ms(3);
    check("12 notes on 8 voices: 8 sound, the newest", held() == NVOICE && sys.last_note == 59u);
    midi_in(1, 0xB0, 123, 0);
    run_ms(3);
    check("CC 123 releases everything", held() == 0u);

    reset();
    for (k = 0; k < 12u; k++)
        midi_in(1, 0x90, 48 + k, 127);
    run_ms(2);
    keys_panic_req = 1;
    run_ms(3);
    check("keys_panic_req releases everything", held() == 0u);

    reset();
    sys.midi_rx = 3;
    midi_in(1, 0x90, 60, 100);
    midi_in(1, 0x92, 62, 100);
    run_ms(3);
    check("RX channel 3: channel 1 ignored, channel 3 plays", held() == 1u && sys.last_note == 62u);
    sys.midi_rx = 0;

    reset();
    kb_boot_hold = 1;
    fm1_in.notes = 1u;
    run_ms(3);
    check("keys silent under the splash", held() == 0u && out_n == 0u);
    kb_boot_hold = 0;
    fm1_in.notes = 0;

    for (k = 0; k < 2u; k++) {
        hz = measure_hz(k ? 81u : 69u);
        check(k ? "A5 sounds at 880 Hz (+-1)" : "A4 sounds at 440 Hz (+-1)", abs((int)hz - (k ? 880 : 440)) <= 1);
    }

    reset();
    peak = 0;
    for (k = 0; k < NVOICE; k++)
        midi_in(1, 0x90, 40 + 5 * k, 127);
    run_ms(500);
    check("8 voices at full level stay in range", peak <= 32767);
    midi_in(1, 0xB0, 123, 0);
    run_ms(1000);

    {
        uint64_t one = passage(0), two = passage(1), thr = passage(2), gone = passage(3);
        check("two cores: the output bit for bit one core's", one == two);
        check("core 1 as a real thread: the same", one == thr);
        check("core 1 stops answering: core 0 renders its voices, the same", one == gone);
    }
    c1_jobs = 0;
    c1_mode = 1;
    reset();
    midi_in(1, 0x90, 60, 100);
    midi_in(1, 0x90, 64, 100);
    run_ms(10);
    check("two voices sounding: core 1 gets a job each block", c1_jobs > 0u && c1_blocks > 0u);
    synth_kill();

    if (wav)
        fclose(wav);
    printf(bad ? "%d FAILED\n" : "all ok\n", bad);
    return bad != 0;
}
