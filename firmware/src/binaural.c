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
static struct {
    int32_t ls;                  /* the side's low band, Q8 (no dead band on quiet tails) */
    int32_t g;                   /* the amount now, Q15 (0 .. 16384) */
    int32_t d[16];               /* its last 16 samples: the far ear's delay */
    uint32_t w;
} bin;
static void binaural(int32_t *l, int32_t *r, uint32_t n)
{
    int32_t tgt = (int32_t)(sys.binaural & 127u) * 16384 / 127, g = bin.g, d, sg;
    uint32_t i, w = bin.w;
    if (!tgt && !g)
        return;
    if (!g) {                                           /* (from OFF: the filter from silence, the amount from 0) */
        memset(&bin, 0, sizeof bin);
        w = 0;
    }
    d = clamp(tgt - g, -BIN_STEP, BIN_STEP);
    sg = d / (int32_t)(n ? n : 1u);
    for (i = 0; i < n; i++) {
        int32_t x;
        g = i + 1u == n ? bin.g + d : g + sg;
        bin.ls += (int32_t)(((int64_t)((l[i] - r[i]) * 256 - bin.ls) * BIN_LP) >> 15);
        x = bin.d[(w + 16u - BIN_D) & 15u];             /* (the side's low band, 11 samples ago) */
        bin.d[w] = bin.ls >> 8;
        w = (w + 1u) & 15u;
        x = (int32_t)(((int64_t)g * x) >> 15);
        l[i] -= x;                                      /* (the same off the one, onto the other: the mono kept) */
        r[i] += x;
    }
    bin.g = g;
    bin.w = w;
}
