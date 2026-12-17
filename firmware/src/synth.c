/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* CHUA: a synth whose oscillator is Chua's circuit, the simplest electronic circuit that is chaotic.
 *
 * The circuit: two capacitors (C1, C2), an inductor (L), a resistor (R) and one nonlinear element, the Chua diode
 * (a negative resistance, piecewise linear). Its three state variables, made dimensionless:
 *   x  the voltage over C1        dx/dt = alpha (y - x - g(x))
 *   y  the voltage over C2        dy/dt = x - y + z
 *   z  the current through L      dz/dt = -beta y
 * g(x): slope M0 inside |x| < 1, M1 out to |x| < E2, M2 beyond (the op-amps that make the diode saturate there: every
 * setting stays bounded, as in a real circuit). The two outer equilibria at x = +-1.5 are spirals; the energy the
 * diode pumps in near x = 0 throws the state from one to the other.
 *
 * The sound: each voice is its own circuit. Pitch is the circuit's time scale: the solver advances the circuit by
 * h = f_note * period / FS per sample, where period is the time of one rotation around an equilibrium in that regime
 * (measured offline: chua_tables.h), so a note sounds at its pitch whatever the regime. The output is a blend of x, y
 * and z (OUTPUT), each normalised by its RMS in that regime (the tables again), then a DC blocker (x sits at +-1.5
 * while it spirals around one equilibrium) and the envelope.
 *
 *   CHAOS   (0..127) alpha, laid on the regimes found for each SHAPE (tools/gen_chua_tables.c):
 *           0 a clean limit cycle, 32 period 2, 48 the spiral (one scroll, chaotic), 60 the double scroll,
 *           112 the boundary crisis, then the large outer cycle of the saturated circuit
 *   SHAPE   (0..127) beta 10..34: low = slow, round spirals; high = tight, fast ones (and more of them per scroll)
 *   OUTPUT  (0..127) X, X+Y, Y, Y+Z, Z: x is the scroll switching (deep, noisy), y the bright spiral, z the round one
 *
 * Solver: the midpoint method (RK2) in Q20 fixed point (the state; +-2048), substeps of at most CHUA_HMAX time units
 * (the outer diode segment is stiff: alpha * (1 + M2) ~ 60), at most CHUA_NSUB per sample: very high notes stop
 * rising instead of going unstable. A voice that leaves the circuit's range anyway is restarted.
 * Display: chua_trace (a ring of x, y, z) follows the newest voice, or a "ghost" circuit that runs at the current
 * settings when nothing plays (it also seeds new voices with a state on the attractor).
 *
 *   synth_note_on(note, vel)    start a note (MIDI note number, velocity 1..127)
 *   synth_note_off(note)        release every voice playing that note
 *   synth_all_off()             release all; synth_kill() silence at once
 *   synth_render(out, n)        n stereo frames, Q15, interleaved L R (written) */
#include "chua_tables.h"

/* ------------------------------------------------------------ circuit --- */
#define CQ 20                                    /* the state: Q20 */
#define C1 (1 << CQ)                             /* 1.0 */
#define CHUA_M0 (-74898)                         /* -8/7, Q16 */
#define CHUA_M1 (-46811)                         /* -5/7, Q16 */
#define CHUA_M2 (131072)                         /*  2.0, Q16 */
#define CHUA_E2 (3 * C1)                         /* the second breakpoint */
#define CHUA_G1 ((int32_t)(((int64_t)CHUA_M0 * C1) >> 16))                       /* g(1) */
#define CHUA_G2 (CHUA_G1 + (int32_t)(((int64_t)CHUA_M1 * (CHUA_E2 - C1)) >> 16))  /* g(E2) */
#define CHUA_HMAX 335544u                        /* 0.02 time units, Q24: the longest substep */
#define CHUA_NSUB 4u                             /* substeps per sample at most */
#define CHUA_LIMIT (16 * C1)                     /* |x|, |y| (|z|: 4x) beyond this: restart the voice (the outer cycle
                                                  * reaches |x| 4.5, |y| 5, |z| 27 at SHAPE 127) */
#define CHUA_TRACE_DT 419430u                    /* 0.025 time units (Q24) between trace points */

typedef struct { int32_t x, y, z; } chua_t;

static inline int32_t chua_g(int32_t x)          /* the Chua diode */
{
    int32_t a = x < 0 ? -x : x, g;
    if (a < C1)
        return (int32_t)(((int64_t)CHUA_M0 * x) >> 16);
    if (a < CHUA_E2)
        g = CHUA_G1 + (int32_t)(((int64_t)CHUA_M1 * (a - C1)) >> 16);
    else
        g = CHUA_G2 + (int32_t)(((int64_t)CHUA_M2 * (a - CHUA_E2)) >> 16);
    return x < 0 ? -g : g;
}

/* one substep of hs time units; ahs = alpha * hs, bhs = beta * hs (all Q24) (the state in locals: in registers) */
static inline void chua_step(chua_t *s, int32_t hs, int32_t ahs, int32_t bhs)
{
    int32_t x = s->x, y = s->y, z = s->z, dx, dy, dz, mx, my, mz;
    dx = (int32_t)(((int64_t)ahs * (y - x - chua_g(x))) >> 24);   /* k1 */
    dy = (int32_t)(((int64_t)hs * (x - y + z)) >> 24);
    dz = (int32_t)(((int64_t)-bhs * y) >> 24);
    mx = x + dx / 2;                                              /* the midpoint */
    my = y + dy / 2;
    mz = z + dz / 2;
    s->x = x + (int32_t)(((int64_t)ahs * (my - mx - chua_g(mx))) >> 24);   /* k2 */
    s->y = y + (int32_t)(((int64_t)hs * (mx - my + mz)) >> 24);
    s->z = z + (int32_t)(((int64_t)-bhs * my) >> 24);
}

/* The saturated circuit's outer cycle coexists with the inner attractors: once a circuit is on it (CHAOS turned up into
 * OUTER), turning CHAOS down would leave it there. Below OUTER a state on it (|y| > 2: the inner attractors stay
 * within |y| < 0.6) is moved back inside, as switching the real circuit off and on would. */
#define CHUA_Y_OUTER (2 * C1)
static int chua_on_outer(const chua_t *s) { return s->y > CHUA_Y_OUTER || s->y < -CHUA_Y_OUTER; }

static int chua_out_of_range(const chua_t *s)
{
    return s->x > CHUA_LIMIT || s->x < -CHUA_LIMIT || s->y > CHUA_LIMIT || s->y < -CHUA_LIMIT ||
           s->z > 4 * CHUA_LIMIT || s->z < -4 * CHUA_LIMIT;
}

/* ------------------------------------------------- the knobs' circuit --- */
enum { REG_CYCLE, REG_PERIOD2, REG_SPIRAL, REG_DOUBLE, REG_OUTER, REG_COUNT };
static const char *const REG_NAME[REG_COUNT] = {"CYCLE", "PERIOD 2", "SPIRAL", "SCROLL", "OUTER"};
static uint32_t chua_regime(uint32_t chaos)      /* what the CHAOS knob's position is (the tables' landmarks) */
{
    return chaos < 32u ? REG_CYCLE : chaos < 48u ? REG_PERIOD2 : chaos < 60u ? REG_SPIRAL :
           chaos < 112u ? REG_DOUBLE : REG_OUTER;
}
static int32_t chua_beta_q16(uint32_t shape) { return (10 << 16) + (int32_t)(shape * (24u << 16) / 127u); }

/* a table at (SHAPE, CHAOS), both Q8 (the knobs smoothed: between their steps too): bilinear */
static int32_t chua_lookup(const int32_t *t, uint32_t shape, uint32_t chaos)
{
    uint32_t rq = shape * (CHUA_NB - 1u) / 127u, r = rq >> 8, rf = rq & 255u;
    uint32_t c = chaos >> 11, cf = (chaos >> 3) & 255u;        /* 8 knob steps per column, cf /256 */
    const int32_t *a = t + r * CHUA_NK + c, *b = r + 1u < CHUA_NB ? a + CHUA_NK : a;
    int32_t top = a[0] + (int32_t)(((int64_t)(a[1] - a[0]) * cf) >> 8);
    int32_t bot = b[0] + (int32_t)(((int64_t)(b[1] - b[0]) * cf) >> 8);
    return top + (int32_t)(((int64_t)(bot - top) * rf) >> 8);
}
static int32_t chua_lookup16(const uint16_t *t, uint32_t shape, uint32_t chaos)
{
    int32_t tmp[2][2];
    uint32_t rq = shape * (CHUA_NB - 1u) / 127u, r = rq >> 8, rf = rq & 255u, c = chaos >> 11, cf = (chaos >> 3) & 255u;
    uint32_t r1 = r + 1u < CHUA_NB ? r + 1u : r;
    tmp[0][0] = t[r * CHUA_NK + c]; tmp[0][1] = t[r * CHUA_NK + c + 1u];
    tmp[1][0] = t[r1 * CHUA_NK + c]; tmp[1][1] = t[r1 * CHUA_NK + c + 1u];
    tmp[0][0] += ((tmp[0][1] - tmp[0][0]) * (int32_t)cf) >> 8;
    tmp[1][0] += ((tmp[1][1] - tmp[1][0]) * (int32_t)cf) >> 8;
    return tmp[0][0] + (((tmp[1][0] - tmp[0][0]) * (int32_t)rf) >> 8);
}

/* the per-block circuit for the knobs as they are now */
static struct {
    uint8_t chaos, shape, output, valid;         /* (the knobs rounded: chua_regime) */
    int32_t chq, shq, oq;                        /* as smoothed, Q8 */
    int32_t alpha, beta, period;                 /* Q16 */
    int32_t gx, gy, gz;                          /* output gains: Q20 state -> Q15, x2^12 (see synth_render) */
} cc;
#define CHUA_LEVEL 7000                          /* each component's RMS in the output (Q15): about -13 dBFS */

/* the knobs, smoothed (KNOB 1..4 of HOME: the circuit's CHAOS, SHAPE, OUTPUT and RING; noise.c: X, Y, LEVEL): a knob's
 * step (1/127) glides over ~12 ms in 1/256ths of a step, a block at a time, as a pot does: no zipper noise while it is
 * turned. Per part (MULTI). A preset's change (made in silence: the duck) and a first use take the value at once */
static struct { int32_t v[5]; uint8_t ep, ok; } ksm[4];   /* (a part's: MULTI's four at most) */   /* (v[4]: the GATE's SUSTAIN) */
static volatile uint8_t ksm_epoch;               /* (+1 while the output is ducked: everything snaps) */
static int32_t ksm_glide(int32_t *s, uint32_t knob, int snap)   /* -> Q8 0 .. 127 x 256 */
{
    int32_t t = (int32_t)((knob & 127u) << 8), d = t - *s;
    if (snap || (d < 24 && d > -24))
        *s = t;
    else
        *s += d / 16;
    return *s;
}
/* a level glided the same way (a mix, a gain: their CCs and knobs, the mod wheel, FREE EG on them): per block 1/8 of
 * the way (~6 ms), through the block a straight line from where it was (lv_ramp): no step left to click */
