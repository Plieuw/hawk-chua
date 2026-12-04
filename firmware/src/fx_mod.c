/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception
 * MOD FX (FX pressed once: the first FX page): the oscillators moved by a Chua circuit of its own, before the resonators
 * (osc -> MOD FX -> LPG -> resonators -> shimmer: each voice's oscillator before its gate, so the dry too, and
 * what the resonators ring), the circuit the
 * oscillator's knobs set (CHAOS, SHAPE: its alpha and beta), run at the RATE. After the Chua modulation core of the
 * feature/chua-mod-fx branch (ring, tremolo, the rectifier), with a vibrato added.
 *
 *   mfx_mode   1 VIBRATO, 2 RING, 3 TREMOLO, 4 SHIFT +/-, 5 FM (PM) (ALGORITHM; 0 OFF: of before, MIX 0 now). FM:
 *              the voice's sound read from VIBRATO's line at audio rate, moved by the carrier (the note x the RATIO,
 *              its WAVE): phase modulation, FM's sidebands on any oscillator, the CHUA circuit too; MIX the index
 *              (0 .. 6, the same over the keyboard: the swing in samples falls as the carrier rises). SHIFT moves the
 *              spectrum up and down at once by RING's carrier (the note x the RATIO): up on the left, down on the
 *              right, their middle (a ring mod) into the resonators
 *   mfx_rate   KNOB 1: VIBRATO, TREMOLO a note value of the tempo (the BPM or MIDI clock: 4 BARS .. 1/32, dotted and
 *              triplets: a cycle of the circuit each); RING the RATIO to the note (key follow: each resonator's bus
 *              its own circuit at its note x 1/4 .. 24, whole-number ratios, so the sidebands stay harmonic)
 *   mfx_wave   KNOB 2 WAVE (SLEW's place until 2.1.8, SLEW gone): the modulator (VIBRATO, TREMOLO) or the carrier
 *              (RING, SHIFT): the CHUA circuit, or a wave, its shape morphed in steps SINE, SIN>TRI, TRI, TRI>SAW, SAW,
 *              SAW>2SAW, 2xSAW (band-limited: 16 harmonics, one table of 256 a part, made when it changes; no circuit
 *              run then). The depth is the MIX's: the vibrato's sweep ~4 ms, the ring the full carrier
 *   mfx_rect   KNOB 3: the modulator ORIGINAL, FULL-WAVE, HALF + or HALF - (rectified: an octave, sharper)
 *   mfx_mix    KNOB 4: dry .. wet
 */
enum { MF_OFF, MF_VIBRATO, MF_RING, MF_TREMOLO, MF_SHIFT, MF_PM, MF_COUNT };
static const char *const MF_NAME[MF_COUNT] = {"OFF", "VIBRATO", "RING MOD", "TREMOLO", "SHIFT +/-", "FM (PM)"};
#define MF_KEYED(m) ((m) == MF_RING || (m) == MF_SHIFT || (m) == MF_PM)   /* (the carrier at the note x the RATIO) */
static const char *const MF_RECT[4] = {"ORIGINAL", "FULL", "HALF +", "HALF -"};
static const char *const MF_WAVE_NAME[8] = {"CHUA", "SINE", "SIN>TRI", "TRI", "TRI>SAW", "SAW", "SAW>2SAW", "2xSAW"};
#define MF_WLEN 256u                             /* a wave's table (as RING's circuit's cycle, ~256) */

#define MF_VLEN 512u                             /* the vibrato's line (a power of two: ~11.6 ms; at most ~334 used) */
#define MF_CH NVOICE                             /* the channels: the voices (a note each; before their gates) */
#define MF_TINC 16777216u                        /* RING's reference circuit: 2^32 / 256 a sample (~172 Hz) */
#define MF_TMAX 384u                             /* (a cycle at most: then it is closed anyway) */
#define MF_NRATIO 21                             /* (16 up to 8 before 2.1.8: ui.c's mf_ratio_old moves a value saved
                                                  * then to the same ratio now) */
