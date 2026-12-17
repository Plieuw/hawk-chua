/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 plieuwski */
/* BINAURAL (the SOUND page, ALGORITHM): the output's very last step, for headphones. On headphones each ear hears
 * only its own channel: a sound panned hard sits inside the head, at one ear. From two speakers each ear hears both,
 * the far one a little later (the sound goes round the head: ~0.25 ms for a speaker ~30 degrees off the middle) and
 * darker (the head's shadow takes the highs). This puts that back, on what differs between the channels only: the
 * side (L - R), low-passed at ~700 Hz and delayed 11 samples, is taken off the left and added to the right:
 *   L' = L - g D(LP(L - R)),  R' = R + g D(LP(L - R))
 * so a sound hard left reaches the right ear 0.25 ms late and dark, its own ear a little lighter in the bass, while
 * whatever is in the middle (L = R) comes out exactly as it was, and L' + R' = L + R: the mono bit for bit. The stereo
 * comes out of the head and in front of it, as from two speakers. 0: OFF, the output as before (nothing runs); 127:
 * the far ear's low band at half (-6 dB; the bass of a hard-panned sound in the middle). The amount glides (~25 ms end
 * to end): turning it does not click. Runs after the tape: the USB audio gets it too. */
#define BIN_D 11u                /* the far ear's delay, samples (~0.25 ms) */
#define BIN_LP 3113              /* the head's shadow: one pole at ~700 Hz, Q15 (1 - e^(-2 pi 700 / FS)) */
#define BIN_STEP 512             /* the glide: the most the amount moves a block (Q15; 0 .. 16384 in 32 blocks) */

/* ROOM (the SOUND page, SELECT; with BINAURAL or without): the two speakers in a small room. Each speaker's sound
 * comes back off the floor, the walls, the ceiling, the wall behind and a corner, 3 .. 20 ms after it, as six early
 * reflections; each reaches the two ears at its own time (the ear on the far side of where it comes from 0.1 .. 0.45
 * ms later) and level (the head's shadow), so the room is heard round the head, not inside it; the walls take the
 * highs (one pole at ~5 kHz). No tail: a room's size and its walls, not a reverb (the SHIMMER is that). The middle
 * reflects as the sides do: ROOM, unlike BINAURAL, colours everything, as a real room does. 0: OFF (nothing runs).
 * The speakers' signal is kept 23 ms back (two lines of 1024 in the pool: 4 KB); BIN_ROOM_N 0 builds it out (FM1
 * Open: the SDK's RAM). */
#ifndef BIN_ROOM_N
#define BIN_ROOM_N 1024u
#endif
#ifndef BIN_SECTION
#define BIN_SECTION ".pool"
#endif
#define BIN_ROOM_LP 16736        /* the walls: one pole at ~5 kHz, Q15 */
#define BIN_ROOM_NT 6u
/* the left speaker's reflections: the time at the left ear, at the right ear (samples), the level at each (Q14).
 * The right speaker's: the same mirrored. Floor, the near side wall, the ceiling, the far side wall, the wall behind,
 * a corner (second order). Both speakers' levels at an ear sum to ~2.2 (x 32767 in Q14: under 2^31, no overflow) */
static const struct { uint16_t tl, tr; int16_t gl, gr; } BIN_REFL[BIN_ROOM_NT] = {
    {137, 148, 5243, 4260},      /* floor          3.1 ms, both ears nearly alike */
    {238, 258, 4915, 2457},      /* near wall      5.4 ms, from the left: the right ear later, in the shadow */
    {335, 343, 3932, 3440},      /* ceiling        7.6 ms */
    {497, 481, 1638, 2949},      /* far wall      10.9 ms, from the right: the left ear later and softer */
    {650, 662, 2457, 2130},      /* behind        14.8 ms */
    {869, 878, 1638, 1474},      /* a corner      19.7 ms */
};
/* The cost (per block, not per sample): the room's lines are written a block at a time, then each reflection is one
 * plain loop over the block (the line read straight through, its two levels in registers: no index wrap or table
 * read a sample; the compiler's hardware loop and MAC), 12 of them, 2 multiply-adds a sample each, both lines at
 * once. The reflections are at least 137 samples back and the block 32: the block written first never reaches them.
 * RAM / ROM: the reflections' table (48 B) stays in the flash, read once a block; the lines (written every sample)
 * and the side's 43-sample history in RAM, as 16-bit (the lines: half the room of int32). A glide that has arrived
 * (the amount still) takes the plain loop: no ramp. The output is the per-sample version's bit for bit. */