typedef struct { int32_t v, from; uint8_t ep, ok; } lvg_t;
static int32_t lv_glide(lvg_t *g, int32_t t)     /* -> the value at the block's end; g->from: at its start */
{
    int32_t d = t - g->v;
    if (!g->ok || g->ep != ksm_epoch) {          /* (a first use, a change made in silence: at once) */
        g->ok = 1;
        g->ep = ksm_epoch;
        g->v = t;
        d = 0;
    }
    g->from = g->v;
    if (d < 64 && d > -64)
        g->v = t;
    else
        g->v += d / 8;
    return g->v;
}
static int ksm_snap(uint32_t part)
{
    int r = !ksm[part].ok || ksm[part].ep != ksm_epoch;
    ksm[part].ok = 1;
    ksm[part].ep = ksm_epoch;
    return r;
}

static void chua_params_q(int32_t chq, int32_t shq, int32_t oq)
{
    int32_t wx, wy, wz, rx, ry, rz;
    uint32_t chaos = (uint32_t)chq, shape = (uint32_t)shq;
    if (cc.valid && cc.chq == chq && cc.shq == shq && cc.oq == oq)
        return;
    cc.chq = chq;
    cc.shq = shq;
    cc.oq = oq;
    cc.chaos = (uint8_t)((chq + 128) >> 8);
    cc.shape = (uint8_t)((shq + 128) >> 8);
    cc.output = (uint8_t)((oq + 128) >> 8);
    cc.valid = 1;
    cc.alpha = chua_lookup(&CHUA_ALPHA[0][0], shape, chaos);
    cc.period = chua_lookup(&CHUA_PERIOD[0][0], shape, chaos);
    cc.beta = (10 << 16) + shq * 6144 / 127;     /* (chua_beta_q16, Q8 SHAPE) */
    /* OUTPUT 0 X, 32 X+Y, 64 Y, 96 Y+Z, 127 Z: weights /256, a constant sum */
    wx = 256 - (oq >> 6);
    wx = wx < 0 ? 0 : wx;
    wz = (oq >> 6) - 256;
    wz = wz < 0 ? 0 : wz > 256 ? 256 : wz;
    wy = 256 - wx - wz;
    rx = chua_lookup16(&CHUA_RMS[0][0][0], shape, chaos);
    ry = chua_lookup16(&CHUA_RMS[1][0][0], shape, chaos);
    rz = chua_lookup16(&CHUA_RMS[2][0][0], shape, chaos);
    /* out_q15 = state / 2^20 * LEVEL / rms * w / 256 = (state_q20 >> 8) * g >> 12 with g = LEVEL / rms * w / 256
     * (rms in CHUA_RMS_Q). 32-bit only (no 64-bit division on the target): LEVEL * 1024 < 2^23 */
    cc.gx = (int32_t)(((uint32_t)(CHUA_LEVEL * CHUA_RMS_Q) / (uint32_t)(rx < 16 ? 16 : rx) * (uint32_t)wx) >> 8);
    cc.gy = (int32_t)(((uint32_t)(CHUA_LEVEL * CHUA_RMS_Q) / (uint32_t)(ry < 16 ? 16 : ry) * (uint32_t)wy) >> 8);
    cc.gz = (int32_t)(((uint32_t)(CHUA_LEVEL * CHUA_RMS_Q) / (uint32_t)(rz < 16 ? 16 : rz) * (uint32_t)wz) >> 8);
}
static void chua_params(void)                    /* the knobs as they are (at once) */
{
    chua_params_q((int32_t)((sys.chaos & 127u) << 8), (int32_t)((sys.shape & 127u) << 8), (int32_t)((sys.output & 127u) << 8));
}
/* ANALOG (sys.analog, GLO's SOUND page, KNOB 4): every value a little off, as in an analog synth where no two voice
 * cards are alike, from INITIAL (0: exactly as set) to ANALORD (127). Each voice its own small offsets (its pitch, its
 * envelope's speed, its gate's cutoff, its level, its place, a noise program's X and Y) and at each note a little more
 * at random (its pitch); each part's circuit (CHAOS, SHAPE, OUTPUT) and each resonator (its tuning, BRIGHTNESS,
 * DAMPING) its own. The tables are the knob at 32 (ANALOG's); 127 four times as much, the note's pitch +-10 cents more */
static const int16_t AN_CENT[4] = {95, -114, 38, -57};   /* the pitch, Q16 (~38 a cent): +2.5 -3 +1 -1.5 cents */
static const int16_t AN_TIME[4] = {15, -13, 8, -18};     /* the envelope's speed, Q8 of 256: +6 -5 +3 -7 % */
static const int8_t AN_CUT[4] = {3, -2, 1, -4};          /* the gate's cutoff (of 255 steps) */
static const int8_t AN_AMP[4] = {5, -7, 2, -4};          /* the level, Q8 of 256 */
static const int16_t AN_PAN[4] = {700, -500, -900, 400}; /* its place, Q15 */
static const int16_t AN_NX[4] = {300, -250, 150, -350}, AN_NY[4] = {-200, 350, -300, 120};   /* X, Y (Q15) */
static const int16_t AN_CIRC[4][3] = {{90, -60, 40}, {-70, 80, -50}, {40, 70, -80}, {-50, -40, 60}};   /* each part's CHAOS, SHAPE, OUTPUT (Q8 of a step) */
static const int16_t AN_RZ[4][3] = {{30, 250, -200}, {-45, -300, 150}, {20, 180, 260}, {-25, -150, -120}};
                                                 /* each resonator's tuning (Q16), BRIGHTNESS, DAMPING (of 65532) */
static inline int32_t an_of(int32_t x)           /* a table's offset at the knob: x 0 .. 4 (32: x 1) */
{
    return x * (int32_t)(sys.analog & 127u) / 32;
}
static void chua_params_part(uint32_t part, int snap)   /* the knobs smoothed (synth_render, a block) */
{
    int32_t *v = ksm[part & 3u].v;
    int32_t c = ksm_glide(&v[0], sys.chaos, snap), s = ksm_glide(&v[1], sys.shape, snap), o = ksm_glide(&v[2], sys.output, snap);
    if (sys.analog) {                            /* (ANALOG: each part's circuit a little off) */
        c = clamp(c + an_of(AN_CIRC[part & 3u][0]), 0, 127 << 8);
        s = clamp(s + an_of(AN_CIRC[part & 3u][1]), 0, 127 << 8);
        o = clamp(o + an_of(AN_CIRC[part & 3u][2]), 0, 127 << 8);
    }
    chua_params_q(c, s, o);
}

/* --------------------------------------------------------------- trace --- */
#define TRACE_N 1024u                            /* a power of two */
static struct {
    int16_t x[TRACE_N], y[TRACE_N], z[TRACE_N];  /* Q8 (the state >> 12) */
    volatile uint32_t w;                         /* points written (the audio ISR only) */
    volatile int8_t voice;                       /* whose: a voice, or -1 the ghost */
} chua_trace;
static void trace_put(const chua_t *s)
{
    uint32_t i = chua_trace.w & (TRACE_N - 1u);
    chua_trace.x[i] = (int16_t)(s->x >> 12);
    chua_trace.y[i] = (int16_t)(s->y >> 12);
    chua_trace.z[i] = (int16_t)(s->z >> 12);
    RING_PUBLISH();
    chua_trace.w++;
}

/* --------------------------------------------------------------- voices --- */
static const uint32_t NOTE_INC_TOP[12] = {   /* phase increment (2^32 per cycle) of notes 120..131 */
    815363807u, 863847862u, 915214929u, 969636441u, 1027294024u, 1088380105u,
    1153098554u, 1221665363u, 1294309365u, 1371273005u, 1452813141u, 1539201906u,
};
static uint32_t note_inc(uint32_t note)      /* the note's frequency / FS, Q32 */
{
    if (note > 127u)
        note = 127u;
    uint32_t inc = NOTE_INC_TOP[note % 12u] >> (10u - note / 12u);
    return sys.tune432 ? (uint32_t)(((uint64_t)inc * 64346u) >> 16) : inc;   /* (A 432: x 432 / 440) */
}

/* ---- the envelope and the low pass gate (lpg_tables.h: tools/gen_lpg_tables.py)
 * ADSR: a linear attack, then an exponential fall towards the sustain level (DECAY), held there while the note is,
 * an exponential RELEASE. The ADSR drives a low pass gate as a vactrol does: its control follows the envelope, fast
 * up (~2 ms) and slower down (~30 ms), and sets both the gate's level and its filter's cutoff (25 Hz .. 15 kHz,
 * exponential). The filter is a resonant state-variable low pass (zero-delay feedback, Simper's form: stable at any
 * cutoff and resonance) with the circuit going in after the gate's level, so with RING up it rings: a ping as the
 * gate opens, and a tail that rings on after the note (TAIL) until the filter is quiet. */
#include "lpg_tables.h"
#define ENV_MAX (1u << 30)
enum { ST_OFF, ST_ATTACK, ST_SUSTAIN, ST_RELEASE, ST_TAIL };   /* (ST_SUSTAIN: the decay towards the sustain level) */
#define LPG_RISE 189813u                         /* the control's one-pole coefficients (Q24): ~2 ms up, */
#define LPG_FALL 12672u                          /* ~30 ms down: 1 - exp(-1 / (t FS)) */
#define LPG_EVERY 8u                             /* frames between filter coefficient updates (0.18 ms) */
#define LPG_QUIET 8192                           /* the TAIL ends when the filter's states are below this (Q23: -60 dB) */
typedef struct {
    chua_t s;
    uint32_t inc;                /* the note's frequency / FS, Q32 (bent: inc0 x the part's pitch bend) */
    uint32_t inc0;               /* the note's own */
    uint32_t env;                /* the ADSR, 0..ENV_MAX */
    uint32_t ctl;                /* the gate's control (the vactrol), 0..ENV_MAX */
    uint32_t age;                /* started at (voice clock): the oldest is stolen first */
    int32_t dc;                  /* the DC blocker's state (Q15 << 8) */
    int32_t hp1, hp2;            /* the circuit's high-pass under the note (Q15 << 8) */
    uint32_t amph;               /* FREE EG AUDIO: its loop's phase (Q32) */
    int32_t ic1, ic2;            /* the filter's states (Q23) */
    int32_t a1, a2, a3;          /* its coefficients for the cutoff now (Q28) */
    uint32_t trace_t;            /* time since its last trace point (Q24) */
    uint16_t amp;                /* velocity, Q15 */
    uint8_t note, stage, fresh;  /* fresh: the DC blocker starts at the first sample */
    uint8_t key;                 /* the note as played (note: as it sounds, the sound's octave on it) */
    uint8_t part;                /* MULTI: the part it plays (0 A: sys; 1 .. 3 B .. D: part_snd) */
    uint8_t lpg_n;               /* frames until the next coefficient update */
    uint8_t vbr, vfm;            /* velocity on the sound (EDIT): taken off the gate's opening, the FM depth, /255 (0: none) */
    uint8_t vdc, vsu;            /* ... a soft note's DECAY faster (x 1 + vdc/64), its SUSTAIN lower (x 1 - vsu/256) */
    uint8_t osc;                 /* the oscillator its state belongs to (sys.osc when it started; a change restarts it) */
    uint8_t rz;                  /* the FX resonator it feeds (resonator.c: the one tuned to its note) */
    int16_t pan;                 /* its place in the stereo field at BASIS 127, Q15 (- left): its seat (KARMA: its own) */
    int32_t orb;                 /* ORBIT: its picture's slow movement, Q15 (- left): the circuit's x low-passed (the
                                  * scroll it is on), a noise program a slow random drift */
    uint32_t orng, ocnt;         /* (the drift's random numbers, blocks to its next target) */
    int32_t otgt;
    int32_t apx[4][2], apy[4][2];   /* ORBIT: its four all-passes' last ins and outs */
    uint16_t an_t;               /* ANALOG: its envelope's speed, Q8 (0: as set) */
    int8_t an_c;                 /* ANALOG: its gate's cutoff, steps of the table (0: as set) */
    int32_t gl, gls;             /* GLIDE (MONO's): how far the pitch still is from the note, octaves Q16, and its step a
                                  * block (synth_render: to 0 in the note value set, at the tempo) */
} voice_t;
static voice_t voice[NVOICE];
/* velocity on the sound (the EDIT page's KNOB 3): what a soft note changes, alone and in combinations */
enum { VT_BRIGHT = 1, VT_SWEEP = 2, VT_DECAY = 4, VT_SUS = 8 };
static const uint8_t VEL_TO_MASK[] = {0, VT_BRIGHT, VT_SWEEP, VT_BRIGHT | VT_SWEEP, VT_DECAY, VT_SUS, VT_DECAY | VT_SUS,
                                      VT_BRIGHT | VT_DECAY, VT_BRIGHT | VT_DECAY | VT_SUS, VT_SWEEP | VT_DECAY,
                                      VT_BRIGHT | VT_SUS, 15};
