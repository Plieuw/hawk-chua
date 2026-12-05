/* SPDX-License-Identifier: GPL-3.0-only */
/* LIMINAL basis: the sound. Deliberately bare: NVOICE sine voices with a short attack and an exponential release,
 * velocity on the level, the MASTER pot on the sum. It is a placeholder for the MUSICAL ENGINE of the LIMINAL
 * design document; what matters here is the frame around it:
 *
 *   synth_note_on / synth_note_off / synth_all_off   (audio ISR: events.c calls them)
 *   synth_render(out, n)                             (audio ISR: n <= CTL frames of Q15 stereo, L R L R ..)
 *
 * The second core (hal/fm1_cpu1.h, Felucca's job hand-over): every other sounding voice is rendered on core 1 into
 * its own bus while core 0 renders the rest; core 0 then adds that bus in. A voice's render touches only that voice
 * and the shared read-only tables, so the sum is bit for bit what one core makes (tests/liminal_test.c checks it).
 * If core 1 never answered, or stopped (it is then held for good), C1_RUN takes nothing and core 0 renders all. */

#ifndef C1_RUN                                   /* (host tests without a second core) */
#define C1_ON() 0
#define C1_RUN(fn, arg) 0
#define C1_WAIT() 0
#endif

/* phase increments per MIDI note at the I2S clock (~44,117.6 Hz): 2^32 x f / fs */
static const uint32_t NOTE_INC[128] = {
    795935u, 843264u, 893407u, 946532u, 1002816u, 1062446u, 1125622u, 1192555u,
    1263468u, 1338598u, 1418195u, 1502526u, 1591870u, 1686528u, 1786814u, 1893064u,
    2005631u, 2124892u, 2251245u, 2385111u, 2526937u, 2677196u, 2836391u, 3005051u,
    3183741u, 3373056u, 3573628u, 3786127u, 4011262u, 4249784u, 4502490u, 4770221u,
    5053874u, 5354393u, 5672781u, 6010102u, 6367482u, 6746112u, 7147257u, 7572255u,
    8022524u, 8499568u, 9004979u, 9540443u, 10107747u, 10708785u, 11345563u, 12020205u,
    12734963u, 13492224u, 14294513u, 15144509u, 16045049u, 16999137u, 18009958u, 19080886u,
    20215494u, 21417570u, 22691125u, 24040410u, 25469927u, 26984448u, 28589026u, 30289018u,
    32090097u, 33998274u, 36019916u, 38161772u, 40430989u, 42835141u, 45382251u, 48080820u,
    50939854u, 53968895u, 57178053u, 60578037u, 64180194u, 67996547u, 72039832u, 76323544u,
    80861978u, 85670281u, 90764501u, 96161639u, 101879708u, 107937791u, 114356106u, 121156073u,
    128360388u, 135993094u, 144079665u, 152647087u, 161723955u, 171340562u, 181529002u, 192323278u,
    203759416u, 215875581u, 228712211u, 242312147u, 256720777u, 271986189u, 288159329u, 305294175u,
    323447911u, 342681124u, 363058004u, 384646557u, 407518831u, 431751162u, 457424422u, 484624294u,
    513441554u, 543972377u, 576318658u, 610588349u, 646895822u, 685362249u, 726116009u, 769293114u,
    815037663u, 863502324u, 914848844u, 969248588u, 1026883108u, 1087944755u, 1152637316u, 1221176698u,
};
/* one sine period, 256 steps and the first again (for the interpolation), Q15 */
static const int16_t SINE[257] = {
    0, 804, 1608, 2410, 3212, 4011, 4808, 5602, 6393, 7179, 7962, 8739, 9512, 10278, 11039, 11793,
    12539, 13279, 14010, 14732, 15446, 16151, 16846, 17530, 18204, 18868, 19519, 20159, 20787, 21403, 22005, 22594,
    23170, 23731, 24279, 24811, 25329, 25832, 26319, 26790, 27245, 27683, 28105, 28510, 28898, 29268, 29621, 29956,
    30273, 30571, 30852, 31113, 31356, 31580, 31785, 31971, 32137, 32285, 32412, 32521, 32609, 32678, 32728, 32757,
    32767, 32757, 32728, 32678, 32609, 32521, 32412, 32285, 32137, 31971, 31785, 31580, 31356, 31113, 30852, 30571,
    30273, 29956, 29621, 29268, 28898, 28510, 28105, 27683, 27245, 26790, 26319, 25832, 25329, 24811, 24279, 23731,
    23170, 22594, 22005, 21403, 20787, 20159, 19519, 18868, 18204, 17530, 16846, 16151, 15446, 14732, 14010, 13279,
    12539, 11793, 11039, 10278, 9512, 8739, 7962, 7179, 6393, 5602, 4808, 4011, 3212, 2410, 1608, 804,
    0, -804, -1608, -2410, -3212, -4011, -4808, -5602, -6393, -7179, -7962, -8739, -9512, -10278, -11039, -11793,
    -12539, -13279, -14010, -14732, -15446, -16151, -16846, -17530, -18204, -18868, -19519, -20159, -20787, -21403, -22005, -22594,
    -23170, -23731, -24279, -24811, -25329, -25832, -26319, -26790, -27245, -27683, -28105, -28510, -28898, -29268, -29621, -29956,
    -30273, -30571, -30852, -31113, -31356, -31580, -31785, -31971, -32137, -32285, -32412, -32521, -32609, -32678, -32728, -32757,
    -32767, -32757, -32728, -32678, -32609, -32521, -32412, -32285, -32137, -31971, -31785, -31580, -31356, -31113, -30852, -30571,
    -30273, -29956, -29621, -29268, -28898, -28510, -28105, -27683, -27245, -26790, -26319, -25832, -25329, -24811, -24279, -23731,
    -23170, -22594, -22005, -21403, -20787, -20159, -19519, -18868, -18204, -17530, -16846, -16151, -15446, -14732, -14010, -13279,
    -12539, -11793, -11039, -10278, -9512, -8739, -7962, -7179, -6393, -5602, -4808, -4011, -3212, -2410, -1608, -804,
    0,
};