static const char *const MF_RATIO_NAME[MF_NRATIO] = {"1/4", "1/3", "1/2", "2/3", "3/4", "1", "4/3", "3/2", "5/3", "2",
                                                      "5/2", "3", "4", "5", "6", "8", "10", "12", "16", "20", "24"};
static const uint32_t MF_RATIO[MF_NRATIO] = {16384, 21845, 32768, 43691, 49152, 65536, 87381, 98304, 109227, 131072,
                                             163840, 196608, 262144, 327680, 393216, 524288, 655360, 786432,
                                             1048576, 1310720, 1572864};   /* Q16 */
static uint32_t mf_carrier(uint32_t inc, uint32_t ratio)   /* (the note x the ratio, Q32 a sample: at most Nyquist,
                                                  * a high note x 24 held there instead of folding back down) */
{
    uint64_t f = ((uint64_t)inc * MF_RATIO[ratio % MF_NRATIO]) >> 16;
    return f > 0x7FFFFFFFu ? 0x7FFFFFFFu : (uint32_t)f;
}
typedef struct {                                 /* a Hilbert pair's state (SHIFT): two chains of four all-passes */
    int32_t hx[8][2], hy[8][2], hd;
} mf_hil_t;
typedef struct {
    int16_t vl[MF_VLEN];
    mf_hil_t hs, hc;                             /* SHIFT: the sound's analytic pair, the carrier's */
    int32_t sic1, sic2;                          /* (SHIFT: the side's gate, as the voice's: synth.c lpg_side) */
    int32_t sd[CTL];                             /* (SHIFT: the side made this block: voice_mix L -, R +) */
    uint32_t ph;                                 /* RING: its carrier's phase (Q32: a cycle of the part's table) */
    int32_t dc;                                  /* (its rectifier's DC) */
    uint8_t act;                                 /* blocks it goes on after its input stopped (its tail) */
} mf_ch_t;
typedef struct {                                 /* a part's MOD FX (MULTI: A's, B's) */
    chua_t s;                                    /* the modulating circuit */
    int32_t dcl;                                 /* the rectified modulator's DC */
    int32_t m[CTL];                              /* this block's modulator */
    uint32_t vw, vb;                             /* the vibrato's write position, this block's */
    uint32_t mode, n, rect;
    uint32_t ratio;                              /* (RING: the ratio's index) */
    /* RING's carrier: one circuit a part at ~172 Hz (a cycle ~256 samples), each of its cycles (upward through its
     * last cycle's middle) kept as a table, its DC off; the voices read the newest whole one at their note x the
     * ratio: the circuit's own shape, harmonic by construction, at a table read a sample instead of a circuit each */
    chua_t rs;
    int16_t tab[2][MF_TMAX];
    uint16_t tlen[2], tn;
    uint8_t tcur;
    int32_t tsum, tthr, tprev;
    int32_t mix;
    uint8_t on;
    uint8_t wave;                                /* (the WAVE its tables hold: 0 none, the circuit's) */
    uint32_t lph;                                /* (VIBRATO, TREMOLO with a WAVE: its phase) */
} mf_t;
static mf_t mfp[2];
#define mf (mfp[0])                              /* (part A's: the MOD page, the tests) */
static mf_ch_t mf_ch[MF_CH];                     /* (~8 KB: in RAM, the pool is full) */
static struct {                                  /* (the MOD page's pictures) */
    int16_t m[64];                               /* the modulator, slowly: every 256th sample (~0.37 s) */
    int16_t mm[256], x[256];                     /* the modulator and the sound it makes, every 2nd sample (in step) */
    volatile uint32_t w, xw, mw;
    uint32_t c;
} mf_view;

/* the voices of part pp (MULTI: each its half; else all) */
#define MF_LO(pp) (sys.multi ? (pp) * (NVOICE / 2u) : 0u)
#define MF_HI(pp) (sys.multi ? ((pp) + 1u) * (NVOICE / 2u) : NVOICE)
static void mf_reset(mf_t *M, uint32_t pp)
{
    memset(M, 0, sizeof *M);
    memset(&mf_ch[MF_LO(pp)], 0, (MF_HI(pp) - MF_LO(pp)) * sizeof mf_ch[0]);
    M->s.x = C1 / 8;
    M->rs.x = C1 / 8;
}