#define VEL_TO_N (sizeof VEL_TO_MASK / sizeof VEL_TO_MASK[0])
#define NP_COUNT 32                              /* the noise programs (noise.c, included below; the last: BIG BANG,
                                                  * PIANO) */
static void np_start(uint32_t k, uint32_t seed);
static uint32_t rz_assign(uint32_t note, uint32_t vel);
/* BASIS: each of the four voices has its own place (left, right, half left, half right), always the same, and the
 * notes cycle through the voices (a new note takes the next free one); BASIS scales the places, held notes too. The
 * pan law is a balance: the far side turned down, the centre at full level (BASIS 0: the mono output as it was, bit
 * for bit) */
/* BASIS: the seats, an orchestra's: twelve places across the field, each new note the next seat (the players in
 * turn, whichever voice plays it): by the golden ratio, so that notes one after another sit far apart and the seats
 * fill the field evenly (frac(k 0.618), k = 1 .. 12, to -1 .. 1) */
#define NSEAT 12u
static const int16_t SEAT_PAN[NSEAT] = {7735, -17297, 23206, -1826, -26858, 13644, -11387, 29115, 4083, -20949, 19554,
                                        -32767};
static uint32_t seat_next;                       /* the seat the next note takes */
/* ORBIT: the pan also follows the voice's picture: the circuit's x (the double scroll's two lobes: left and right),
 * low-passed to ~7 Hz, or for a noise program (whose picture is noise) a drift to a new random place every ~0.2 s;
 * ORBIT how far (added to BASIS's place, together at most full left / right). The resonators follow their voices */
/* LIGHT: only where the CPU cannot keep up at all, as in a browser's emulated FM-1 at a low clock (a real FM-1 never
 * gets there: its halves are always in time): audio.c raises it after halves came too late, lowers it after 10 s
 * of ease. 1: a voice fewer (a new note takes the oldest's place instead), SPEAKER BASS off; 2, 3: two, three
 * voices fewer (each voice is also its FX model's: the most of the load) */
static volatile uint8_t synth_light;
static uint8_t synth_light_min, fm1_emu;          /* (ui.c: an emulated FM-1: LIGHT 1 at least, the screen slower) */
static volatile uint8_t synth_shed;              /* audio.c: the last half took too long: let the least needed voice go */
static uint32_t synth_sheds;                     /* (how often: a diagnostic) */
static uint32_t voice_rr;                        /* the voice the next note looks at first (the cycle) */
/* MULTI: two or four parts. 2 PARTS: A (the sound as sys has it: the panel edits it) and B (its own preset, on its
 * own MIDI channel), each two of the four voices and two of the four resonators. 4 PARTS: A .. D, each one voice and
 * one resonator (a four-track: bass, lead, pad, drum), B C D on three channels in a row. The SHIMMER, the TAPE, the
 * master shared (A's). A part's sound is swapped into sys while its notes start and its voices and resonators run
 * (part_swap_p, ui.c: the preset's values; called twice: back) */
#define NPART 4u
static uint8_t syn_part;                         /* the part the next note on / off is for */
static uint32_t synth_bend[NPART] = {65536, 65536, 65536, 65536};   /* MIDI pitch bend: each part's ratio, Q16 (keys.c) */
static inline uint32_t part_n(void) { return sys.multi >= 2u ? 4u : sys.multi ? 2u : 1u; }   /* (the parts playing) */
#define PART_N_SYS 30u                           /* (ui.c's PR_SYS: the same values, the same order) */
static volatile uint8_t *const PART_SYS[PART_N_SYS] = {
    &sys.chaos, &sys.shape, &sys.output, &sys.attack, &sys.decay, &sys.sustain, &sys.release, &sys.ring,
    &sys.fx_model, &sys.fx_struct, &sys.fx_bright, &sys.fx_damp, &sys.fx_pos, &sys.fx_mix,
    &sys.sh_size, &sys.sh_decay, &sys.sh_shimmer, &sys.sh_mix, &sys.sh_interval, &sys.sh_tone,
    &sys.osc, &sys.np_x, &sys.np_y, &sys.menv_len, &sys.menv_skew, &sys.menv_height, &sys.scream,
    &sys.sh_space, &sys.np_level, &sys.menv_bend,
};
static uint8_t part_snd[NPART][PART_N_SYS];      /* B, C, D's sounds (1 .. 3; ui.c part_load: a preset's values) */
static uint8_t part_mfx[NPART][5];               /* and their MOD FX (mode, rate, slew, rectify, mix) */
static volatile uint8_t *const PART_MFX[5] = {&sys.mfx_mode, &sys.mfx_rate, &sys.mfx_slew, &sys.mfx_rect, &sys.mfx_mix};
static int8_t part_tr[NPART];                    /* and their octaves */
static uint16_t part_pre[NPART];                 /* (which presets: the GLO page shows their names) */
/* the part the knobs edit (HOME held + OP1 / OP2, the BANK page's EDIT PART, MULTI): its sound in sys, A's in that
 * part's slot (and the presets' numbers so). The audio sees A in sys and each other part in its slot always:
 * keys_block and synth_render swap in and out (part_edit: the part edited). MONO / POLY: each part's */
static uint8_t part_edit, part_mono[NPART];      /* (0 POLY, 1 MONO, 2 .. 5 MONO with GLIDE: VOICE_NAME) */
#define VOICE_MODES 6u
static const char *const VOICE_NAME[VOICE_MODES] = {"POLY", "MONO", "GLIDE 1/32", "GLIDE 1/16", "GLIDE 1/8", "GLIDE 1/4"};
static uint32_t arp_bpm_now(void);               /* (arp.c: the tempo, the MIDI clock's under CLOCK EXTERNAL) */
static uint32_t px_exp2(int32_t x);              /* (phys_dsp.c) */
static uint32_t glide_blocks(uint32_t mode)      /* GLIDE's time: its note value at the tempo, in blocks */
{
    static const uint8_t DEN[4] = {32, 16, 8, 4};
    uint32_t bpm = arp_bpm_now(), s;
    bpm = bpm < 20u ? 20u : bpm > 300u ? 300u : bpm;
    s = FS * 60u * 4u / bpm / DEN[(mode - 2u) & 3u];   /* (samples: a whole note's / the value) */
    s /= CTL;
    return s ? s : 1u;
}
/* HOME held: the black keys OP1, OP2 (the part the knobs edit), MONO, POLY (its voices) do that, not notes */
#define KEY_OP1 1u                               /* (F#3) */
#define KEY_OP2 3u                               /* (G#3) */
#define KEY_MONO 20u                             /* (C#5) */
#define KEY_POLY 22u                             /* (D#5) */
static volatile uint8_t home_key_req;            /* (ui.c: the key + 1) */
static volatile uint8_t kb_home;                 /* (ui.c: HOME held) */
static volatile uint8_t rt_auto;                 /* MIDI START / CONTINUE (1) or STOP (2) under CLOCK EXTERNAL: keys_block; 3: ui.c, ARP / SEQ opened:
                                                  * C major if no notes */

static uint8_t mono_held[NPART][10], mono_n[NPART], mono_vel[NPART];
static void part_swap_p(uint32_t p)             /* part p's sound into sys, sys's into its slot (again: back) */
{
    uint32_t k;
    int8_t t;
    for (k = 0; k < PART_N_SYS; k++) {
        uint8_t a = *PART_SYS[k];
        *PART_SYS[k] = part_snd[p][k];
        part_snd[p][k] = a;
    }
    for (k = 0; k < 5u; k++) {
        uint8_t a = *PART_MFX[k];
        *PART_MFX[k] = part_mfx[p][k];
        part_mfx[p][k] = a;
    }
    t = sys.transpose;
    sys.transpose = part_tr[p];
    part_tr[p] = t;
}
static void part_pre_swap(uint32_t p) { uint16_t t = sys.preset; sys.preset = part_pre[p]; part_pre[p] = t; }
static void part_edit_to(uint32_t p)            /* the knobs on part p (B ..: only in MULTI; ui.c part_edit_set: the IRQs
                                                 * off) */
{
    p = p < part_n() ? p : 0u;
    if (p == part_edit)
        return;
    if (part_edit) {                             /* (A back into sys first) */
        part_swap_p(part_edit);
        part_pre_swap(part_edit);
    }
    if (p) {
        part_swap_p(p);
        part_pre_swap(p);
    }
    part_edit = (uint8_t)p;
}
static uint16_t part_preset(uint32_t p)          /* (part p's preset: in sys the edited one's, A's in that one's slot) */
{
    p &= NPART - 1u;
    return p == part_edit ? sys.preset : !p ? part_pre[part_edit] : part_pre[p];
}
#define PART_LO() (sys.multi ? (uint32_t)syn_part * (NVOICE / part_n()) : 0u)
#define PART_N() (NVOICE / part_n())
static int16_t synth_pan_next;                  /* karma.c: the next note's place instead (synth_pan_set) */
static uint8_t synth_pan_set;
static uint32_t voice_clock;
static chua_t ghosts[4] = {{C1 / 10, 0, 0}, {C1 / 10, 0, 0}, {C1 / 10, 0, 0}, {C1 / 10, 0, 0}};   /* the circuit at the
                                                 * current settings, one substep per block: each part's own (MULTI: a part's
                                                 * voices start and restart on its attractor, at its CHAOS, not A's) */
#define ghost (ghosts[0])                        /* (A's: the screen's trace, the tests) */
static void ghost_step(chua_t *g, int inner)     /* (once a block, with the part's circuit cc set) */
{
    int32_t hs = (int32_t)(CHUA_HMAX + CHUA_HMAX / 4u);
    chua_step(g, hs, (int32_t)(((int64_t)cc.alpha * hs) >> 16), (int32_t)(((int64_t)cc.beta * hs) >> 16));
    if (chua_out_of_range(g) || (inner && chua_on_outer(g))) {
        g->x = C1 / 10;                          /* (near the origin: it spirals out onto the inner attractor) */
        g->y = g->z = 0;
    }
}
static uint32_t chua_restarts;                   /* voices restarted because the solver left the range (a diagnostic) */