enum { ST_OFF, ST_ATK, ST_SUS, ST_REL };
#define ENV_ONE (1 << 24)
#define ATK_STEP (ENV_ONE / 220)                 /* ~5 ms to full */
#define REL_SHIFT 12                             /* release: ~93 ms time constant */
#define ENV_FLOOR (1 << 10)                      /* below this the voice is off (~-84 dB) */

typedef struct {
    uint8_t stage, note, vel;
    uint32_t phase, inc;
    int32_t env;                                 /* 0 .. ENV_ONE */
    uint32_t age;                                /* when it started (the oldest is stolen) */
} voice_t;
static voice_t voice[NVOICE];
static uint32_t voice_clock;
static uint32_t c1_blocks;                       /* blocks in which core 1 rendered voices (the screen shows it) */

static inline int32_t sine_at(uint32_t ph)
{
    uint32_t i = ph >> 24, f = (ph >> 9) & 0x7FFFu;
    int32_t a = SINE[i], b = SINE[i + 1u];
    return a + (((b - a) * (int32_t)f) >> 15);
}

/* one voice, n frames, added into bus (mono, Q15 x velocity / 128) */
static void voice_render(voice_t *v, uint32_t n, int32_t *bus)
{
    uint32_t i;
    int32_t g = v->vel + 1;
    for (i = 0; i < n; i++) {
        if (v->stage == ST_ATK) {
            v->env += ATK_STEP;
            if (v->env >= ENV_ONE) {
                v->env = ENV_ONE;
                v->stage = ST_SUS;
            }
        } else if (v->stage == ST_REL) {
            v->env -= (v->env >> REL_SHIFT) + 1;
            if (v->env < ENV_FLOOR) {
                v->env = 0;
                v->stage = ST_OFF;
                break;
            }
        }
        bus[i] += (((sine_at(v->phase) * (v->env >> 9)) >> 15) * g) >> 7;
        v->phase += v->inc;
    }
}