static uint32_t mf_ratio(void) { return (sys.mfx_rate & 127u) * MF_NRATIO / 128u; }   /* (RING: KNOB 1's ratio) */
#define MF_NDIV 14
static const char *const MF_DIV_NAME[MF_NDIV] = {"4 BARS", "2 BARS", "1 BAR", "1/2", "1/2T", "1/4", "1/4T", "1/8.",
                                                  "1/8", "1/8T", "1/16.", "1/16", "1/16T", "1/32"};
static const uint32_t MF_DIV_CPQ[MF_NDIV] = {4096, 8192, 16384, 32768, 49152, 65536, 98304, 87381, 131072, 196608,
                                             174763, 262144, 393216, 524288};   /* cycles a quarter, Q16 */
static uint32_t mf_div(void) { return (sys.mfx_rate & 127u) * MF_NDIV / 128u; }   /* (VIBRATO, TREMOLO: KNOB 1's) */
static uint32_t arp_bpm_now(void);               /* (arp.c: the tempo, its own or MIDI clock's) */

/* a circuit's step a sample (Q24 time units, split in ns substeps) at inc (Q32 a sample: as a voice's, so a note's inc
 * gives the note) */
static uint32_t mf_steps(uint32_t inc, int32_t *hs, int32_t *ahs, int32_t *bhs)
{
    uint32_t h = (uint32_t)(((uint64_t)inc * (uint32_t)cc.period) >> 24), ns;
    ns = (h + CHUA_HMAX - 1u) / CHUA_HMAX;
    if (ns > CHUA_NSUB) {
        ns = CHUA_NSUB;
        h = CHUA_HMAX * CHUA_NSUB;
    }
    ns = ns < 1u ? 1u : ns;
    *hs = (int32_t)(h / ns);
    *ahs = (int32_t)(((int64_t)cc.alpha * *hs) >> 16);
    *bhs = (int32_t)(((int64_t)cc.beta * *hs) >> 16);
    return ns;
}

static inline int32_t mf_clip(int32_t x) { return x > 32767 ? 32767 : x < -32768 ? -32768 : x; }

/* a WAVE's cycle (1 .. 7) into t[MF_WLEN]: sums of sines (noise.c's table, 16 harmonics at most: no aliasing
 * from the table up to the 16th), neighbours mixed half and half, the peak at 0.6 of full (as the circuit's x) */
static inline int32_t np_sin(uint32_t ph);      /* (noise.c's sine table, Q32 phase -> Q15: shared) */
static int32_t mf_sin(uint32_t i) { return np_sin(i << 24); }   /* sin(2 pi i / 256), Q15 */
static int32_t mf_shape(uint32_t sh, uint32_t i, uint32_t q)   /* (0 SINE, 1 TRI, 2 SAW, 3 2xSAW: Q15 x 16,
                                                  * unnormalised; q: its quadrature, each harmonic a quarter on) */
{
    int32_t a = 0;
    uint32_t k;
    for (k = 1; k <= 16u; k++) {
        int32_t s = mf_sin(k * i + (q ? 64u : 0u));
        if (sh == 0u) return s * 16;
        if (sh == 1u && (k & 1u))                /* (TRI: the odd ones, 1 / k^2, signs alternating) */
            a += ((k >> 1) & 1u ? -s : s) * 16 / (int32_t)(k * k);
        else if (sh == 2u)                       /* (SAW: all, 1 / k) */
            a += s * 16 / (int32_t)k;
        else if (sh == 3u && !(k & 1u))          /* (2xSAW: the even ones: a saw an octave up) */
            a += s * 32 / (int32_t)k;
    }
    return a;
}
static void mf_wave_fill(int16_t *t, int16_t *tq, uint32_t w)   /* (tq: its quadrature, SHIFT's other half) */
{
    static const uint8_t A[8] = {0, 0, 0, 1, 1, 2, 2, 3}, B[8] = {0, 0, 1, 1, 2, 2, 3, 3};
    int32_t pk = 1, v;
    uint32_t i;
    for (i = 0; i < MF_WLEN; i++) {              /* (twice through: the peak, then the table; no buffer, the stack
                                                  * is the audio interrupt's) */
        v = (mf_shape(A[w & 7u], i, 0) + mf_shape(B[w & 7u], i, 0)) / 2;
        pk = v > pk ? v : -v > pk ? -v : pk;
    }
    pk = (int32_t)((19660u << 12) / (uint32_t)pk);   /* (the scale, Q12: no 64-bit divide on this core) */
    for (i = 0; i < MF_WLEN; i++) {
        v = (mf_shape(A[w & 7u], i, 0) + mf_shape(B[w & 7u], i, 0)) / 2;
        t[i] = (int16_t)mf_clip((v * pk) >> 12);
        v = (mf_shape(A[w & 7u], i, 1) + mf_shape(B[w & 7u], i, 1)) / 2;
        tq[i] = (int16_t)mf_clip((v * pk) >> 12);
    }
}