/* the knobs' envelope and ring, per block (read by both cores while they render: written before) */
static struct { uint32_t att, dec, sus, rel; int32_t k, comp; } eg;
/* MIDI CCs (keys.c, the XG / GM map): MAIN VOLUME and EXPRESSION, PAN (the balance), SOFT PEDAL */
static struct { uint8_t vol, expr, pan, soft; } mcc = { 100, 127, 64, 0 };
/* GATE FIT: while the ARP or KARMA plays, the attack at most a quarter of the gate (keys.c sets it, frames; 0: no
 * cap), so a slow preset still speaks on short steps (at 128 BPM, 1/16, GATE 80 = 65 %: ~19 ms); played, its own attack */
static uint32_t env_cap;
#ifndef ENV_A_MIN
#define ENV_A_MIN 14u                            /* (ENV_FRAMES[14]: 66 frames, 1.5 ms) */
#endif
/* RELEASE 0.5 .. ~21 ms over the whole knob (REL_FRAMES: 931 samples at most), fewer voices left ringing (a pad's
 * tail is the reverb's, not the gate's). The built-in presets and the ENV presets keep the old scale (ENV_FRAMES'
 * index, as ATTACK and DECAY): rel_of_env takes it over, longer than ~21 ms the knob's end */
#define REL_SPAN 48u                             /* (ENV_FRAMES[48]: the longest) */
/* DECAY 0.5 ms .. 1 s over the whole knob (DEC_FRAMES); the presets' old scale (ENV_FRAMES' index, 10 s at the end)
 * taken over by dec_of_env: x ln 20000 / ln 2000, longer than 1 s the knob's end */
static inline uint8_t dec_of_env(uint32_t v)
{
    v = (v & 127u) * 1303u + 500u;
    return (uint8_t)(v >= 127500u ? 127u : v / 1000u);
}
static inline uint8_t rel_of_env(uint32_t v)
{
    v &= 127u;
    return (uint8_t)(v >= REL_SPAN ? 127u : (v * 127u + REL_SPAN / 2u) / REL_SPAN);
}
static void env_params_r(int32_t rq, int32_t sq)   /* rq: RING, sq: SUSTAIN, Q8 (both smoothed) */
{
    uint32_t a = sys.attack & 127u;
    if (a < ENV_A_MIN)                           /* (the gate never opens in under ~1.5 ms: no click from the step; a
                                                  * strike's own transient is the exciter's, not the gate's) */
        a = ENV_A_MIN;
    if (env_cap && ENV_FRAMES[a] > env_cap) {         /* (the longest attack that fits) */
        uint32_t lo = 0, hi = a;
        while (lo < hi) {
            uint32_t m = (lo + hi + 1u) >> 1;
            if (ENV_FRAMES[m] <= env_cap) lo = m; else hi = m - 1u;
        }
        a = lo < ENV_A_MIN ? ENV_A_MIN : lo;
    }
    eg.att = ENV_MAX / ENV_FRAMES[a];
    eg.dec = DEC_COEF[sys.decay & 127u];
    eg.sus = (uint32_t)(((uint64_t)(uint32_t)sq * (ENV_MAX / 127u)) >> 8);
    eg.rel = REL_COEF[sys.release & 127u];
    {   /* (between the table's steps: RING smoothed) */
        uint32_t i = (uint32_t)rq >> 8, f = (uint32_t)rq & 255u, j = i < 127u ? i + 1u : i;
        eg.k = (int32_t)LPG_K[i] + (int32_t)(((int64_t)((int32_t)LPG_K[j] - (int32_t)LPG_K[i]) * (int32_t)f) >> 8);
        eg.comp = (int32_t)LPG_COMP[i] + ((((int32_t)LPG_COMP[j] - (int32_t)LPG_COMP[i]) * (int32_t)f) >> 8);
    }
}
static void env_params(void) { env_params_r((int32_t)((sys.ring & 127u) << 8), (int32_t)((sys.sustain & 127u) << 8)); }

/* the duck: a sudden change (a preset, an FX model or preset, a shimmer preset) made in silence: the UI asks, the
 * output fades out in ~3 ms, the change is made, it fades back in ~15 ms; no plop */
static volatile uint8_t duck_req, duck_low;
static int32_t duck_g = 4096;                    /* Q12 */
static volatile uint32_t synth_ons;              /* notes started (the panel's LFO and SCL blink on them) */
static void synth_note_on(uint32_t key, uint32_t vel)
{
    uint32_t i, note;
    voice_t *v = 0;
    synth_ons++;
    {   /* the sound's octave (TRANSPOSE: the preset's register), the key kept for the note off */
        int32_t t = (int32_t)(key & 127u) + 12 * (int32_t)sys.transpose;
        while (t < 0)
            t += 12;
        while (t > 127)
            t -= 12;
        note = (uint32_t)t;
    }
    uint32_t lo = PART_LO(), pn = PART_N();         /* (MULTI: the part's voices) */
    uint32_t mp = sys.multi ? syn_part & (NPART - 1u) : 0u;
    if (part_mono[mp]) {                            /* MONO: the part's one voice takes the note (the others let go);
                                                     * the key on top of the held ones (let go: back to the one under) */
        uint32_t j, w = 0;
        for (j = 0; j < mono_n[mp]; j++)
            if (mono_held[mp][j] != key)
                mono_held[mp][w++] = mono_held[mp][j];
        if (w >= 10u) {                             /* (full: the oldest out) */
            for (j = 0; j < 9u; j++)
                mono_held[mp][j] = mono_held[mp][j + 1u];
            w = 9;
        }
        mono_held[mp][w++] = (uint8_t)key;
        mono_n[mp] = (uint8_t)w;
        mono_vel[mp] = (uint8_t)vel;
        for (i = lo; i < lo + pn; i++)
            if (voice[i].stage != ST_OFF && (!v || voice[i].age > v->age))
                v = &voice[i];
        for (i = lo; i < lo + pn; i++)
            if (&voice[i] != v && (voice[i].stage == ST_ATTACK || voice[i].stage == ST_SUSTAIN))
                voice[i].stage = ST_RELEASE;
    }
    for (i = lo; i < lo + pn && !v; i++)            /* the same key again: retrigger its voice */
        if (voice[i].stage != ST_OFF && voice[i].key == key)
            v = &voice[i];
    if (synth_light) {                              /* (LIGHT: past its voices, a new note takes the oldest's) */
        uint32_t busy = 0, cap = pn > synth_light ? pn - synth_light : 1u;
        for (i = lo; i < lo + pn; i++)
            busy += voice[i].stage != ST_OFF;
        if (busy >= cap)
            goto steal;                             /* (no free voice looked for) */
    }
    for (i = 0; i < pn && !v; i++)                  /* a free voice: the next of the cycle */
        if (voice[lo + (voice_rr + i) % pn].stage == ST_OFF)
            v = &voice[lo + (voice_rr + i) % pn];
steal:
    if (!v) {                                       /* steal: the oldest ringing tail, else released, else the oldest */
        voice_t *best = 0;
        uint32_t s;
        for (s = ST_TAIL; s >= ST_RELEASE && !best; s--)
            for (i = lo; i < lo + pn; i++)
                if (voice[i].stage == s && (!best || voice[i].age < best->age))
                    best = &voice[i];
        if (!best)
            for (i = lo; i < lo + pn; i++)         /* (the sounding ones: under LIGHT there are free ones too) */
                if (voice[i].stage != ST_OFF && (!best || voice[i].age < best->age))
                    best = &voice[i];
        if (!best)
            best = &voice[lo];
        v = best;
    }
    v->part = (uint8_t)(sys.multi ? syn_part : 0u);
    if (v->stage == ST_OFF) {                       /* a new circuit: where the ghost is (on the attractor), nudged a */
        v->osc = (uint8_t)(sys.osc > NP_COUNT ? 0u : sys.osc);   /* little so that voices in a chord do not run in */
        if (v->osc)                                 /* lockstep; a noise program: its state anew */
            np_start((uint32_t)(v - voice), rng());
        v->s = ghosts[v->part & 3u];
        v->s.x += (int32_t)(rng() & 0x3FFFu) - 0x2000;
        v->s.y += (int32_t)(rng() & 0x0FFFu) - 0x0800;
        v->env = v->ctl = 0;
        v->ic1 = v->ic2 = 0;
        v->lpg_n = 0;
        v->fresh = 1;
    }
    {   /* GLIDE (MONO with GLIDE): from the note the voice sounds (or where its last glide had got to) to the new one */
        int32_t g = 0, gs = 0;
        if (part_mono[mp] >= 2u && v->stage != ST_OFF && (v->note != note || v->gl)) {
            g = v->gl + ((int32_t)v->note - (int32_t)note) * 65536 / 12;
            gs = g / (int32_t)glide_blocks(part_mono[mp]);
            if (!gs)
                gs = g > 0 ? 1 : g < 0 ? -1 : 0;
        }
        v->gl = g;
        v->gls = gs;
    }
    v->note = (uint8_t)note;
    v->key = (uint8_t)key;
    v->rz = (uint8_t)rz_assign(note, vel);
    voice_rr = (uint32_t)(v - voice - (int32_t)lo + 1) % pn;
    if (synth_pan_set)
        v->pan = synth_pan_next;
    else {                                       /* (the next seat) */
        v->pan = SEAT_PAN[seat_next % NSEAT];
        seat_next = (seat_next + 1u) % NSEAT;
    }
    if (v->stage == ST_OFF || v->stage == ST_TAIL) {  /* (a new voice: its picture's place from the middle) */
        v->orb = 0;
        v->ocnt = 0;
        memset(v->apx, 0, sizeof v->apx);
        memset(v->apy, 0, sizeof v->apy);
        v->orng = 0x9E3779B9u * (uint32_t)(v - voice + 1) + voice_clock;
    }
    v->inc0 = note_inc(note);
    v->amp = (uint16_t)(vel * 258u);                /* 127 -> 32766 */
    v->an_t = 0;
    v->an_c = 0;
    if (sys.analog) {                               /* ANALOG: this voice's own offsets, and its pitch a little more at
                                                     * random each note (ANALORD: +-10 cents) */
        uint32_t r = rng(), k = (uint32_t)(v - voice) & 3u, a;
        int32_t c = an_of(AN_CENT[k]) + (((int32_t)(r & 1023u) - 512) * 3 / 4) * (int32_t)(sys.analog & 127u) / 127;
        v->inc0 = (uint32_t)(((uint64_t)v->inc0 * (uint32_t)(65536 + c)) >> 16);
        v->an_t = (uint16_t)(256 + an_of(AN_TIME[k]));
        v->an_c = (int8_t)an_of(AN_CUT[k]);
        a = ((uint32_t)v->amp * (uint32_t)(256 + an_of(AN_AMP[k]))) >> 8;
        v->amp = (uint16_t)(a > 32767u ? 32767u : a);
        v->pan = (int16_t)clamp((int32_t)v->pan + an_of(AN_PAN[k]), -32767, 32767);
    }
    v->inc = (uint32_t)(((uint64_t)v->inc0 * synth_bend[syn_part & (NPART - 1u)]) >> 16);
    if (v->gl)
        v->inc = (uint32_t)(((uint64_t)v->inc * px_exp2(v->gl)) >> 16);
    {   /* velocity on the sound (the EDIT page): a soft note's gate opens less (darker), its FM shallower */
        uint32_t cut = (uint32_t)(sys.vel_amt & 127u) * (127u - (vel > 127u ? 127u : vel)) * 2u / 127u;   /* 0 .. 254 */
        if (cut > 250u)
            cut = 250u;
        uint32_t m = VEL_TO_MASK[sys.vel_to % VEL_TO_N];
        v->vbr = (uint8_t)(m & VT_BRIGHT ? cut : 0u);
        v->vfm = (uint8_t)(m & VT_SWEEP ? cut : 0u);
        v->vdc = (uint8_t)(m & VT_DECAY ? cut : 0u);
        v->vsu = (uint8_t)(m & VT_SUS ? cut * 7u / 8u : 0u);
    }
    v->stage = ST_ATTACK;                           /* (a retrigger: the attack from where the envelope is) */
    v->age = ++voice_clock;
    sys.last_note = (uint8_t)key;
    sys.last_vel = (uint8_t)vel;
}

