/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 plieuwski */
/* binaural.c on the host: OFF leaves the output bit for bit; the middle (L = R) and the mono (L + R) unchanged; a sound
 * hard left reaches the right ear 11 samples later, low-passed; the glide: no step when it is turned. Writes
 * build/host/binaural.wav (a tone that walks left -> right -> left, BINAURAL off, then 127) to listen to on
 * headphones. Run: tests/run_tests.sh, or cc -O1 -o /tmp/bt tests/binaural_test.c -lm && /tmp/bt */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <math.h>
#define FS 44100
#define CTL 32
static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }
static struct { uint8_t binaural, room; } sys;
#include "../firmware/src/binaural.c"
static int fails;
static void check(const char *what, int ok) { printf("%-64s %s\n", what, ok ? "ok" : "FAIL"); fails += !ok; }
static int32_t L[CTL], R[CTL];
static void block(int32_t (*f)(uint32_t, int), uint32_t t0)
{
    for (uint32_t i = 0; i < CTL; i++) { L[i] = f(t0 + i, 0); R[i] = f(t0 + i, 1); }
    binaural(L, R, CTL);
}
static uint32_t lcg = 1;
static int32_t f_noise(uint32_t t, int c) { (void)t; (void)c; lcg = lcg * 1664525u + 1013904223u; return (int32_t)(lcg >> 17) - 16384; }
static int32_t f_mono(uint32_t t, int c) { (void)c; return (int32_t)(16000 * sin(2 * M_PI * 220 * t / FS)); }
static int32_t f_left(uint32_t t, int c) { return c ? 0 : (int32_t)(16000 * sin(2 * M_PI * 220 * t / FS)); }
static int32_t f_click(uint32_t t, int c) { return !c && t == 3200 ? 20000 : 0; }
int main(void)
{
    uint32_t t, b;
    {   /* OFF: untouched */
        int same = 1;
        sys.binaural = 0;
        for (b = 0; b < 200; b++) {
            int32_t l0[CTL], r0[CTL];
            uint32_t s = lcg;
            block(f_noise, b * CTL);
            lcg = s;
            for (t = 0; t < CTL; t++) { l0[t] = f_noise(0, 0); r0[t] = f_noise(0, 1); }
            same &= !memcmp(l0, L, sizeof L) && !memcmp(r0, R, sizeof R);
        }
        check("OFF: the output bit for bit", same);
    }
    {   /* the middle (L = R): its level kept at every frequency (only the side is touched) */
        static const double FQ[6] = {60, 220, 700, 2000, 5000, 12000};
        double worst = 0;
        sys.binaural = 127;
        for (int q = 0; q < 6; q++) {
            double ein = 0, eout = 0;
            memset(&bin, 0, sizeof bin);
            bin.g = 16384;
            for (b = 0; b < 3000; b++) {
                for (t = 0; t < CTL; t++)
                    L[t] = R[t] = (int32_t)(16000 * sin(2 * M_PI * FQ[q] * (b * CTL + t) / FS));
                if (b > 200)
                    for (t = 0; t < CTL; t++) ein += (double)L[t] * L[t];
                binaural(L, R, CTL);
                if (b > 200)
                    for (t = 0; t < CTL; t++) eout += (double)L[t] * L[t];
            }
            double db = 10 * log10(eout / ein);
            printf("  (the middle at 127, %5.0f Hz: %+.2f dB)\n", FQ[q], db);
            worst = fabs(db) > worst ? fabs(db) : worst;
        }
        check("the middle at 127: exactly as it was at every frequency", worst < 0.001);
    }
    {   /* hard left: the right ear gets its low band, 11 samples late; the left keeps the highs */
        int32_t il = -1, ir = -1, pl = 0, pr = 0;
        memset(&bin, 0, sizeof bin);
        sys.binaural = 127;
        bin.g = 16384;
        for (b = 0; b < 300; b++) {
            block(f_click, b * CTL);
            for (t = 0; t < CTL; t++) {
                uint32_t k = b * CTL + t;
                if (il < 0 && L[t]) il = (int32_t)k;
                if (ir < 0 && R[t]) ir = (int32_t)k;
                if (L[t] > pl) pl = L[t];
                if (R[t] > pr) pr = R[t];
            }
        }
        printf("  (a click hard left: left at %d, right at %d; peaks %d, %d)\n", il, ir, pl, pr);
        {   /* the mono: L + R bit for bit, whatever goes in */
            int same = 1;
            lcg = 7;
            for (b = 0; b < 500; b++) {
                int32_t m[CTL];
                sys.binaural = (uint8_t)(b % 128u);
                for (t = 0; t < CTL; t++) { L[t] = f_noise(0, 0); R[t] = f_noise(0, 1); m[t] = L[t] + R[t]; }
                binaural(L, R, CTL);
                for (t = 0; t < CTL; t++) same &= L[t] + R[t] == m[t];
            }
            check("L + R (the mono) bit for bit at every amount", same);
            sys.binaural = 127;
        }
        check("a click hard left reaches the right ear 11 samples later", ir - il == 11);
        check("the far ear darker: its peak far under the near one's", pr * 10 < pl);
    }
    {   /* turned 0 -> 127 -> 0 while a tone plays hard left: no step bigger than the tone's own */
        int32_t prev = 0, worst = 0;
        double ar = 0;
        memset(&bin, 0, sizeof bin);
        for (b = 0; b < 4000; b++) {
            sys.binaural = (uint8_t)(b < 1000 ? 0 : b < 1100 ? 127 : b < 2000 ? 127 : b < 2005 ? 0 : 0);
            block(f_left, b * CTL);
            for (t = 0; t < CTL; t++) {
                int32_t d = R[t] - prev;
                d = d < 0 ? -d : d;
                worst = d > worst ? d : worst;
                prev = R[t];
                if (b > 1200 && b < 1900) ar += fabs(R[t]);
            }
        }
        printf("  (the right ear's biggest step %d; 220 Hz at 16000 steps ~500)\n", worst);
        check("turning it: no click (the far ear's steps as the tone's)", worst < 600);
        check("at 127 the far ear hears the tone", ar / (700 * CTL) > 3000);
        check("back to OFF: the glide ends at 0, nothing runs", bin.g == 0);
    }
#if BIN_ROOM_N
    {   /* ROOM: a click hard left: the left ear's first reflection (the floor) 137 samples later, the right ear's 148;
         * the near wall's louder at the left ear; nothing left after the last (the corner, ~880) and the walls' filter */
        int32_t fl = -1, fr = -1, last = -1;
        double wl = 0, wr = 0;
        memset(&bin, 0, sizeof bin);
        sys.binaural = 0;
        sys.room = 127;
        for (b = 0; b < 200; b++) {             /* (the glide up first, in silence) */
            for (t = 0; t < CTL; t++) L[t] = R[t] = 0;
            binaural(L, R, CTL);
        }
        for (b = 0; b < 100; b++) {
            for (t = 0; t < CTL; t++) { L[t] = b == 0 && t == 0 ? 20000 : 0; R[t] = 0; }
            binaural(L, R, CTL);
            for (t = 0; t < CTL; t++) {
                int32_t k = (int32_t)(b * CTL + t);
                if (k > 0 && fl < 0 && L[t]) fl = k;
                if (fr < 0 && R[t]) fr = k;
                if (L[t] > 2 || L[t] < -2 || R[t] > 2 || R[t] < -2) last = k;
                if (k >= 230 && k < 280) { wl += fabs(L[t]); wr += fabs(R[t]); }
            }
        }
        printf("  (ROOM 127, a click hard left: first reflection left ear %d, right ear %d; the last above 2 LSB %d;"
               " near wall L %.0f R %.0f)\n", fl, fr, last, wl, wr);
        check("ROOM: the floor reaches the left ear at 137, the right at 148", fl == 137 && fr == 148);
        check("ROOM: the near wall louder at the near ear", wl > 1.5 * wr);
        check("ROOM: early reflections only, gone by ~21 ms", last > 860 && last < 930);
        {
            int32_t sl = 0, sr = 0;
            for (uint32_t k = 0; k < BIN_ROOM_NT; k++) { sl += BIN_REFL[k].gl; sr += BIN_REFL[k].gr; }
            check("ROOM: an ear's sum at full scale fits int32", (int64_t)(sl + sr) * 32767 < 2147483647LL);
        }
    }
    {   /* ROOM turned 0 -> 127 -> 0 while a tone plays (BINAURAL 64): no click; OFF again: nothing runs */
        int32_t prev = 0, worst = 0;
        memset(&bin, 0, sizeof bin);
        sys.binaural = 64;
        for (b = 0; b < 4000; b++) {
            sys.room = (uint8_t)(b >= 1000 && b < 2000 ? 127 : 0);
            block(f_left, b * CTL);
            for (t = 0; t < CTL; t++) {
                int32_t dd = L[t] - prev;
                dd = dd < 0 ? -dd : dd;
                worst = dd > worst ? dd : worst;
                prev = L[t];
            }
        }
        printf("  (the left ear's biggest step with ROOM turned %d; the tone alone ~500)\n", worst);
        check("ROOM turned on and off: no click", worst < 900);
        check("ROOM back to OFF: the glide ends at 0", bin.rg == 0);
        sys.binaural = 0;
    }
#endif
    {   /* the WAV: a tone (with overtones) that walks left -> right -> left, 4 s OFF then 4 s at 127 */
        FILE *f = fopen("build/host/binaural.wav", "wb");
        if (f) {
            uint32_t N = 12u * FS, bytes = N * 4u, v32;
            uint16_t v16;
            fwrite("RIFF", 1, 4, f); v32 = 36 + bytes; fwrite(&v32, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f);
            v32 = 16; fwrite(&v32, 4, 1, f); v16 = 1; fwrite(&v16, 2, 1, f); v16 = 2; fwrite(&v16, 2, 1, f);
            v32 = FS; fwrite(&v32, 4, 1, f); v32 = FS * 4; fwrite(&v32, 4, 1, f); v16 = 4; fwrite(&v16, 2, 1, f);
            v16 = 16; fwrite(&v16, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&bytes, 4, 1, f);
            memset(&bin, 0, sizeof bin);
            for (b = 0; b < N / CTL; b++) {
                sys.binaural = b * CTL < 4u * FS ? 0 : 127;
                sys.room = b * CTL < 8u * FS ? 0 : 64;
                for (t = 0; t < CTL; t++) {
                    double k = b * CTL + t, pan = 0.5 + 0.5 * sin(2 * M_PI * k / (2.0 * FS)), x = 0;
                    for (int h = 1; h < 8; h++) x += sin(2 * M_PI * 196 * h * k / FS) / h;
                    x *= 9000 * (0.6 + 0.4 * (fmod(k, FS / 4.0) < FS / 8.0));
                    L[t] = (int32_t)(x * cos(pan * M_PI / 2));
                    R[t] = (int32_t)(x * sin(pan * M_PI / 2));
                }
                binaural(L, R, CTL);
                for (t = 0; t < CTL; t++) {
                    int16_t s2[2] = {(int16_t)clamp(L[t], -32767, 32767), (int16_t)clamp(R[t], -32767, 32767)};
                    fwrite(s2, 2, 2, f);
                }
            }
            fclose(f);
            printf("  (build/host/binaural.wav: 4 s OFF, 4 s BINAURAL 127, 4 s with ROOM 64)\n");
        }
    }
    printf(fails ? "binaural: %d FAILED\n" : "binaural: all ok\n", fails);
    return fails != 0;
}