/* a sample of a circuit: stepped, read, rectified (its DC off: dc, k its speed) */
static inline int32_t mf_post(int32_t m, uint32_t rect, int32_t *dc, uint32_t k);
static inline int32_t mf_sample(chua_t *S, uint32_t ns, int32_t hs, int32_t ahs, int32_t bhs, uint32_t rect, int32_t *dc,
                         uint32_t k)
{
    uint32_t j;
    int32_t m;
    for (j = 0; j < ns; j++)
        chua_step(S, hs, ahs, bhs);
    if (chua_out_of_range(S)) {                  /* (as a voice would: started again) */
        S->x = C1 / 8;
        S->y = S->z = 0;
    }
    m = mf_clip(S->x >> 6);                      /* (x: about +-2.5 on the double scroll: Q20 >> 6, +-0.6 of full) */
    return mf_post(m, rect, dc, k);
}
/* a circuit's sample made a modulator: rectified (its DC off: dc, k its speed) */
static inline int32_t mf_post(int32_t m, uint32_t rect, int32_t *dc, uint32_t k)
{
    if (rect || k > 8u) {                        /* the rectifier (and RING always): its DC off, the level made up (a
                                                  * circuit cycling round one scroll is off the middle: a carrier must
                                                  * swing both ways, or the dry comes through) */
        int32_t r2 = rect == 1u ? (m < 0 ? -m : m) : rect == 2u ? (m > 0 ? m : 0) : rect == 3u ? (m < 0 ? m : 0) : m;
        *dc += (r2 - *dc) >> k;
        m = mf_clip(rect == 1u ? (r2 - *dc) * 2 : rect ? (r2 - *dc) * 7 / 4 : (r2 - *dc) * 3 / 2);
    }
    return m;
}