static void synth_note_off(uint32_t key)
{
    uint32_t i, mp = sys.multi ? syn_part & (NPART - 1u) : 0u;
    if (part_mono[mp]) {                            /* MONO: off the held ones; the top let go: back to the one under */
        uint32_t j, w = 0, top = mono_n[mp] && mono_held[mp][mono_n[mp] - 1u] == key;
        for (j = 0; j < mono_n[mp]; j++)
            if (mono_held[mp][j] != key)
                mono_held[mp][w++] = mono_held[mp][j];
        mono_n[mp] = (uint8_t)w;
        if (top && w) {
            uint32_t back = mono_held[mp][w - 1u];
            mono_n[mp] = (uint8_t)(w - 1u);         /* (note_on puts it on top again) */
            if (mp && sys.multi) {                  /* (B's ..: its sound in sys while it starts) */
                part_swap_p(mp);
                synth_note_on(back, mono_vel[mp]);
                part_swap_p(mp);
            } else
                synth_note_on(back, mono_vel[mp]);
            return;
        }
    }
    for (i = 0; i < NVOICE; i++)
        if (voice[i].key == key && (voice[i].stage == ST_ATTACK || voice[i].stage == ST_SUSTAIN) &&
            (!sys.multi || voice[i].part == syn_part))
            voice[i].stage = ST_RELEASE;
}

/* a note of part p (MULTI, keys.c: its channel): its sound in sys while it starts, then A's back */
static void synth_note_on_p(uint32_t p, uint32_t key, uint32_t vel)
{
    syn_part = (uint8_t)p;
    part_swap_p(p);
    synth_note_on(key, vel);
    part_swap_p(p);
    syn_part = 0;
}
static void synth_note_off_p(uint32_t p, uint32_t key)
{
    syn_part = (uint8_t)p;
    synth_note_off(key);
    syn_part = 0;
}
static void synth_note_on_b(uint32_t key, uint32_t vel) { synth_note_on_p(1, key, vel); }
static void synth_note_off_b(uint32_t key) { synth_note_off_p(1, key); }
/* a note played (keys, MIDI on A's channel, the ARP, KARMA): A's sound, and B's too when MULTI's B is on OMNI (the
 * two layered: 2 PARTS only) */
static int synth_layer(void) { return sys.multi == 1u && !sys.ch_b; }
static void play_on(uint32_t key, uint32_t vel)
{
    synth_note_on(key, vel);
    if (synth_layer())
        synth_note_on_b(key, vel);
}
static void play_off(uint32_t key)
{
    synth_note_off(key);
    if (synth_layer())
        synth_note_off_b(key);
}

static void synth_all_off(void)
{
    uint32_t i;
    memset(mono_n, 0, sizeof mono_n);
    for (i = 0; i < NVOICE; i++)
        if (voice[i].stage == ST_ATTACK || voice[i].stage == ST_SUSTAIN)
            voice[i].stage = ST_RELEASE;
}

static void synth_kill(void)
{
    uint32_t i;
    memset(mono_n, 0, sizeof mono_n);
    for (i = 0; i < NVOICE; i++)
        voice[i].stage = ST_OFF;
    for (uint32_t q = 0; q < NPART; q++)
        ksm[q].ok = 0;                              /* (the knobs: taken at once again) */
    ksm_epoch++;
    voice_rr = 0;                                   /* (the cycle from the first voice again) */
    seat_next = 0;
}

/* the ADSR and the gate's control, one frame; 1 = the voice is done */
static inline uint32_t an_k(uint32_t x, uint32_t t)   /* (ANALOG: a voice's speed on a step; 0 as set) */
{
    return t ? (uint32_t)(((uint64_t)x * t) >> 8) : x;
}
static inline int env_frame(voice_t *v)
{
    switch (v->stage) {
    case ST_ATTACK: {
        uint32_t att = an_k(eg.att, v->an_t);
        if (ENV_MAX - v->env <= att) {
            v->env = ENV_MAX;
            v->stage = ST_SUSTAIN;
        } else
            v->env += att;
        break;
    }
    case ST_SUSTAIN:
        if (v->vdc | v->vsu | v->an_t) {         /* (velocity: a soft note decays faster, to a lower sustain; ANALOG:
                                                  * this voice's speed) */
            uint32_t sus = eg.sus - (uint32_t)(((uint64_t)eg.sus * v->vsu) >> 8), dec = eg.dec + ((eg.dec * v->vdc) >> 6);
            dec = an_k(dec, v->an_t);
            v->env = (uint32_t)((int32_t)v->env - (int32_t)(((int64_t)((int32_t)v->env - (int32_t)sus) * dec) >> 24));
        } else
            v->env = (uint32_t)((int32_t)v->env - (int32_t)(((int64_t)((int32_t)v->env - (int32_t)eg.sus) * eg.dec) >> 24));
        break;
    case ST_RELEASE:
        v->env -= (uint32_t)(((uint64_t)v->env * an_k(eg.rel, v->an_t)) >> 24) + 1u;
        if (v->env < (ENV_MAX >> 14) || v->env > ENV_MAX) {   /* (-84 dB) */
            v->env = 0;
            v->stage = ST_TAIL;
        }
        break;
    }
    {
        int32_t d = (int32_t)v->env - (int32_t)v->ctl;
        v->ctl = (uint32_t)((int32_t)v->ctl + (int32_t)(((int64_t)d * (d > 0 ? LPG_RISE : LPG_FALL)) >> 24));
    }
    if (v->stage == ST_TAIL && v->ctl < (ENV_MAX >> 4)) {   /* the gate nearly shut (cutoff < ~40 Hz): a ring down there */
        v->ic1 -= v->ic1 >> 8;                          /* is felt, not heard; let it die in ~6 ms */
        v->ic2 -= v->ic2 >> 8;
    }
    if (v->stage == ST_TAIL && v->ctl < (ENV_MAX >> 12) &&
        v->ic1 < LPG_QUIET && v->ic1 > -LPG_QUIET && v->ic2 < LPG_QUIET && v->ic2 > -LPG_QUIET) {
        v->stage = ST_OFF;
        return 1;
    }
    return 0;
}

/* the gate's filter coefficients for its control now: g = tan(pi fc / FS), k = 1 / Q; Q28 (the tables are Q24).
 * Fine enough for the lowest cutoff (g ~ 0.0018: g^2 ~ 850 in Q28), where the ring's decay is slowest */
static void lpg_coefs(voice_t *v)
{
    uint32_t c = v->ctl >> 22 > 255u ? 255u : v->ctl >> 22;
    int64_t g, k = (int64_t)eg.k << 4;
    if (v->vbr)                                         /* (velocity: a soft note's gate opens less) */
        c = c * (255u - v->vbr) / 255u;
    if (v->an_c)                                        /* (ANALOG: this voice's gate a little off) */
        c = (uint32_t)clamp((int32_t)c + v->an_c, 0, 255);
    g = (int64_t)LPG_G[c] << 4;
    uint32_t d = (uint32_t)((1 << 28) + ((g * (g + k)) >> 28));               /* 1 + g (g + k): 1 .. ~8, Q28 */
    v->a1 = (int32_t)(((1u << 31) / (d >> 13)) << 12);                         /* 1 / d (32-bit division) */
    v->a2 = (int32_t)((g * v->a1) >> 28);
    v->a3 = (int32_t)((g * v->a2) >> 28);
}

/* one frame through the gate: x the circuit's output (Q15), the gate's level and filter -> Q15. The states are Q23
 * (a full-scale input rung up 40 times still fits), the products rounded (no bias: a ring decays to nothing) */
#define LPG_R (1ll << 27)
static inline int32_t lpg_frame(voice_t *v, int32_t x)
{
    int32_t v0, v1, v2, v3, lvl = (int32_t)(((v->ctl >> 15) * v->amp) >> 15);   /* Q15 */
    if (!v->lpg_n--) {
        v->lpg_n = LPG_EVERY - 1u;
        lpg_coefs(v);
    }
    v0 = (int32_t)(((int64_t)x * lvl) >> 7);                                   /* Q23 */
    v3 = v0 - v->ic2;
    v1 = (int32_t)(((int64_t)v->a1 * v->ic1 + (int64_t)v->a2 * v3 + LPG_R) >> 28);
    v2 = v->ic2 + (int32_t)(((int64_t)v->a2 * v->ic1 + (int64_t)v->a3 * v3 + LPG_R) >> 28);
    v->ic1 = 2 * v1 - v->ic1;
    v->ic2 = 2 * v2 - v->ic2;
    return (int32_t)(((int64_t)v2 * eg.comp) >> 20);                         /* Q23 x Q12 -> Q15 */
}

/* a second signal through the voice's gate as it is now (its coefficients and level; its own state c1, c2): MOD FX
 * SHIFT's side, so left and right close alike */
static inline int32_t lpg_side(const voice_t *v, int32_t x, int32_t *c1, int32_t *c2)
{
    int32_t v0, v1, v2, v3, lvl = (int32_t)(((v->ctl >> 15) * v->amp) >> 15);
    v0 = (int32_t)(((int64_t)x * lvl) >> 7);
    v3 = v0 - *c2;
    v1 = (int32_t)(((int64_t)v->a1 * *c1 + (int64_t)v->a2 * v3 + LPG_R) >> 28);
    v2 = *c2 + (int32_t)(((int64_t)v->a2 * *c1 + (int64_t)v->a3 * v3 + LPG_R) >> 28);
    *c1 = 2 * v1 - *c1;
    *c2 = 2 * v2 - *c2;
    return (int32_t)(((int64_t)v2 * eg.comp) >> 20);
}

static int32_t soft_clip(int32_t x)              /* Q15 in +-1.5 -> +-1: x - 4/27 x^3 */
{
    int64_t c;
    x = clamp(x, -49151, 49151);
    c = ((int64_t)x * x >> 15) * x >> 15;
    return x - (int32_t)c * 4 / 27;              /* (|c| < 2^17: the division in 32 bits, as a multiply; a 64-bit
                                                  * signed one is a library call on this core, every sample) */
}