/* core 1's job: the voices in arg's low 8 bits (NVOICE <= 8), n = arg >> 8 frames, into c1_bus */
static int32_t c1_bus[CTL];
static void c1_voices(uint32_t arg)
{
    uint32_t k, n = arg >> 8, i;
    for (i = 0; i < n; i++)
        c1_bus[i] = 0;
    for (k = 0; k < NVOICE; k++)
        if (arg >> k & 1u)
            voice_render(&voice[k], n, c1_bus);
}

static void synth_note_on(uint32_t note, uint32_t vel)
{
    uint32_t k, pick = NVOICE, oldest = 0xFFFFFFFFu;
    note &= 127u;
    for (k = 0; k < NVOICE; k++)                 /* the same note again: its voice (never two of one note) */
        if (voice[k].stage != ST_OFF && voice[k].note == note) {
            pick = k;
            break;
        }
    if (pick == NVOICE)
        for (k = 0; k < NVOICE; k++)
            if (voice[k].stage == ST_OFF) {
                pick = k;
                break;
            }
    if (pick == NVOICE)                          /* all busy: the oldest */
        for (k = 0; k < NVOICE; k++)
            if (voice[k].age < oldest) {
                oldest = voice[k].age;
                pick = k;
            }
    {
        voice_t *v = &voice[pick];
        if (v->stage == ST_OFF)
            v->phase = 0;                        /* (a voice taken over keeps its phase: no click) */
        v->note = (uint8_t)note;
        v->vel = (uint8_t)(vel & 127u);
        v->inc = NOTE_INC[note];
        v->stage = ST_ATK;
        v->age = ++voice_clock;
    }
    sys.last_note = (uint8_t)note;
    sys.last_vel = (uint8_t)vel;
}

static void synth_note_off(uint32_t note)
{
    uint32_t k;
    for (k = 0; k < NVOICE; k++)
        if (voice[k].note == (note & 127u) && (voice[k].stage == ST_ATK || voice[k].stage == ST_SUS))
            voice[k].stage = ST_REL;
}

static void synth_all_off(void)
{
    uint32_t k;
    for (k = 0; k < NVOICE; k++)
        if (voice[k].stage != ST_OFF)
            voice[k].stage = ST_REL;
}

static void synth_kill(void)                     /* (tests) silence at once */
{
    uint32_t k;
    for (k = 0; k < NVOICE; k++) {
        voice[k].stage = ST_OFF;
        voice[k].env = 0;
    }
}

static void synth_render(int32_t *out, uint32_t n)
{
    int32_t sum[CTL];
    uint32_t k, i, busy = 0, own = 0, mask = 0, nv = 0;
    for (i = 0; i < n; i++)
        sum[i] = 0;
    for (k = 0; k < NVOICE; k++)
        if (voice[k].stage != ST_OFF) {
            nv++;
            if (busy++ & 1u)
                mask |= 1u << k;                 /* every other sounding voice: core 1's */
            else
                own |= 1u << k;
        }
    if (!C1_ON() || !mask || !C1_RUN(c1_voices, mask | n << 8)) {
        own |= mask;
        mask = 0;
    }
    c1_blocks += mask != 0;
    for (k = 0; k < NVOICE; k++)
        if (own >> k & 1u)
            voice_render(&voice[k], n, sum);
    if (mask) {
        if (C1_WAIT())                           /* it stopped answering (held from now on): its voices here */
            c1_voices(mask | n << 8);
        for (i = 0; i < n; i++)
            sum[i] += c1_bus[i];
    }
    {
        int32_t m = sys.master_q12;
        for (i = 0; i < n; i++) {
            int32_t s = ((sum[i] >> 2) * m) >> 12;   /* (8 voices at full: +6 dB over a single one, then MASTER) */
            s = clamp(s, -32767, 32767);
            out[2u * i] = s;
            out[2u * i + 1u] = s;
        }
    }
    sys.voices = (uint8_t)nv;
}