/* part pp's modulator for the block (once a block a part, its sound in sys, before its voices): 1 if MOD FX is on */
static int mf_gen(uint32_t n, uint32_t pp)
{
    mf_t *M = &mfp[pp & 1u];
    int view = !pp;                              /* (the MOD page shows A's) */
    uint32_t mode = sys.mfx_mode % MF_COUNT, rect = (sys.mfx_rect & 127u) >> 5, i;
    int32_t mix = (int32_t)(sys.mfx_mix & 127u) * 258;   /* Q15 (the depth is full: MIX sets how much) */
    {   /* the mod wheel's (or FREE EG's) targets VIBRATO, RING MOD: up, that one, as much as it is up (the page's
         * RATE, WAVE, RECTIFY with it) */
        uint32_t wv = sys.mw_vib & 127u, wr = sys.mw_ringm & 127u;
        if (wv | wr) {
            mode = wv >= wr ? MF_VIBRATO : MF_RING;
            mix = (int32_t)(wv >= wr ? wv : wr) * 258;
        }
    }
    uint32_t ns = 1;
    int32_t hs = 0, ahs = 0, bhs = 0;
    static lvg_t gm[2];                          /* MIX glided (synth.c lv_glide: no step as it is turned, by a CC, the
                                                  * wheel); off once it is down */
    lvg_t *G = &gm[pp & 1u];
    if (mode != MF_OFF && !M->on && !G->v)       /* (coming on: from nothing) */
        G->ok = 1, G->ep = ksm_epoch;
    mix = mode == MF_OFF ? 0 : lv_glide(G, mix);
    if (!mix) {
        G->v = 0;
        if (M->on)
            mf_reset(M, pp);
        return 0;
    }
    if (!M->on) {
        mf_reset(M, pp);
        M->on = 1;
    }
    if (mode != M->mode)                         /* (another mode: the part's channels from silence) */
        memset(&mf_ch[MF_LO(pp)], 0, (MF_HI(pp) - MF_LO(pp)) * sizeof mf_ch[0]);
    M->ratio = mf_ratio();
    M->mode = mode;
    M->mix = mix;
    M->rect = rect;
    M->n = n = n > CTL ? CTL : n;
    {   /* a WAVE: its table (both RING's, read by the voices as the circuit's), made when it changes */
        uint32_t wv = sys.mfx_wave & 7u;
        if (wv && wv != M->wave) {               /* (tab[1]: its quadrature, SHIFT's; RING reads tab[0]) */
            mf_wave_fill(M->tab[0], M->tab[1], wv);
            M->tlen[0] = M->tlen[1] = MF_WLEN;
            M->tcur = 0;
        }
        if (!wv && M->wave) {                    /* (back to the circuit: its cycles from now) */
            M->tn = 0;
            M->tsum = 0;
        }
        M->wave = (uint8_t)wv;
    }
    if (!MF_KEYED(mode)) {                       /* VIBRATO, TREMOLO: one slow circuit for all, at the tempo's note value */
        uint32_t bpm = arp_bpm_now();            /* inc (Q32 a sample) = BPM / 60 x cycles a quarter / 44100 x 2^32 */
        uint32_t inc = (uint32_t)(((uint64_t)(bpm ? bpm : 120u) * MF_DIV_CPQ[mf_div()] * 1623u) >> 16);
        if (M->wave) {                           /* (a WAVE: read at that rate, rectified as the circuit) */
            const int16_t *t = M->tab[0];
            for (i = 0; i < n; i++) {
                uint32_t p = M->lph >> 24, f = M->lph >> 9 & 32767u;
                int32_t m = t[p] + (((t[(p + 1u) & 255u] - t[p]) * (int32_t)f) >> 15);
                M->lph += inc;
                m = mf_post(m, rect, &M->dcl, 12u);
                M->m[i] = m;
                if (!view)
                    continue;
                if (!(mf_view.c++ & 255u))
                    mf_view.m[mf_view.w++ & 63u] = (int16_t)m;
                if (i & 1u)
                    mf_view.mm[mf_view.mw++ & 255u] = (int16_t)m;
            }
            M->vb = M->vw;
            M->vw += n;
            return 1;
        }
        ns = mf_steps(inc, &hs, &ahs, &bhs);
    }
    if (MF_KEYED(mode) && M->wave) {             /* RING, SHIFT with a WAVE: its table, no circuit */
        if (view)
            for (i = 0; i < n; i++)
                if (!(mf_view.c++ & 255u))
                    mf_view.m[mf_view.w++ & 63u] = 0;
    } else if (MF_KEYED(mode)) {                 /* RING, SHIFT: the reference circuit, its cycles into the tables */
        ns = mf_steps(MF_TINC, &hs, &ahs, &bhs);
        for (i = 0; i < n; i++) {
            uint32_t j;
            int32_t x;
            int16_t *t = M->tab[M->tcur ^ 1u];
            for (j = 0; j < ns; j++)
                chua_step(&M->rs, hs, ahs, bhs);
            if (chua_out_of_range(&M->rs)) {
                M->rs.x = C1 / 8;
                M->rs.y = M->rs.z = 0;
            }
            x = mf_clip(M->rs.x >> 6);
            if ((M->tn >= MF_TMAX / 3u && M->tprev < M->tthr && x >= M->tthr) || M->tn >= MF_TMAX) {
                int32_t mean = M->tsum / (int32_t)M->tn;   /* (a cycle closed: its DC off, it is the newest) */
                for (j = 0; j < M->tn; j++)
                    t[j] = (int16_t)mf_clip(t[j] - mean);
                M->tlen[M->tcur ^ 1u] = M->tn;
                M->tcur ^= 1u;
                M->tthr = mean;
                M->tn = 0;
                M->tsum = 0;
                t = M->tab[M->tcur ^ 1u];
            }
            t[M->tn++] = (int16_t)x;
            M->tsum += x;
            M->tprev = x;
            if (view && !(mf_view.c++ & 255u))
                mf_view.m[mf_view.w++ & 63u] = 0;
        }
    } else
        for (i = 0; i < n; i++) {
            int32_t m = mf_sample(&M->s, ns, hs, ahs, bhs, rect, &M->dcl, 12u);
            M->m[i] = m;
            if (!view)
                continue;
            if (!(mf_view.c++ & 255u))
                mf_view.m[mf_view.w++ & 63u] = (int16_t)m;
            if (i & 1u)
                mf_view.mm[mf_view.mw++ & 255u] = (int16_t)m;
        }
    M->vb = M->vw;
    M->vw += n;
    return 1;
}