/* the substeps of a voice: h = its time per sample (Q24) split into n of at most CHUA_HMAX */
static uint32_t voice_h(const voice_t *v, int32_t *hs)
{
    /* inc / 2^32 * period / 2^16, Q24: < 2^25 for every note and table entry (32-bit division from here on) */
    uint32_t h = (uint32_t)(((uint64_t)v->inc * (uint32_t)cc.period) >> 24);
    uint32_t n = (h + CHUA_HMAX - 1u) / CHUA_HMAX;
    if (n > CHUA_NSUB) {                                /* (higher notes stop rising: the solver's limit) */
        n = CHUA_NSUB;
        h = CHUA_HMAX * CHUA_NSUB;
    }
    if (n < 1u)
        n = 1u;
    *hs = (int32_t)(h / n);
    return n;
}

#ifndef C1_RUN                                   /* (the second core: see c1_voices below) */
#define C1_ON() 0                                /* a second core is answering */
#define C1_RUN(fn, arg) 0                        /* hand it fn(arg): 1 = taken */
#define C1_WAIT() 0                              /* wait for it: 0 = done */
#endif
/* FREE EG at audio rate (feg.c, LENGTH AM / FM): its loop read at x 1/2 .. 4 the note, every sample, on the voice's
 * level (AM) or its pitch (FM) */
static struct { uint8_t on, depth, fm, mid; uint32_t r16; const uint8_t *curve; } feg_am;   /* mid: the loop's mean */
#include "resonator.c"                          /* the FX resonators (Rings' models), after the voices */
#include "shimmer.c"                            /* the shimmer reverb, after the resonator: the stereo output */
static voice_t *render_tv;                       /* the voice the trace follows (set before the voices render) */
#include "noise.c"                              /* the noise oscillators (after Befaco's Noise Plethora) */

/* one voice's block into sum[0..n-1] (mono); restarts: the counter of the core it runs on */
static void render_voice(voice_t *v, uint32_t n, int32_t *sum, uint32_t *restarts)
{
    int32_t hs = 0, ahs = 0, bhs = 0, src[CTL], xb[CTL];
    uint32_t ns = 0, i, j, h_all = 0, osc = sys.osc, k = (uint32_t)(v - voice);
    const mf_t *M = MF_OF(sys.multi ? v->part & (NPART - 1u) : 0u);   /* (its part's MOD FX) */
    int pre = M->on != 0;                               /* (MOD FX: the oscillator's block first, moved, then the gate)
                                                         * (osc -> MOD FX -> LPG -> resonators -> shimmer) */
    int32_t hpk = (int32_t)(((uint64_t)v->inc * 144121u) >> 32);   /* 1.4 pi f_note / FS, Q16: poles at 0.7 x the note */
    const uint8_t *am = feg_am.on && !feg_am.fm ? feg_am.curve : 0;
    uint32_t amr = feg_am.r16, fmk[CTL], *fmp = 0;
    int32_t amd = feg_am.depth;
    if (feg_am.on && feg_am.fm) {   /* FREE EG FM: the pitch moved by the loop at x r / 16 the note, every sample. The
                                     * deviation from DEPTH: up to 0.9 of the note over most of the knob (no
                                     * clamping, the mean pitch kept: tonal, the sidebands on the partials: the
                                     * ratios are harmonic), then up to 4 x only in the last eighth (DEPTH 110 ..
                                     * 127: clamped, the pitch thrown about: there it turns to noise) */
        int32_t d = amd, dv = d <= 110 ? 230 * d * d / 12100 : 230 + (d - 110) * 794 / 17;   /* deviation, Q8 */
        uint32_t hi = osc ? 4u << 16 : 2u << 16;      /* (the circuit: at most twice: the solver's steps) */
        const uint8_t *c = feg_am.curve;
        int32_t mid = feg_am.mid;
        uint32_t fcomp = (uint32_t)(dv * dv) / 52u;   /* Q16: ~2 % at the tonal top */
        for (i = 0; i < n; i++) {
            uint32_t ix, fr;
            int32_t c0, c1, f;
            v->amph += (v->inc >> 4) * amr;
            ix = v->amph >> 25;
            fr = v->amph >> 17 & 255u;
            c0 = c[ix];
            c1 = c[(ix + 1u) & 127u];
            c0 += ((c1 - c0) * (int32_t)fr) >> 8;
            f = 65536 + dv * (c0 - mid) * 4;          /* 1 + deviation x m (m: the loop about its mean: the pitch
                                                       * stays the note's), Q16 */
            f = f < 4096 ? 4096 : (uint32_t)f > hi ? (int32_t)hi : f;   /* (no through zero: 1/16 at least) */
            fmk[i] = (uint32_t)f + (uint32_t)(((uint32_t)f >> 8) * fcomp >> 8);   /* (+ the pitch lost to the
                                                       * oscillators' bend: their rate is concave in the step) */
        }
        fmp = fmk;
    }
    if (osc > NP_COUNT)
        osc = 0;
    if (osc != v->osc) {                                /* (the oscillator changed under the note: its state anew) */
        v->osc = (uint8_t)osc;
        if (osc)
            np_start(k, 0x85EBCA6Bu * (v->note + 1u));
        else
            v->s = ghosts[v->part & 3u];
        v->fresh = 1;
    }
    if (osc)
        np_render(k, osc - 1u, v->inc, src, n, fmp);
    else {
        ns = voice_h(v, &hs);
        if (fmp) {   /* (FM: the substeps sized for twice the step, the step then scaled each sample) */
            uint32_t h2 = (uint32_t)(((uint64_t)v->inc * (uint32_t)cc.period) >> 24) * 2u;
            ns = (h2 + CHUA_HMAX - 1u) / CHUA_HMAX;
            ns = ns > CHUA_NSUB ? CHUA_NSUB : ns < 1u ? 1u : ns;
            hs = (int32_t)((h2 > CHUA_HMAX * CHUA_NSUB ? CHUA_HMAX * CHUA_NSUB : h2) / ns / 2u);
        }
        ahs = (int32_t)(((int64_t)cc.alpha * hs) >> 16);
        bhs = (int32_t)(((int64_t)cc.beta * hs) >> 16);
        h_all = (uint32_t)hs * ns;
    }
    for (i = 0; i < n; i++) {
        int32_t s;
        int done = pre ? 0 : env_frame(v);
        if (osc)
            s = src[i];
        else {
            if (fmp) {                                  /* FM: this sample's step */
                int32_t h1 = (int32_t)(((int64_t)hs * fmp[i]) >> 16);
                int32_t a1 = (int32_t)(((int64_t)cc.alpha * h1) >> 16), b1 = (int32_t)(((int64_t)cc.beta * h1) >> 16);
                for (j = 0; j < ns; j++)
                    chua_step(&v->s, h1, a1, b1);
            } else
                for (j = 0; j < ns; j++)
                    chua_step(&v->s, hs, ahs, bhs);
            if (chua_out_of_range(&v->s)) {             /* (the solver lost it: start over on the attractor) */
                (*restarts)++;
                v->s = ghosts[v->part & 3u];
                v->fresh = 1;
            }
            s = (int32_t)(((int64_t)(v->s.x >> 8) * cc.gx + (int64_t)(v->s.y >> 8) * cc.gy +
                           (int64_t)(v->s.z >> 8) * cc.gz) >> 12);
        }
        if (v->fresh) {
            v->fresh = 0;
            v->dc = s * 256;
            v->hp1 = v->hp2 = 0;
        }
        v->dc += (s * 256 - v->dc) >> 9;                /* DC blocker, ~14 Hz */
        s -= v->dc >> 8;
        if (!osc) {   /* the circuit: what lies an octave and more under the note taken off (two poles at 0.7 x the
                       * note): in the chaotic regimes x's slow switching between the scrolls (2..3 octaves down)
                       * would sound under the note, not at it; the note and what is above it are kept */
            v->hp1 += (int32_t)(((int64_t)(s * 256 - v->hp1) * hpk) >> 16);
            s -= v->hp1 >> 8;
            v->hp2 += (int32_t)(((int64_t)(s * 256 - v->hp2) * hpk) >> 16);
            s -= v->hp2 >> 8;
        }
        if (am) {     /* FREE EG AUDIO: the level by the loop (1 - DEPTH + DEPTH x curve), at x r / 16 the note */
            uint32_t ix, fr;
            int32_t c0, c1;
            v->amph += (v->inc >> 4) * amr;
            ix = v->amph >> 25;
            fr = v->amph >> 17 & 255u;
            c0 = am[ix];
            c1 = am[(ix + 1u) & 127u];
            c0 += ((c1 - c0) * (int32_t)fr) >> 8;
            s = (int32_t)(((int64_t)s * ((127 - amd) * 127 + amd * c0) * 2) >> 15);
        }
        if (pre)
            xb[i] = s;
        else
            sum[i] += lpg_frame(v, s) >> 1;
        if (v == render_tv) {
            if (osc) {                                  /* the noise: the output against itself 8 and 16 samples back */
                np_t *S = &np_state[k];
                if (!(i & 3u)) {
                    chua_t t;
                    S->hist[S->hn++ & 15u] = s;
                    t.x = s * 32;
                    t.y = S->hist[(S->hn - 3u) & 15u] * 32;
                    t.z = S->hist[(S->hn - 5u) & 15u] * 32;
                    trace_put(&t);
                }
            } else {
                v->trace_t += h_all;
                if (v->trace_t >= CHUA_TRACE_DT) {
                    v->trace_t -= CHUA_TRACE_DT;
                    if (v->trace_t > CHUA_TRACE_DT)
                        v->trace_t = 0;
                    trace_put(&v->s);
                }
            }
        }
        if (done)
            break;
    }
    if (pre) {                                          /* MOD FX on the oscillator, then the gate */
        mf_ch_t *C = &mf_ch[k];
        int sh = M->mode == MF_SHIFT;                   /* (SHIFT: its side through a gate of its own, as the voice's) */
        if (sh)
            memset(C->sd, 0, sizeof C->sd);
        mf_apply(M, k, xb, n, v->inc, v == render_tv);
        for (i = 0; i < n; i++) {
            int done = env_frame(v);
            sum[i] += lpg_frame(v, xb[i]) >> 1;
            if (sh)
                C->sd[i] = lpg_side(v, C->sd[i], &C->sic1, &C->sic2) >> 1;
            if (done)
                break;
        }
        if (sh)
            for (; i < n; i++)
                C->sd[i] = 0;
    }
}

/* ---- the second core (hal/fm1_cpu1.h; the job hand-over after Felucca's fx.c mix_block): it renders every other
 * sounding voice into its own sum while this core renders the rest, then this core adds it in. A voice's render
 * touches only that voice; what they share (the knobs' circuit cc, the ghost, the trace's choice) is settled before
 * the split, and only the trace's voice writes the trace. The sums are integers, so the output is bit for bit one
 * core's (tests/basis_test.c checks it). Without a second core (the host tests, 2ND CORE OFF, one that did not answer
 * or stopped: then it is held for good) C1_RUN takes nothing and this core renders them all. */