#if BIN_ROOM_N
_Static_assert((BIN_ROOM_N & (BIN_ROOM_N - 1u)) == 0, "BIN_ROOM_N: a power of 2");
_Static_assert(CTL <= 137u && 878u + CTL <= BIN_ROOM_N, "the reflections between a block back and the line's length");
static int16_t bin_rl[BIN_ROOM_N] __attribute__((section(BIN_SECTION)));   /* the speakers' signal, kept back */
static int16_t bin_rr[BIN_ROOM_N] __attribute__((section(BIN_SECTION)));
#endif
static struct {
    int32_t ls;                  /* the side's low band, Q8 (no dead band on quiet tails) */
    int32_t g;                   /* BINAURAL now, Q15 (0 .. 16384) */
    int32_t h[BIN_D];            /* the side's low band, its last 11 samples: the far ear's delay */
    int32_t rg;                  /* ROOM now, Q15 (0 .. 32767) */
    int32_t el, er;              /* the reflections' wall filter per ear, Q8 */
    uint32_t rw;                 /* where the room lines are written */
} bin;
#if BIN_ROOM_N
/* one reflection's start s (wrapped once at most) through the block: a += gl x(s..), b += gl y(s..) */
static inline void bin_tap(int32_t *a, int32_t *b, const int16_t *x, const int16_t *y, uint32_t s, uint32_t n, int32_t g)
{
    uint32_t i, m = BIN_ROOM_N - s;
    if (m >= n) {
        x += s;
        y += s;
        for (i = 0; i < n; i++) {
            a[i] += g * x[i];
            b[i] += g * y[i];
        }
        return;
    }
    for (i = 0; i < m; i++) {
        a[i] += g * x[s + i];
        b[i] += g * y[s + i];
    }
    for (; i < n; i++) {
        a[i] += g * x[i - m];
        b[i] += g * y[i - m];
    }
}
static int bin_room(const int32_t *l, const int32_t *r, int32_t *ol, int32_t *or_, uint32_t n)   /* -> 0: OFF */
{
    int32_t tgt = (int32_t)(sys.room & 127u) * 32767 / 127, g = bin.rg, d, sg, al[CTL], ar[CTL];
    uint32_t i, k, w = bin.rw;
    if (!tgt && !g)
        return 0;
    if (!g) {                                           /* (from OFF: the room silent, then the sound into it) */
        memset(bin_rl, 0, sizeof bin_rl);
        memset(bin_rr, 0, sizeof bin_rr);
        bin.el = bin.er = 0;
        w = 0;
    }
    for (i = 0; i < n; i++) {                           /* the block into the lines */
        uint32_t j = (w + i) & (BIN_ROOM_N - 1u);
        bin_rl[j] = (int16_t)clamp(l[i], -32767, 32767);
        bin_rr[j] = (int16_t)clamp(r[i], -32767, 32767);
    }
    memset(al, 0, n * sizeof al[0]);
    memset(ar, 0, n * sizeof ar[0]);
    for (k = 0; k < BIN_ROOM_NT; k++) {                 /* (the left ear: the left speaker's at its near time, the
                                                         * right's mirrored; the right ear the other way round) */
        bin_tap(al, ar, bin_rl, bin_rr, (w - BIN_REFL[k].tl) & (BIN_ROOM_N - 1u), n, BIN_REFL[k].gl);
        bin_tap(ar, al, bin_rl, bin_rr, (w - BIN_REFL[k].tr) & (BIN_ROOM_N - 1u), n, BIN_REFL[k].gr);
    }
    w = (w + n) & (BIN_ROOM_N - 1u);
    d = clamp(tgt - g, -2 * BIN_STEP, 2 * BIN_STEP);
    sg = d / (int32_t)(n ? n : 1u);
    for (i = 0; i < n; i++) {
        int32_t gi = !d ? g : i + 1u == n ? bin.rg + d : g + sg * (int32_t)(i + 1u);
        bin.el += (int32_t)(((int64_t)((al[i] >> 6) - bin.el) * BIN_ROOM_LP) >> 15);   /* (Q14 sums -> Q8) */
        bin.er += (int32_t)(((int64_t)((ar[i] >> 6) - bin.er) * BIN_ROOM_LP) >> 15);
        ol[i] = (int32_t)(((int64_t)(bin.el >> 8) * gi) >> 15);
        or_[i] = (int32_t)(((int64_t)(bin.er >> 8) * gi) >> 15);
    }
    bin.rg = g + d;
    bin.rw = w;
    return 1;
}
#else
static int bin_room(const int32_t *l, const int32_t *r, int32_t *ol, int32_t *or_, uint32_t n)
{
    (void)l; (void)r; (void)ol; (void)or_; (void)n;
    return 0;
}
#endif
static void binaural(int32_t *l, int32_t *r, uint32_t n)
{
    int32_t tgt = (int32_t)(sys.binaural & 127u) * 16384 / 127, g = bin.g, d, sg, rl[CTL], rr[CTL], hs[BIN_D + CTL];
    uint32_t i;
    int room = n <= CTL && bin_room(l, r, rl, rr, n);   /* (the room from the speakers as they are; added after
                                                         * BINAURAL: its reflections carry their own ears' times) */
    if ((!tgt && !g) || n > CTL) {
        for (i = 0; room && i < n; i++) {
            l[i] += rl[i];
            r[i] += rr[i];
        }
        return;
    }
    if (!g) {                                           /* (from OFF: the filter from silence, the amount from 0) */
        bin.ls = 0;
        memset(bin.h, 0, sizeof bin.h);
    }
    memcpy(hs, bin.h, sizeof bin.h);                    /* the side's low band: 11 back, then this block's */
    for (i = 0; i < n; i++) {
        bin.ls += (int32_t)(((int64_t)((l[i] - r[i]) * 256 - bin.ls) * BIN_LP) >> 15);
        hs[BIN_D + i] = bin.ls >> 8;
    }
    memcpy(bin.h, hs + n, sizeof bin.h);
    d = clamp(tgt - g, -BIN_STEP, BIN_STEP);
    sg = d / (int32_t)(n ? n : 1u);
    for (i = 0; i < n; i++) {
        int32_t gi = !d ? g : i + 1u == n ? bin.g + d : g + sg * (int32_t)(i + 1u);
        int32_t x = (int32_t)(((int64_t)gi * hs[i]) >> 15);   /* (hs[i]: 11 samples before this one) */
        l[i] -= x;                                      /* (the same off the one, onto the other: the mono kept) */
        r[i] += x;
    }
    for (i = 0; room && i < n; i++) {
        l[i] += rl[i];
        r[i] += rr[i];
    }
    bin.g = g + d;
}