/* SHIFT's Hilbert pairs (Olli Niemitalo's: ~40 Hz .. 20 kHz 90 degrees apart): a^2 in Q30; out = a (in + out[n-2]) -
 * in[n-2]; path 1's output a sample later */
static const int32_t MF_HA[2][4] = {
    {514752760, 940832443, 1048613677, 1071056671},   /* 0.6923878^2 .. 0.9987488452737^2 */
    {173686865, 787083823, 1015061512, 1063647745},   /* 0.4021921162426^2 .. 0.9952884791278^2 */
};
static inline int32_t mf_ap(int32_t (*x)[2], int32_t (*y)[2], const int32_t *a, int32_t in)
{
    uint32_t k;
    for (k = 0; k < 4u; k++) {
        int32_t o = (int32_t)(((int64_t)a[k] * (in + y[k][1])) >> 30) - x[k][1];
        x[k][1] = x[k][0];
        x[k][0] = in;
        y[k][1] = y[k][0];
        y[k][0] = o;
        in = o;
    }
    return in;
}
static inline void mf_hilbert(mf_hil_t *H, int32_t v, int32_t *re, int32_t *im)
{
    int32_t a = mf_ap(H->hx, H->hy, MF_HA[0], v), b = mf_ap(H->hx + 4, H->hy + 4, MF_HA[1], v);
    *re = H->hd;
    H->hd = a;
    *im = b;
}

/* a channel (ch: a voice, its oscillator before the gate) moved, in place: VIBRATO, TREMOLO by the block's modulator,
 * RING by its own circuit at inc (its note's, Q32 a sample) x the RATIO; view: the voice the screen traces (both cores
 * render voices: only that one writes the MOD page's trace) */