static int32_t c1_bus[RZ_POLY][CTL];            /* its voices' output, per resonator they feed */
static int32_t c1_dl[CTL], c1_dr[CTL];           /* and what BASIS takes off the left, the right */
static int32_t vpan[NVOICE];                     /* this block's pan per voice (its seat x BASIS), Q15 */

/* a voice into the bus of its resonator; BASIS: what its pan takes off the far side into dl / dr. ORBIT: the
 * spread, by phase, on the harmonic series: four second-order all-passes centred on the note's even harmonics (2, 4,
 * 6, 8 x the note, a quarter of the note wide), each turning its harmonic half round and what is above it a whole
 * turn: the even harmonics come out turned over, the odd ones as they were, so the voice's side signal (it less
 * itself phase-shifted, halved, added to the left and taken off the right) holds the even harmonics and the middle
 * the odd ones: the two halves of the series part, as the players of a section spread a chord. The centres move with
 * the picture (the circuit's x, a noise program's drift: +-25 %), so the spread breathes with the chaos. L + R is
 * the voice as before (mono: unchanged) */
static void voice_mix(voice_t *v, uint32_t n, int32_t (*bus)[CTL], int32_t *dl, int32_t *dr, uint32_t *restarts)
{
    int32_t t[CTL], *b = bus[v->rz % RZ_POLY], p = vpan[v - voice], orbit = (int32_t)(sys.orbit & 127u);
    uint32_t i;
    /* Fast path: the common mono/centred case needs no temporary block.
     * render_voice() adds into its destination, so this is sample-for-sample
     * identical to rendering into a zeroed t[] and adding t[] to b below. */
    const mf_t *M = MF_OF(sys.multi ? v->part & (NPART - 1u) : 0u);
    int sh = M->on && M->mode == MF_SHIFT;              /* (MOD FX SHIFT: up on the left, down on the right) */
    if (!orbit && !p) {
        render_voice(v, n, b, restarts);
        if (sh)
            for (i = 0; i < n; i++) {
                dl[i] -= mf_ch[v - voice].sd[i];
                dr[i] += mf_ch[v - voice].sd[i];
            }
        return;
    }
    memset(t, 0, sizeof t);
    render_voice(v, n, t, restarts);
    if (orbit) {   /* the picture's movement, per block (touches only this voice: either core) */
        int32_t tgt;
        if (v->osc) {
            if (!v->ocnt--) {                           /* a new place every 256 blocks (~0.19 s) */
                v->orng = v->orng * 1664525u + 1013904223u;
                v->otgt = (int32_t)(v->orng >> 16) - 32768;
                v->ocnt = 255u;
            }
            tgt = v->otgt;
        } else
            tgt = clamp(v->s.x / (C1 / 32767 + 1), -32767, 32767);   /* (x +-1: full; a lobe's middle +-1.5) */
        v->orb += (tgt - v->orb) / (v->osc ? 64 : 32);  /* ~7 Hz at 1378 blocks a second: the scroll's hops (the
                                                         * circling within a lobe at the note's pitch smoothed off);
                                                         * the drift ~3.4 Hz */
        {
            /* each all-pass at 2 (k + 1) x the note, moved by the picture: a2 = r^2, a1 = -2 r cos w (Q28), r from
             * the width (1 - r ~ pi bw / FS, bw a quarter of the note); over 0.45 FS: left out */
            int32_t a1[4], a2[4], k, nk = 0;
            uint32_t om = (uint32_t)(65536 + (v->orb >> 1)), wd = (uint32_t)(((uint64_t)v->inc * 3217u) >> 16);   /* (1 - r) Q28 */
            int32_t r = 268435456 - (int32_t)(wd > 134217728u ? 134217728u : wd);
            for (k = 0; k < 4; k++) {
                uint64_t ik = (((uint64_t)v->inc * (uint32_t)(2 * k + 2)) * om) >> 16;   /* Q32 cycles a sample */
                if (ik > 0x73333333u)            /* (0.45 FS) */
                    break;
                a1[k] = (int32_t)(-(((int64_t)r * px_sin((uint32_t)ik + 0x40000000u)) >> 29));
                a2[k] = (int32_t)(((int64_t)r * r) >> 28);
                nk++;
            }
            int32_t u[CTL];
            memcpy(u, t, n * sizeof u[0]);
            for (k = 0; k < nk; k++) {           /* (a stage at a time over the block: its state in registers) */
                int32_t b1 = a1[k], b2 = a2[k], x0 = v->apx[k][0], x1 = v->apx[k][1], y0 = v->apy[k][0], y1 = v->apy[k][1];
                for (i = 0; i < n; i++) {        /* y = a2 x + a1 x1 + x2 - a1 y1 - a2 y2 */
                    int32_t x = u[i], y = (int32_t)(((int64_t)b2 * x + (int64_t)b1 * (x0 - y0) - (int64_t)b2 * y1) >> 28) + x1;
                    x1 = x0;
                    x0 = x;
                    y1 = y0;
                    y0 = y;
                    u[i] = y;
                }
                v->apx[k][0] = x0;
                v->apx[k][1] = x1;
                v->apy[k][0] = y0;
                v->apy[k][1] = y1;
            }
            for (i = 0; i < n; i++) {
                int32_t s = (t[i] - u[i]) / 2 * orbit / 127 / 2;   /* the side, at most half the voice */
                dl[i] -= s;                             /* (L = dry - dl, R = dry - dr) */
                dr[i] += s;
            }
        }
    }
    /* Fuse the dry-bus add and the one-sided pan add. They touch separate
     * buffers, so doing both per frame preserves the exact integer results
     * while avoiding a second pass over t[] for panned voices. */
    if (p > 0) {                                        /* right: the left turned down */
        for (i = 0; i < n; i++) {
            b[i] += t[i];
            dl[i] += (t[i] * p) >> 15;
        }
    } else if (p < 0) {
        for (i = 0; i < n; i++) {
            b[i] += t[i];
            dr[i] += (t[i] * -p) >> 15;
        }
    } else {
        for (i = 0; i < n; i++)
            b[i] += t[i];
    }
    if (sh)
        for (i = 0; i < n; i++) {
            dl[i] -= mf_ch[v - voice].sd[i];
            dr[i] += mf_ch[v - voice].sd[i];
        }
}
static uint32_t c1_restarts, c1_blocks;          /* (diagnostics) */
static void c1_voices(uint32_t arg)              /* arg: the voices (bit k = voice k) | n << 8 */
{
    uint32_t k, n = arg >> 8;
    memset(c1_bus, 0, sizeof c1_bus);
    memset(c1_dl, 0, sizeof c1_dl);
    memset(c1_dr, 0, sizeof c1_dr);
    for (k = 0; k < NVOICE; k++)
        if (arg >> k & 1u)
            voice_mix(&voice[k], n, c1_bus, c1_dl, c1_dr, &c1_restarts);
}

static void tape_run(int32_t *l, int32_t *r, uint32_t n);   /* (tape.c, below: the tape under the output) */
/* each part's preset at the same loudness (ui.c sets it from PRESET_GAIN at a preset's load; Q12; LEVEL MATCH) */
static int32_t synth_pgain[NPART] = {4096, 4096, 4096, 4096};
/* SPEAKER BASS: a small speaker plays nothing under ~150 Hz; the bass's own overtones (the ear hears the
 * fundamental they belong to) made from the band under ~200 Hz, kept at its level, the band 150 .. 1500 Hz
 * of them added (as the "missing fundamental" bass enhancers do) */