#ifndef MF_QSIGN
#define MF_QSIGN (-1)                            /* (the table's quadrature against the Hilbert pair's: tests/basis) */
#endif
static void mf_apply(const mf_t *M, uint32_t ch, int32_t *w, uint32_t n, uint32_t inc, int view)
{
    mf_ch_t *C = &mf_ch[ch];
    uint32_t i, any = 0, mode = M->mode;
    int32_t mix = M->mix;
    if (!M->on)
        return;
    n = n > M->n ? M->n : n;
    for (i = 0; i < n && !any; i++)
        any = w[i] != 0;
    if (any)
        C->act = 4;                              /* (4 blocks of tail: past the vibrato's longest delay) */
    else if (!C->act)
        return;                                  /* (silent and done: nothing to move) */
    else if (!--C->act) {
        memset(C, 0, sizeof *C);                 /* (its tail out: from silence next time) */
        return;
    }
    /* (a loop a mode: nothing decided per sample) */
    if (mode == MF_SHIFT) {                      /* SHIFT +/-: the sound's spectrum moved up by the carrier (the part's
                                                  * newest circuit cycle at the note x the ratio) and down by it at once:
                                                  * the middle (their sum, a ring mod) on, the side (up - down) into
                                                  * C->sd: up on the left, down on the right */
        uint32_t rect = M->rect, L = M->tlen[M->tcur], f = mf_carrier(inc, M->ratio);
        const int16_t *t = M->tab[M->tcur];
        int32_t plain = !rect;
        if (M->wave && !rect) {   /* (a WAVE: its quadrature from its table, not from a Hilbert pair
                                                  * of its own: half the work) */
            const int16_t *tq = M->tab[1];
            for (i = 0; i < n; i++) {
                uint32_t i0 = C->ph >> 24, i1 = (i0 + 1u) & 255u;
                int32_t fr = (int32_t)(C->ph >> 9 & 32767u), x = w[i], xr, xi, mid, side;
                int32_t mr = (t[i0] + (((t[i1] - t[i0]) * fr) >> 15)) * 3;      /* (x 3/2 as mf_post, x 2 as below) */
                int32_t mi = (tq[i0] + (((tq[i1] - tq[i0]) * fr) >> 15)) * 3;
                C->ph += f;
                if (view && (i & 1u))
                    mf_view.mm[mf_view.mw++ & 255u] = (int16_t)mf_clip(mr / 2);
                mf_hilbert(&C->hs, x, &xr, &xi);
                mid = (int32_t)(((int64_t)xr * mr) >> 15);
                side = (int32_t)((MF_QSIGN * (int64_t)xi * mi) >> 15);
                w[i] = x + (int32_t)(((int64_t)(mid - x) * mix) >> 15);
                C->sd[i] = (int32_t)(((int64_t)side * mix) >> 15);
            }
            return;
        }
        for (i = 0; i < n; i++) {
            int32_t x = w[i], m = 0, xr, xi, mr, mi, mid, side;
            if (L) {
                uint32_t pos = (uint32_t)(((uint64_t)C->ph * L) >> 16), i0 = pos >> 16, i1 = i0 + 1u >= L ? 0u : i0 + 1u;
                m = t[i0] + (((t[i1] - t[i0]) * (int32_t)(pos >> 1 & 32767u)) >> 15);
            }
            C->ph += f;
            m = plain ? mf_clip(m * 3 / 2) : mf_post(m, rect, &C->dc, 10u);   /* (plain: the table's DC is off
                                                  * already, no rectifier: mf_post's level only) */
            if (view && (i & 1u))
                mf_view.mm[mf_view.mw++ & 255u] = (int16_t)m;
            mf_hilbert(&C->hs, x, &xr, &xi);
            mf_hilbert(&C->hc, m * 2, &mr, &mi);
            mid = (int32_t)(((int64_t)xr * mr) >> 15);           /* ((up + down) / 2) */
            side = (int32_t)(-((int64_t)xi * mi) >> 15);         /* ((up - down) / 2) */
            w[i] = x + (int32_t)(((int64_t)(mid - x) * mix) >> 15);
            C->sd[i] = (int32_t)(((int64_t)side * mix) >> 15);
        }
    } else if (mode == MF_RING) {                       /* x times the carrier (x 2: its swing about full): the part's newest
                                                  * cycle of the circuit read at the note x the ratio */
        uint32_t rect = M->rect, L = M->tlen[M->tcur], f = mf_carrier(inc, M->ratio);
        const int16_t *t = M->tab[M->tcur];
        int32_t plain = !rect;
        for (i = 0; i < n; i++) {
            int32_t x = w[i], m = 0, wet;
            if (L) {
                uint32_t pos = (uint32_t)(((uint64_t)C->ph * L) >> 16), i0 = pos >> 16, i1 = i0 + 1u >= L ? 0u : i0 + 1u;
                m = t[i0] + (((t[i1] - t[i0]) * (int32_t)(pos >> 1 & 32767u)) >> 15);
            }
            C->ph += f;
            m = plain ? mf_clip(m * 3 / 2) : mf_post(m, rect, &C->dc, 10u);   /* (plain: the table's DC is off
                                                  * already, no rectifier: mf_post's level only) */
            if (view && (i & 1u))
                mf_view.mm[mf_view.mw++ & 255u] = (int16_t)m;
            wet = (int32_t)(((int64_t)x * m) >> 14);
            w[i] = x + (int32_t)(((int64_t)(wet - x) * mix) >> 15);
        }
    } else if (mode == MF_PM) {                  /* FM (PM): the line read late by D + D x the carrier, D = index /
                                                  * (2 pi f): the same index over the keyboard (at most 240 samples) */
        uint32_t p = M->vb, L = M->tlen[M->tcur], f = mf_carrier(inc, M->ratio);
        const int16_t *t = M->tab[M->tcur];
        int16_t *vl = C->vl;
        uint32_t fk = f >> 10, k = fk ? 32043100u / fk : 0xFFFFFFFFu;   /* (no 64-bit divide on this core: Q8 samples
                                                  * = mix / 32767 x 6 x 2^32 / (2 pi f) x 256, as mix x k / 1024) */
        uint64_t d8 = ((uint64_t)(uint32_t)mix * k) >> 10;
        uint32_t dq = d8 > 240u * 256u ? 240u * 65536u : (uint32_t)d8 << 8;   /* (Q16) */
        uint32_t c16 = dq + 2u * 65536u;          /* (the middle: past the swing, the line read never ahead) */
        for (i = 0; i < n; i++, p++) {
            int32_t x = w[i], m = 0, a0, a1;
            uint32_t d16, di, fr;
            if (L) {
                uint32_t pos = (uint32_t)(((uint64_t)C->ph * L) >> 16), i0 = pos >> 16, i1 = i0 + 1u >= L ? 0u : i0 + 1u;
                m = t[i0] + (((t[i1] - t[i0]) * (int32_t)(pos >> 1 & 32767u)) >> 15);
            }
            C->ph += f;
            m = mf_clip(m * 5 / 3);              /* (the tables' 0.6 to full) */
            if (view && (i & 1u))
                mf_view.mm[mf_view.mw++ & 255u] = (int16_t)m;
            d16 = (uint32_t)((int64_t)c16 + (((int64_t)dq * m) >> 15));
            di = d16 >> 16;
            fr = d16 >> 1 & 32767u;
            vl[p & (MF_VLEN - 1u)] = (int16_t)mf_clip(x);
            a0 = vl[(p - di) & (MF_VLEN - 1u)];
            a1 = vl[(p - di - 1u) & (MF_VLEN - 1u)];
            w[i] = a0 + (((a1 - a0) * (int32_t)fr) >> 15);
        }
    } else if (mode == MF_VIBRATO) {             /* the line read late by 4 ms +- up to 3.6 ms (linear in between) */
        uint32_t p = M->vb;
        int16_t *vl = C->vl;
        for (i = 0; i < n; i++, p++) {
            int32_t x = w[i], a0, a1, wet;
            uint32_t d16 = (uint32_t)(176 * 65536 + M->m[i] * 316), di = d16 >> 16, fr = d16 >> 1 & 32767u;
            vl[p & (MF_VLEN - 1u)] = (int16_t)mf_clip(x);
            a0 = vl[(p - di) & (MF_VLEN - 1u)];
            a1 = vl[(p - di - 1u) & (MF_VLEN - 1u)];
            wet = a0 + (((a1 - a0) * (int32_t)fr) >> 15);
            w[i] = x + (int32_t)(((int64_t)(wet - x) * mix) >> 15);
        }
    } else                                       /* TREMOLO: the level dipped by the slow circuit */
        for (i = 0; i < n; i++) {
            int32_t x = w[i], wet = (int32_t)(((int64_t)x * (16384 + (M->m[i] >> 1))) >> 15);
            w[i] = x + (int32_t)(((int64_t)(wet - x) * mix) >> 15);
        }
}

static void mf_scope(const int32_t *s, uint32_t n)   /* (what it made: the MOD page's lower trace) */
{
    uint32_t i;
    for (i = 1; i < n; i += 2)
        mf_view.x[mf_view.xw++ & 255u] = (int16_t)mf_clip(s[i]);
}

static void mf_block(int32_t *w, uint32_t n)     /* (one channel at A 440, the block's modulator with it: the tests) */
{
    if (mf_gen(n, 0))
        mf_apply(&mfp[0], 0, w, n, 42852281u, 1);
}