static struct { int32_t a, b, env, x1, y1, x2, y2, o; } spk;
static void spk_bass(int32_t *l, int32_t *r, uint32_t n)
{
    int32_t amt = (int32_t)(sys.spk_bass & 127u), rec;
    uint32_t i;
    if (!amt)
        return;
    rec = (int32_t)((1u << 30) / (uint32_t)((spk.env + 64) >> 1));   /* (1 / the level, once a block: no divide a
                                                                     * sample; the level moves little in 32) */
    for (i = 0; i < n; i++) {
        int32_t m = (l[i] + r[i]) >> 1, b, ab, u, au, h, y;
        spk.a += (m - spk.a) * 934 >> 15;                       /* (two poles at ~200 Hz) */
        spk.b += (spk.a - spk.b) * 934 >> 15;
        b = spk.b;
        ab = b < 0 ? -b : b;
        spk.env += (ab - spk.env) * (ab > spk.env ? 150 : 5) >> 15;   /* (~5 ms up, ~150 ms down) */
        b = b > 65535 ? 65535 : b < -65535 ? -65535 : b;
        u = (int32_t)(((int64_t)b * rec) >> 16);                /* (the bass at a unit level: the same overtones
                                                                  * loud or soft) */
        u = u > 65535 ? 65535 : u < -65535 ? -65535 : u;
        au = u < 0 ? -u : u;
        {   /* |u| (the even overtones) + u clipped at a quarter, nearly a square (the odd, falling as 1 / n): the
             * low E's 41 Hz heard from 123, 164, 205, 287 Hz ... */
            int32_t q = u * 4;
            q = q > 32767 ? 32767 : q < -32767 ? -32767 : q;
            h = (au - 20860) + q / 2;
        }
        h = (int32_t)(((int64_t)h * spk.env) >> 15);            /* (back to its level) */
        y = (int32_t)(((int64_t)(spk.y1 + h - spk.x1) * 32077) >> 15);   /* (two zeros at DC, poles at ~150 Hz) */
        spk.x1 = h; spk.y1 = y;
        h = (int32_t)(((int64_t)(spk.y2 + y - spk.x2) * 32077) >> 15);
        spk.x2 = y; spk.y2 = h;
        spk.o += (h - spk.o) * 7003 >> 15;                      /* (and over ~1.5 kHz away) */
        h = spk.o * amt >> 5;                                   /* (64: x 2) */
        l[i] += h;
        r[i] += h;
    }
}
#include "binaural.c"                           /* BINAURAL: the output's last step, for headphones */
static volatile uint32_t synth_out_lvl;          /* (ui.c: the ENV light) */
static void synth_render_(int32_t *out, uint32_t n);
static void synth_render(int32_t *out, uint32_t n)   /* (A in sys while it renders: a part edited swapped out and back) */
{
    uint32_t e = part_edit;
    if (e)
        part_swap_p(e);
    synth_render_(out, n);
    if (e)
        part_swap_p(e);
}
static void synth_render_(int32_t *out, uint32_t n)
{
    uint32_t i, k, busy = 0, newest = 0, mask = 0, own = 0;
    int32_t m = (int32_t)sys.master_q12, sum[CTL], dl[CTL], dr[CTL], basis = (int32_t)(sys.basis & 127u);
    voice_t *tv = 0;
    int inner, ml, mr;
    {   /* MAIN VOLUME x EXPRESSION (CC 7, 11; squared, as on a GM synth: 100 x 127 = the level as it was), PAN (CC 10) */
        uint32_t ve = (uint32_t)(mcc.vol > 100u ? 100u : mcc.vol) * mcc.expr;     /* 0 .. 12700 */
        uint32_t p = mcc.pan & 127u;
        m = (int32_t)((uint32_t)m * (ve * ve / 4096u) / 39375u);                    /* (12700^2 / 4096 = 39377) */
        ml = p <= 64u ? m : (int32_t)((uint32_t)m * (127u - p) / 63u);
        mr = p >= 64u ? m : (int32_t)((uint32_t)m * p / 64u);
    }
    if (synth_shed) {                                   /* the CPU over its budget: one voice less, the one least heard
                                                         * (the oldest ringing tail, else released, else the oldest) */
        voice_t *best = 0;
        uint32_t st;
        synth_shed = 0;
        for (st = ST_TAIL; st >= ST_RELEASE && !best; st--)
            for (k = 0; k < NVOICE; k++)
                if (voice[k].stage == st && (!best || voice[k].age < best->age))
                    best = &voice[k];
        if (!best && sys.voices >= 3u)                  /* (held notes only when there are many) */
            for (k = 0; k < NVOICE; k++)
                if (voice[k].stage != ST_OFF && (!best || voice[k].age < best->age))
                    best = &voice[k];
        if (best) {
            best->stage = ST_OFF;
            synth_sheds++;
        }
    }
    {
        int snap = ksm_snap(0);
        chua_params_part(0, snap);
        env_params_r(ksm_glide(&ksm[0].v[3], sys.ring, snap), ksm_glide(&ksm[0].v[4], sys.sustain, snap));
    }
    inner = chua_regime(cc.chaos) != REG_OUTER;
    memset(rz_bus, 0, sizeof rz_bus);                   /* the voices into the bus of the resonator they feed */
    memset(dl, 0, sizeof dl);
    memset(dr, 0, sizeof dr);
    for (k = 0; k < NVOICE; k++)                        /* (read by both cores: settled before the split) */
        vpan[k] = (int32_t)voice[k].pan * basis / 127;
    for (k = 0; k < NVOICE; k++)                        /* the trace follows the newest voice sounding */
        if (voice[k].stage != ST_OFF && voice[k].age >= newest) {
            newest = voice[k].age;
            tv = &voice[k];
        }
    render_tv = tv;
    sys.env_view = tv ? (uint8_t)(tv->ctl >> 22 > 255u ? 255u : tv->ctl >> 22) : 0u;   /* (ui.c: the ENV page's dot) */
    sys.env_stage = tv ? tv->stage : (uint8_t)ST_OFF;
    {   /* the ghost: one substep a block (~34 time units a second, ~20 rotations); B ..'s: below, with theirs */
        ghost_step(&ghost, inner);
        if (!tv)
            trace_put(&ghost);
        chua_trace.voice = tv ? (int8_t)(tv - voice) : -1;
    }
    {
    int32_t psum[CTL], pdl[CTL], pdr[CTL];
    uint32_t pp, np2 = part_n(), rpp = RZ_POLY / np2;
    if (sys.multi) {
        memset(psum, 0, sizeof psum);
        memset(pdl, 0, sizeof pdl);
        memset(pdr, 0, sizeof pdr);
    }
    for (pp = 0; pp < np2; pp++) {                      /* MULTI: part A, then B .. with its sound swapped in */
    if (sys.multi) {
        if (pp)
            part_swap_p(pp);
        rz_part_mask = (((1u << rpp) - 1u) << (pp * rpp)) & ((1u << RZ_POLY) - 1u);
        rz_part = (uint8_t)pp;
        memset(dl, 0, sizeof dl);
        memset(dr, 0, sizeof dr);
        mask = own = 0;
        if (pp) {                                       /* (the part's sound; A's: above) */
            int snap = ksm_snap(pp);
            chua_params_part(pp, snap);
            env_params_r(ksm_glide(&ksm[pp].v[3], sys.ring, snap), ksm_glide(&ksm[pp].v[4], sys.sustain, snap));
        }
        inner = chua_regime(cc.chaos) != REG_OUTER;
        if (pp)
            ghost_step(&ghosts[pp], inner);      /* (the part's own ghost, at its CHAOS) */
    }
    mf_gen(n, pp);                                      /* MOD FX: the part's modulator (its sound in sys now; render_voice:
                                                         * before the gate) */
    for (k = 0; k < NVOICE; k++) {
        voice_t *v = &voice[k];
        if (v->stage == ST_OFF || (sys.multi && v->part != pp))
            continue;
        v->inc = (uint32_t)(((uint64_t)v->inc0 * synth_bend[v->part & (NPART - 1u)]) >> 16);   /* (the pitch bend) */
        if (v->gl) {                                    /* (GLIDE: the rest of the way, a step a block) */
            if (v->gls > 0 ? v->gl <= v->gls : v->gl >= v->gls)
                v->gl = 0;
            else
                v->gl -= v->gls;
            v->inc = (uint32_t)(((uint64_t)v->inc * px_exp2(v->gl)) >> 16);
        }
        if (inner && chua_on_outer(&v->s)) {            /* (CHAOS came down from OUTER: back to the inner attractor) */
            v->s = ghosts[pp & 3u];
            v->fresh = 1;
        }
        if (busy++ & 1u)                                /* every other sounding voice: the second core's */
            mask |= 1u << k;
        else
            own |= 1u << k;
    }
    if (!C1_ON() || !mask || !C1_RUN(c1_voices, mask | n << 8)) {
        own |= mask;
        mask = 0;
    }
    c1_blocks += mask != 0;
    for (k = 0; k < NVOICE; k++)                        /* (decided above: nothing of the other core's voices read) */
        if (own >> k & 1u)
            voice_mix(&voice[k], n, rz_bus, dl, dr, &chua_restarts);
    if (mask) {
        if (C1_WAIT())                                  /* it stopped answering (held from now on): its voices here */
            c1_voices(mask | n << 8);
        for (k = 0; k < RZ_POLY; k++)
            for (i = 0; i < n; i++)
                rz_bus[k][i] += c1_bus[k][i];
        for (i = 0; i < n; i++) {
            dl[i] += c1_dl[i];
            dr[i] += c1_dr[i];
        }
    }
    for (k = 0; k < NVOICE; k++)                        /* each resonator where the newest voice feeding it is */
        if ((own | mask) >> k & 1u && voice[k].age >= rz_age[voice[k].rz % RZ_POLY]) {
            rz_age[voice[k].rz % RZ_POLY] = voice[k].age;
            rz_epan[voice[k].rz % RZ_POLY] = vpan[k];
        }
    for (i = 0; i < n; i++) {                           /* the dry: all of them (MULTI: the part's) */
        int32_t a = 0;
        for (k = 0; k < RZ_POLY; k++)
            if (rz_part_mask >> k & 1u)
                a += rz_bus[k][i];
        sum[i] = a;
    }
    if (mfp[0].on && !pp)
        mf_scope(sum, n);
    fx_resonator(sum, dl, dr, n);
    if (synth_pgain[pp] != 4096)                        /* (LEVEL MATCH: the part's preset at the common level) */
        for (i = 0; i < n; i++) {
            sum[i] = (int32_t)(((int64_t)sum[i] * synth_pgain[pp]) >> 12);
            dl[i] = (int32_t)(((int64_t)dl[i] * synth_pgain[pp]) >> 12);
            dr[i] = (int32_t)(((int64_t)dr[i] * synth_pgain[pp]) >> 12);
        }
    if (sys.multi) {                                    /* (the parts summed: their dry and wet, their pans) */
        for (i = 0; i < n; i++) {
            psum[i] += sum[i];
            pdl[i] += dl[i];
            pdr[i] += dr[i];
        }
        if (pp)
            part_swap_p(pp);                            /* (A's sound back) */
    }
    }   /* (the parts) */
    if (sys.multi) {
        rz_part_mask = (1u << RZ_POLY) - 1u;
        rz_part = 0;
        memcpy(sum, psum, n * sizeof sum[0]);
        memcpy(dl, pdl, n * sizeof dl[0]);
        memcpy(dr, pdr, n * sizeof dr[0]);
    }
    }
    {
        int32_t l[CTL], r[CTL];
        fx_shimmer(sum, l, r, n);                       /* (its tank fed the middle; its dry part panned here) */
        for (i = 0; i < n; i++) {
            int32_t d = sh_dry0 + shm.ds * (int32_t)(i + 1u);   /* (MIX glided: fx_shimmer) */
            l[i] -= (int32_t)(((int64_t)dl[i] * d) >> 15);
            r[i] -= (int32_t)(((int64_t)dr[i] * d) >> 15);
        }
        if (!synth_light)
            spk_bass(l, r, n);
        {   /* the output's level (the ENV light: lit while the sound rings, the FX's tail too), a peak, falling */
            uint32_t pk = 0;
            for (i = 0; i < n; i++) {
                uint32_t a = (uint32_t)(l[i] < 0 ? -l[i] : l[i]), b = (uint32_t)(r[i] < 0 ? -r[i] : r[i]);
                pk = a > pk ? a : pk;
                pk = b > pk ? b : pk;
            }
            synth_out_lvl = pk > synth_out_lvl ? pk : synth_out_lvl - (synth_out_lvl >> 5) - (synth_out_lvl != 0u);
        }
        if (duck_req || duck_g < 4096) {         /* (the duck: down ~3 ms, up ~15 ms) */
            for (i = 0; i < n; i++) {
                duck_g = duck_req ? (duck_g > 32 ? duck_g - 32 : 0) : (duck_g < 4090 ? duck_g + 6 : 4096);
                l[i] = (int32_t)(((int64_t)l[i] * duck_g) >> 12);
                r[i] = (int32_t)(((int64_t)r[i] * duck_g) >> 12);
            }
            duck_low = (uint8_t)(duck_g == 0);
            if (duck_low)
                ksm_epoch++;                     /* (the change is made in silence: the knobs take it at once) */
        }
        {   /* the level (MASTER, CC 7, 11, 10) glided, a ramp through the block (Q12 x 256) */
            static lvg_t gl, gr;
            int32_t al, ar, sl, sr;
            lv_glide(&gl, ml << 8);
            lv_glide(&gr, mr << 8);
            al = gl.from;
            ar = gr.from;
            sl = (gl.v - al) / (int32_t)(n ? n : 1u);
            sr = (gr.v - ar) / (int32_t)(n ? n : 1u);
            for (i = 0; i < n; i++) {
                al += sl;
                ar += sr;
                l[i] = (int32_t)(((int64_t)soft_clip(l[i]) * (i + 1u == n ? gl.v : al)) >> 20);
                r[i] = (int32_t)(((int64_t)soft_clip(r[i]) * (i + 1u == n ? gr.v : ar)) >> 20);
            }
        }
        tape_run(l, r, n);                              /* (the tape: recorded from it, played under it) */
        binaural(l, r, n);                              /* (BINAURAL, last: the speakers' stereo on headphones) */
        for (i = 0; i < n; i++) {
            out[2u * i] = clamp(l[i], -32767, 32767);
            out[2u * i + 1u] = clamp(r[i], -32767, 32767);
        }
    }
    sys.voices = (uint8_t)busy;
}

#include "arp.c"                                 /* the arpeggiator (keys.c drives it) */
#include "karma.c"                               /* KARMA: the phrase generator (SEQ) */
static struct {                                 /* keys.c's MOD ENV on a parameter (ui.c: its push shown, saved without it) */
    uint32_t env, ons;
    uint8_t stage, target;
    int16_t moved;                               /* what it added to the parameter now (after the 0 .. 127 limits) */
} menv_p;
#include "feg.c"                                 /* FREE EG: a knob recorded, played onto a parameter */
#include "tape.c"                                /* TAPE: the four-track reel-to-reel (LFO) */
