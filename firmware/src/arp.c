/* SPDX-License-Identifier: GPL-3.0-only WITH GPL-3.0-linking-exception */
/* The arpeggiator (ARP), in the audio ISR with the keys (keys.c): the notes held (keys and MIDI in) are not played
 * but collected; at each step the pattern picks which of them sounds, in which octave, how loud and how long.
 *
 * The clock: MIDI clock (USB or TRS, 24 a quarter note) while it comes in (START restarts the pattern); without it
 * (none for 0.5 s) the arpeggiator runs on its own at BPM (40 .. 250, the ARP page).
 *
 *   ARP page   KNOB 1 BPM (EXT while MIDI clock comes in: its tempo shown), KNOB 2 SUBDIVIDE (the AN1x's ten:
 *              3/8 .. 1/32, dotted and triplets), KNOB 3 GATE, KNOB 4 SWING (50 .. 83 %, as the AN1x);
 *              ALGORITHM the pattern; SELECT LATCH (as KARMA's)
 *
 * The patterns: the Yamaha AN1x's thirty Arpeggiator Types (1-15 orders, 16-30 step patterns) and two of the DJX's,
 * see ARP_STEPS.
 *
 *   arp_add(note, vel), arp_remove(note)   keys.c: a note held, let go (with ARP on)
 *   arp_block(n)                          keys.c: the clock and the steps, once a block (n samples)
 *   arp_midi_rt(status)                   keys.c: MIDI realtime in: F8 clock, FA start, FB continue, FC stop */
/* the notes it plays (and KARMA's) go here: the synth, and USB MIDI out on the TX channel (if on: the GLO page) */
static uint8_t gen_ch[128], gen_out[128];
static uint8_t gen_q[128];                       /* each note made: the one it sounds as (+1; LOGIC's NOTE QUANT) */
static uint32_t gen_n;                           /* notes made (the tests count them) */
static uint32_t logic_q(uint32_t note);          /* (the CHORD page's note quantize, below) */
static uint32_t karma_pcs(uint32_t *lo);         /* (karma.c: the chord KARMA holds, as pitch classes) */
/* the notes the ARP and KARMA sound, for the keys' LEDs (ui.c ui_leds): live while on, seen since the UI last looked
 * (a short step still lights a frame); set here in the audio interrupt, read and seen cleared by the main loop */
static volatile uint32_t gen_live[4], gen_seen[4];
static void gen_lit(uint32_t note, int on)
{
    uint32_t b = 1u << (note & 31u), w = (note >> 5) & 3u;
    if (on) {
        gen_live[w] |= b;
        gen_seen[w] |= b;
    } else
        gen_live[w] &= ~b;
}
/* SYNC (ble_app.c, Bluetooth): the notes the ARP and KARMA play, sounded that many samples late (their LEDs and the
   MIDI out not), so a FM-1 following this one's clock over Bluetooth plays with it; the keys played by hand stay at
   once. A queue in order (one delay for all); arp_block sounds what is due, a block at a time. */
#if FELUCCA_BLE_RUNTIME
#define GEN_SYNC() ble_app_sync_samples()
#else
#define GEN_SYNC() 0u
#endif
#define GQN 32u
static struct { uint32_t t; uint8_t note, vel, on; } gq[GQN] __attribute__((section(".pool"), aligned(4)));   /* (the pool:
                                                  * RAM's headroom is spent) */
static uint32_t gq_r, gq_w, gen_t;
static void gen_play(uint32_t on, uint32_t note, uint32_t vel)
{
    uint32_t d = GEN_SYNC();
    if ((!d && gq_r == gq_w) || gq_w - gq_r >= GQN) {
        if (on)
            play_on(note, vel);
        else
            play_off(note);
        return;
    }
    gq[gq_w % GQN].t = gen_t + d;
    gq[gq_w % GQN].note = (uint8_t)note;
    gq[gq_w % GQN].vel = (uint8_t)vel;
    gq[gq_w % GQN].on = (uint8_t)on;
    gq_w++;
}
static void gen_due(uint32_t n)                  /* (arp_block: a block on; what is due sounds) */
{
    gen_t += n;
    while (gq_r != gq_w && (int32_t)(gen_t - gq[gq_r % GQN].t) >= 0) {
        uint32_t i = gq_r++ % GQN;
        if (gq[i].on)
            play_on(gq[i].note, gq[i].vel);
        else
            play_off(gq[i].note);
    }
}
static void gen_on(uint32_t note, uint32_t vel)
{
    uint32_t q = logic_q(note);
    gen_n++;
    if (gen_q[note] && gen_q[note] - 1u != q) {  /* (moved since: the one it sounded as ends) */
        gen_play(0, gen_q[note] - 1u, 0);
        gen_lit(gen_q[note] - 1u, 0);
    }
    gen_lit(q, 1);
    gen_q[note] = (uint8_t)(q + 1u);
    note = q;
    gen_play(1, note, vel);
    if (gen_out[note])                           /* (the same note again: its old one ends first) */
        midi_out_event(0x08u | (0x80u | gen_ch[note]) << 8 | note << 16);
    gen_out[note] = 0;
    if (sys.midi_usb & 2u) {
        gen_ch[note] = (uint8_t)(sys.midi_tx & 15u);
        gen_out[note] = 1;
        midi_out_event(0x09u | (0x90u | gen_ch[note]) << 8 | note << 16 | vel << 24);
    }
}
static void gen_off(uint32_t note)
{
    if (gen_q[note & 127u]) {                    /* (what it sounds as) */
        uint32_t q = gen_q[note & 127u] - 1u;
        gen_q[note & 127u] = 0;
        note = q;
    }
    gen_lit(note, 0);
    gen_play(0, note, 0);
    if (gen_out[note]) {
        gen_out[note] = 0;
        midi_out_event(0x08u | (0x80u | gen_ch[note]) << 8 | note << 16);
    }
}

#define ARP_MAXN 16                              /* notes held at most */
#define ARP_EXT_TIMEOUT 22050u                   /* samples without a clock: back on its own tempo (0.5 s) */

/* the note values (the AN1x's ten Arpeggio Subdivide settings): MIDI clocks a step (24 a quarter note) */
#define ARP_NDIV 10
static const uint8_t ARP_TPS[ARP_NDIV] = {36, 24, 18, 16, 12, 9, 8, 6, 4, 3};
static const char *const ARP_DIV_NAME[ARP_NDIV] = {"3/8", "1/4", "3/16", "1/6", "1/8", "3/32", "1/12", "1/16",
                                                   "1/24", "1/32"};

/* the patterns: the AN1x's thirty Arpeggiator Types (its Data List, p. 5: names and one-line comments) and two more
 * of the DJX's (its manual, p. 38). Types 1-15 are orders, worked out (UpDwB: the ends twice, as the DJX's
 * Up & Down B, "slightly different" from UpDwA); 16-30 are step patterns: the comments give their character only, the
 * steps are this firmware's reading of them (TekkEcho's "moving filter" as a velocity sweep: the gate opens wider).
 * A step: sel the held note by place (0 the lowest; past the highest: on into the next octave), or ARP_REST,
 * ARP_TIE (the last goes on), ARP_ALL (the chord), ARP_UPPER (the chord but the lowest: DAHouse's right hand),
 * ARP_PREV (an echo: the last note again); oct octaves up (-1 .. 3); acc 0 normal, 1 accent, 2 soft, 3 a ghost.
 * After the Roland MC-303's Arpeggio Styles (its manual, p. 38-41, 98: names and one-line descriptions; the steps
 * are this firmware's reading of them, as for the AN1x): ARP_TOP (the highest note held: SHAMISEN, 3 FINGER's
 * melody), ARP_GLS (GLISSANDO: semitone by semitone between the lowest and the highest held, up and down),
 * ARP_STRUP / ARP_STRDN (the chord strummed up from the lowest / down from the highest, a few ms a string: the
 * guitar styles), acc AM (muted: short, a little softer: the MC-303's MUTE beat patterns, slap bass, the guitars'
 * chops, reggae's skank) */
/* After Waldorf's arpeggiator (Blofeld, microQ: its step types): ARP_NEXT (NORMAL: the next note of an up order
 * through the notes held, going on from step to step whatever the pattern does in between; the step's octave over
 * it, folded into the chord's register as every pattern),
 * ARP_NEXTD (the same down), ARP_FIRST / ARP_LAST (the first / last note played), ARP_FL (FIRST + LAST together),
 * ARP_RND (a held note at random) */
enum { ARP_REST = 100, ARP_TIE, ARP_ALL, ARP_UPPER, ARP_PREV, ARP_TOP, ARP_GLS, ARP_STRUP, ARP_STRDN,
       ARP_NEXT, ARP_NEXTD, ARP_FIRST, ARP_LAST, ARP_FL, ARP_RND };
enum { AN, AA, AS, AG, AM };                     /* (accents; AM muted) */
typedef struct { uint8_t sel; int8_t oct; uint8_t acc; } arp_step_t;
typedef struct { const char *name; uint8_t n; arp_step_t s[32]; } arp_pat_t;
#define R_ {ARP_REST, 0, AN}
#define C_(a) {ARP_ALL, 0, a}
#define U_(a) {ARP_UPPER, 0, a}
#define E_(a) {ARP_PREV, 0, a}
static const arp_pat_t ARP_STEPS[] = {
    {"TECHNO-A", 16, {{0, -1, AA}, {0, 0, AS}, {1, 0, AN}, {0, 0, AS}, {0, -1, AN}, {0, 0, AS}, {2, 0, AN}, {0, 0, AS},
                      {0, -1, AA}, {0, 0, AS}, {1, 0, AN}, {0, 0, AS}, {0, -1, AN}, {0, 0, AS}, {3, 0, AA}, {2, 0, AS}}},
    {"TECHNO-B", 16, {{0, 0, AA}, R_, {0, 0, AN}, {1, 0, AN}, R_, {2, 0, AA}, {0, 0, AN}, R_,
                      {0, 1, AN}, R_, {1, 0, AN}, {2, 0, AN}, R_, {0, 0, AA}, R_, {2, 0, AS}}},
    {"TECHNO-C", 16, {{0, 0, AA}, {1, 0, AN}, {2, 0, AN}, {3, 0, AN}, {0, 1, AA}, {1, 1, AN}, {2, 1, AN}, {3, 1, AN},
                      {3, 1, AA}, {2, 1, AN}, {1, 1, AN}, {0, 1, AN}, {3, 0, AA}, {2, 0, AN}, {1, 0, AN}, {0, 0, AS}}},
    {"TECHNO-D", 16, {{0, 0, AA}, {0, 0, AS}, {0, 0, AG}, {0, 0, AS}, {1, 0, AA}, {0, 0, AS}, {0, 0, AG}, {0, 0, AS},
                      {0, 0, AA}, {0, 0, AS}, {2, 0, AN}, {0, 0, AS}, {1, 0, AA}, {0, 0, AG}, {0, 0, AS}, {0, 0, AS}}},
    {"DA HOUSE", 16, {{0, -1, AA}, R_, U_(AN), R_, {0, -1, AN}, {0, -1, AS}, U_(AA), R_,
                      {0, -1, AA}, R_, U_(AN), {0, 0, AS}, R_, {0, -1, AN}, U_(AA), R_}},
    {"SYNCOPA A", 16, {{0, 0, AA}, R_, R_, {1, 0, AN}, R_, {2, 0, AN}, R_, {0, 1, AA},
                       R_, R_, {1, 0, AN}, R_, {2, 0, AA}, R_, {1, 0, AS}, R_}},
    {"SYNCOPA B", 16, {{0, -1, AA}, R_, {0, 2, AN}, {1, 0, AN}, R_, {2, 1, AA}, {0, -1, AN}, R_,
                         {1, 2, AN}, R_, {0, 0, AA}, {2, 2, AS}, R_, {1, -1, AN}, {0, 1, AA}, R_}},
    {"SYNCO ECHO", 16, {{0, 0, AA}, R_, E_(AS), {1, 0, AN}, R_, E_(AG), {2, 0, AA}, R_,
                        E_(AS), {0, 1, AN}, R_, E_(AG), {1, 0, AA}, E_(AS), R_, E_(AG)}},
    {"TEKK ECHO A", 16, {{0, 0, AG}, E_(AG), {1, 0, AS}, E_(AG), {2, 0, AS}, E_(AS), {0, 1, AN}, E_(AS),
                         {1, 1, AN}, E_(AS), {2, 1, AA}, E_(AN), {0, 2, AA}, E_(AN), {2, 1, AA}, E_(AS)}},
    {"TEKK ECHO B", 16, {{0, 2, AA}, E_(AN), {2, 1, AA}, E_(AN), {1, 1, AA}, E_(AS), {0, 1, AN}, E_(AS),
                         {2, 0, AN}, E_(AS), {1, 0, AS}, E_(AG), {0, 0, AS}, E_(AG), {1, 0, AG}, E_(AG)}},
    {"PULSE LINE", 32, {{0, 0, AA}, {0, 0, AS}, {0, 2, AN}, {0, 0, AS}, {0, 0, AA}, {0, 3, AG}, {0, 0, AS}, {0, 1, AN},
                   {0, 0, AA}, {0, 0, AS}, {0, 2, AN}, {0, 0, AS}, {0, 0, AA}, {0, 1, AN}, {0, 3, AG}, {0, 0, AS},
                   {1, 0, AA}, {1, 0, AS}, {1, 2, AN}, {1, 0, AS}, {1, 0, AA}, {1, 3, AG}, {1, 0, AS}, {1, 1, AN},
                   {0, 0, AA}, {0, 0, AS}, {0, 2, AN}, {0, 3, AG}, {0, 0, AA}, {0, 1, AN}, {0, 2, AS}, {0, 3, AG}}},
    {"BASSLINE A", 16, {{0, -1, AA}, {0, -1, AS}, R_, {0, 0, AN}, {0, -1, AN}, R_, {1, -1, AA}, {0, -1, AS},
                      {0, -1, AA}, R_, {0, 0, AN}, {0, -1, AS}, R_, {1, -1, AN}, {0, 0, AA}, {0, -1, AS}}},
    {"BASSLINE B", 16, {{0, -1, AA}, {0, -1, AG}, {0, 0, AS}, {0, -1, AA}, R_, {0, -1, AS}, {1, -1, AA}, {0, -1, AG},
                        {0, -1, AA}, {0, 0, AS}, R_, {0, -1, AN}, {1, -1, AA}, {0, -1, AG}, {0, 0, AA}, {0, -1, AS}}},
    {"BASSLINE C", 16, {{0, -1, AA}, R_, {1, -1, AN}, R_, {2, -1, AN}, R_, {1, -1, AN}, R_,
                        {0, -1, AA}, R_, {0, 0, AN}, R_, {2, -1, AN}, R_, {1, -1, AS}, {0, -1, AN}}},
    {"BASSLINE D", 16, {{0, -1, AA}, {0, 0, AS}, R_, {0, -1, AN}, {0, 0, AS}, R_, {0, -1, AA}, {1, 0, AN},
                        {0, -1, AN}, {0, 0, AS}, R_, {0, -1, AA}, {0, 0, AN}, {1, -1, AS}, {0, -1, AA}, {0, 0, AS}}},
    {"ECHO (DJX)", 32, {{0, 0, AA}, E_(AS), R_, E_(AG), {1, 0, AA}, E_(AS), R_, E_(AG), {2, 0, AA}, E_(AS), R_, E_(AG),
                  {3, 0, AA}, E_(AS), R_, E_(AG), {4, 0, AA}, E_(AS), R_, E_(AG), {3, 0, AA}, E_(AS), R_, E_(AG),
                  {2, 0, AA}, E_(AS), R_, E_(AG), {1, 0, AA}, E_(AS), R_, E_(AG)}},
    {"SWEEP (DJX)", 32, {{0, 0, AA}, {1, 0, AN}, {2, 0, AN}, {3, 0, AN}, {4, 0, AA}, {5, 0, AN}, {6, 0, AN}, {7, 0, AN},
                   {8, 0, AA}, {9, 0, AN}, {10, 0, AN}, {11, 0, AN}, {12, 0, AA}, {13, 0, AN}, {14, 0, AN}, {15, 0, AA},
                   {15, 0, AA}, {14, 0, AN}, {13, 0, AN}, {12, 0, AN}, {11, 0, AA}, {10, 0, AN}, {9, 0, AN}, {8, 0, AN},
                   {7, 0, AA}, {6, 0, AN}, {5, 0, AN}, {4, 0, AN}, {3, 0, AA}, {2, 0, AN}, {1, 0, AN}, {0, 0, AS}}},
    /* the MC-303's styles (see above) */
    {"GLISSANDO", 1, {{ARP_GLS, 0, AN}}},
    {"SYN BASS", 16, {{0, -1, AA}, {0, 0, AS}, {0, -1, AM}, {1, -1, AN}, {0, -1, AA}, {0, 0, AM}, {2, -1, AN}, {0, -1, AM},
                      {0, -1, AA}, {0, 0, AS}, {0, -1, AM}, {1, -1, AN}, {0, 0, AA}, {0, -1, AM}, {2, -1, AN}, {1, -1, AS}}},
    {"SLAP BASS", 16, {{0, -1, AA}, {0, -1, AM}, {0, 0, AA}, {0, -1, AM}, R_, {0, -1, AG}, {0, 0, AA}, {0, -1, AM},
                       {0, -1, AA}, R_, {0, 0, AA}, {0, -1, AM}, {0, -1, AG}, {1, -1, AN}, {0, 0, AA}, {0, -1, AM}}},
    {"WALK BASS", 8, {{0, -1, AA}, {1, -1, AN}, {2, -1, AN}, {1, -1, AS}, {0, -1, AA}, {2, -1, AN}, {0, 0, AN},
                      {2, -1, AS}}},
    {"RHYTHM GTR", 16, {C_(AA), C_(AM), R_, C_(AM), C_(AN), R_, C_(AM), C_(AA), R_, C_(AM), C_(AN), C_(AM),
                        R_, C_(AM), C_(AA), C_(AM)}},
    {"STRUM GTR", 8, {{ARP_STRDN, 0, AA}, R_, {ARP_STRDN, 0, AN}, {ARP_STRUP, 0, AS}, R_, {ARP_STRUP, 0, AS},
                      {ARP_STRDN, 0, AN}, {ARP_STRUP, 0, AS}}},
    {"3 FINGER", 8, {{0, -1, AA}, {ARP_TOP, 0, AN}, {2, -1, AN}, {1, 0, AS}, {0, -1, AA}, {ARP_TOP, 0, AN},
                     {2, -1, AN}, {ARP_TOP, 0, AS}}},
    {"PIANO BACK", 16, {{0, -1, AA}, R_, U_(AN), R_, {0, 0, AS}, R_, U_(AN), U_(AM), {0, -1, AA}, R_, U_(AN), R_,
                        {2, -1, AS}, R_, U_(AA), R_}},
    {"CLAVI CHORD", 16, {U_(AA), R_, U_(AM), U_(AN), R_, U_(AM), U_(AA), R_, U_(AM), U_(AN), R_, U_(AA), R_, U_(AM),
                         U_(AN), U_(AM)}},
    {"WALTZ", 6, {{0, -1, AA}, R_, U_(AN), R_, U_(AS), R_}},
    {"SWING WALTZ", 9, {{0, -1, AA}, R_, R_, U_(AN), R_, U_(AG), U_(AS), R_, U_(AG)}},
    {"REGGAE", 16, {{0, -1, AA}, R_, U_(AM), R_, R_, R_, U_(AM), R_, {0, -1, AN}, R_, U_(AM), R_, R_, R_, U_(AM),
                    U_(AG)}},
    {"PERCUSSION", 16, {{0, 0, AA}, {0, 0, AG}, {0, 1, AM}, {0, 0, AS}, {0, 0, AA}, {0, 1, AM}, R_, {0, 0, AS},
                        {0, 0, AA}, {0, 0, AG}, {0, 1, AM}, {0, 1, AN}, R_, {0, 0, AS}, {0, 1, AA}, {0, 0, AG}}},
    {"HARP", 16, {{0, 0, AS}, {1, 0, AS}, {2, 0, AS}, {3, 0, AN}, {4, 0, AN}, {5, 0, AN}, {6, 0, AN}, {7, 0, AA},
                  {8, 0, AA}, {9, 0, AA}, {10, 0, AA}, {11, 0, AA}, R_, R_, R_, R_}},
    {"SHAMISEN", 16, {{ARP_TOP, 0, AA}, R_, {ARP_TOP, 0, AM}, {0, 0, AN}, {1, 0, AN}, {ARP_TOP, 0, AA}, R_,
                      {ARP_TOP, -1, AM}, {ARP_TOP, 0, AA}, {2, 0, AN}, {ARP_TOP, 0, AM}, R_, {1, 0, AN}, {0, 0, AN},
                      {ARP_TOP, 0, AA}, R_}},
    {"BOUND BALL", 32, {{0, 1, AA}, R_, R_, R_, R_, R_, R_, R_, {0, 1, AA}, R_, R_, R_, R_, R_, {0, 1, AN}, R_, R_, R_,
                        R_, {0, 1, AN}, R_, R_, R_, {0, 1, AS}, R_, R_, {0, 1, AS}, R_, {0, 1, AG}, {0, 1, AG},
                        {0, 1, AG}, R_}},
    /* after Waldorf's step types (see above): the patterns are this firmware's own */
#define N_(a) {ARP_NEXT, 0, a}
#define D_(a) {ARP_NEXTD, 0, a}
#define F_(a) {ARP_FIRST, 0, a}
#define L_(a) {ARP_LAST, 0, a}
#define B_(a) {ARP_FL, 0, a}
#define X_(a) {ARP_RND, 0, a}
#define T_ {ARP_TIE, 0, AN}
    {"W PULSE", 16, {N_(AA), R_, N_(AN), N_(AS), R_, N_(AN), R_, N_(AS), N_(AA), R_, N_(AN), N_(AS), R_, N_(AN),
                     N_(AS), R_}},
    {"W FIRST LAST", 16, {B_(AA), N_(AN), N_(AS), N_(AN), L_(AA), N_(AN), N_(AS), N_(AN), F_(AA), N_(AN), N_(AS),
                          N_(AN), B_(AA), N_(AS), N_(AN), N_(AS)}},
    {"W CHORD CUT", 16, {C_(AA), R_, N_(AS), N_(AS), C_(AN), R_, N_(AN), N_(AS), C_(AA), R_, N_(AN), R_, C_(AN),
                         N_(AS), N_(AS), R_}},
    {"W GALLOP", 16, {N_(AA), N_(AS), N_(AS), R_, N_(AA), N_(AS), N_(AS), R_, N_(AA), N_(AS), N_(AS), R_, N_(AA),
                      N_(AG), N_(AS), N_(AN)}},
    {"W ECHO WALK", 16, {N_(AA), E_(AS), N_(AN), E_(AG), N_(AA), E_(AS), R_, N_(AN), N_(AA), E_(AS), N_(AN), E_(AG),
                         N_(AA), R_, E_(AS), E_(AG)}},
    {"W SPARKLE", 16, {N_(AA), X_(AS), N_(AN), X_(AG), N_(AA), X_(AS), N_(AN), R_, N_(AA), X_(AS), N_(AN), X_(AG),
                       N_(AA), R_, X_(AS), X_(AG)}},
    {"W DOWNHILL", 16, {D_(AA), T_, D_(AN), D_(AS), D_(AA), T_, D_(AN), D_(AS), D_(AA), D_(AS), D_(AN), D_(AS),
                        D_(AA), T_, D_(AN), R_}},
    {"W PEDAL", 16, {F_(AA), N_(AN), F_(AS), N_(AN), F_(AA), N_(AN), F_(AS), N_(AN), L_(AA), N_(AN), L_(AS), N_(AN),
                     L_(AA), N_(AN), L_(AS), N_(AN)}},
    {"W OFFBEAT", 16, {R_, N_(AA), R_, N_(AN), R_, N_(AA), R_, N_(AS), R_, N_(AA), R_, N_(AN), R_, N_(AA), N_(AS),
                       N_(AG)}},
    {"W THREES", 12, {N_(AA), R_, N_(AN), N_(AA), R_, N_(AN), N_(AA), R_, N_(AN), N_(AS), R_, N_(AG)}},
    {"W STAB SEQ", 16, {C_(AA), R_, R_, C_(AN), R_, R_, C_(AA), R_, R_, C_(AN), R_, R_, C_(AA), R_, C_(AS), R_}},
    {"W TIED LEAD", 16, {N_(AA), T_, N_(AN), T_, N_(AA), N_(AN), T_, N_(AS), N_(AA), T_, T_, N_(AN), N_(AA), T_,
                         N_(AS), N_(AN)}},
    {"W BOUNCE UP", 8, {F_(AA), N_(AN), F_(AS), N_(AN), F_(AA), N_(AN), F_(AS), N_(AA)}},
    {"W RANDOM ACC", 16, {X_(AA), X_(AN), X_(AS), X_(AN), X_(AA), X_(AG), X_(AN), X_(AS), X_(AA), X_(AN), X_(AS),
                          X_(AG), X_(AA), X_(AS), X_(AN), X_(AG)}},
#undef N_
#undef D_
#undef F_
#undef L_
#undef B_
#undef X_
#undef T_
};
#undef R_
#undef C_
#undef U_
#undef E_
#define ARP_NSTEPS (sizeof ARP_STEPS / sizeof ARP_STEPS[0])
/* the order types, the AN1x's 1-15: up, down, up & down A (the ends once), B (the ends twice), random, each over
 * 1, 2, 4 octaves */
enum { AT_UP1, AT_UP2, AT_UP4, AT_DN1, AT_DN2, AT_DN4, AT_UD1, AT_UD2, AT_UD4, AT_UDB1, AT_UDB2, AT_UDB4, AT_RND1,
       AT_RND2, AT_RND4, AT_BASIC };
#define AT_UP AT_UP2                             /* (tests: up over two octaves) */
#define AT_UPDOWN AT_UD2
#define AT_UDB AT_UDB1
static const char *const ARP_BASIC_NAME[AT_BASIC] = {"UP OCT1", "UP OCT2", "UP OCT4", "DOWN OCT1", "DOWN OCT2",
                                                     "DOWN OCT4", "UPDW A OCT1", "UPDW A OCT2", "UPDW A OCT4",
                                                     "UPDW B OCT1", "UPDW B OCT2", "UPDW B OCT4", "RANDOM OCT1",
                                                     "RANDOM OCT2", "RANDOM OCT4"};
#define ARP_NTYPE (AT_BASIC + ARP_NSTEPS)
static const char *arp_type_name(uint32_t t)
{
    t %= ARP_NTYPE;
    return t < AT_BASIC ? ARP_BASIC_NAME[t] : ARP_STEPS[t - AT_BASIC].name;
}

static struct {
    uint8_t note[ARP_MAXN], vel[ARP_MAXN];       /* held, in the order played */
    uint8_t n;
    uint8_t keys;                                /* notes held by a key or MIDI now (HOLD: the set is kept at 0) */
    uint8_t on[ARP_MAXN], non;                   /* sounding now (their note offs at the gate) */
    uint32_t step, pos;                          /* steps since the start; place in the pattern */
    uint32_t t, len;                             /* samples since this step, its length (samples) */
    uint32_t gate;                               /* samples into the step: the notes off */
    uint32_t q8;                                 /* own clock: time in the step, Q8 samples */
    uint32_t ext_age, ticks, tick_len;           /* since the last MIDI clock; clocks in this step; their spacing */
    uint32_t clk, starts;                        /* MIDI clocks since START, STARTs seen (feg.c follows them) */
    uint32_t tick_t;
    uint32_t qt, qn, qlen;                       /* (the tempo measured over a quarter: 24 clocks' samples; clocks are
                                                  * seen once a block, so one clock's spacing jumps by a block) */
    uint32_t rng;
    uint8_t running;                             /* a step is due at the next block (the first note at once) */
    uint32_t swing_wait;                         /* a swung step: samples into the step it is due at (0: none) */
    uint32_t gls;                                /* GLISSANDO: semitones played */
    uint8_t pend[ARP_MAXN], pvel[ARP_MAXN], npend;   /* a strum's strings to come (one each ARP_STRUM samples) */
    uint32_t pt;                                 /* samples to the next of them */
    uint32_t lt;                                 /* LOGIC: clocks since KARMA's phrase started (its steps on them) */
    uint32_t gpos, ggpos;                        /* GROOVE: steps since the start (the VELOCITY SEQ's, the GATE SEQ's) */
    uint32_t bclk;                               /* its own clock: MIDI clocks since it started (its bars: 96) */
    uint8_t lslave;                              /* LOGIC: on KARMA's clock (joined at a bar of it, or it at one of ours) */
    uint8_t krun;                                /* LOGIC: KARMA's phrase plays (karma.c sets it) */
    uint8_t bar_now;                             /* this block a step on a bar of our own clock (KARMA joins there) */
    int32_t vmul;                                /* GROOVE: this step's velocity, % */
    uint8_t lpass;                               /* LOGIC: the swung step waiting lets its notes through */
} arp = {.rng = 0x2545F491u, .ext_age = 0xFFFFFFFFu, .vmul = 100};

/* the ARP page's picture (ui.c): the last steps played, their notes (0: a rest) */
static struct { uint8_t note[32], gate[32]; volatile uint32_t w; } arp_view;   /* (gate: % of the step; 128 + : a tie) */
static uint8_t arp_vtie;

#define ARP_STRUM 529u                           /* samples between a strum's strings (12 ms) */
static void arp_off_all(void)
{
    uint32_t i;
    arp.npend = 0;
    for (i = 0; i < arp.non; i++)
        gen_off(arp.on[i]);
    arp.non = 0;
}

static void arp_reset(void)                      /* everything let go, the pattern from its start */
{
    arp_off_all();
    arp.n = arp.keys = 0;
    arp.step = arp.pos = 0;
    arp.running = 0;
}

static void arp_add(uint32_t note, uint32_t vel)
{
    uint32_t i;
    if (!arp.keys && sys.arp_hold) {             /* HOLD: a new chord after all were let go replaces the old */
        arp.n = 0;
    }
    arp.keys++;
    for (i = 0; i < arp.n; i++)
        if (arp.note[i] == note)
            return;
    if (arp.n >= ARP_MAXN)
        return;
    arp.note[arp.n] = (uint8_t)note;
    arp.vel[arp.n] = (uint8_t)vel;
    if (!arp.n++) {                              /* the first note: the pattern starts with it, now */
        arp.pos = 0;
        arp.running = 1;
        arp.q8 = 0;
    }
}

static void arp_remove(uint32_t note)
{
    uint32_t i, j;
    if (arp.keys)
        arp.keys--;
    if (sys.arp_hold)                            /* (latched: they stay) */
        return;
    for (i = 0; i < arp.n; i++)
        if (arp.note[i] == note) {
            for (j = i; j + 1u < arp.n; j++) {
                arp.note[j] = arp.note[j + 1u];
                arp.vel[j] = arp.vel[j + 1u];
            }
            arp.n--;
            break;
        }
    if (!arp.n)
        arp_off_all();
}

static void arp_hold_released(void)              /* HOLD turned off: the notes no longer held go */
{
    if (!arp.keys) {
        arp.n = 0;
        arp_off_all();
    }
}

/* the held notes low to high (into s[]; their velocities into v[]) */
/* the CHORD page (SEQ pressed twice; LOGIC's place before 2.1.8): the notes held, low to high, inverted and voiced
 * before the ARP or KARMA plays them. INVERT +k: the lowest an octave up, k times (-k: the highest down); VOICING
 * DROP 2 / DROP 3: the second / third from the top an octave down, OPEN: every second from the bottom an octave up.
 * The same pitch twice (an octave fold onto a note held): once. -> the count */
static void chord_sort(uint8_t *s, uint8_t *v, uint32_t n)
{
    uint32_t i, j;
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && s[j - 1u] > s[j]; j--) {
            uint8_t t = s[j]; s[j] = s[j - 1u]; s[j - 1u] = t;
            t = v[j]; v[j] = v[j - 1u]; v[j - 1u] = t;
        }
}
static uint32_t chord_voice(uint8_t *s, uint8_t *v, uint32_t n)
{
    int32_t k = sys.c_inv;
    uint32_t i, m;
    if (n < 2u)
        return n;
    for (; k > 0 && s[0] <= 115u; k--) {
        s[0] = (uint8_t)(s[0] + 12u);
        chord_sort(s, v, n);
    }
    for (; k < 0 && s[n - 1u] >= 12u; k++) {
        s[n - 1u] = (uint8_t)(s[n - 1u] - 12u);
        chord_sort(s, v, n);
    }
    switch (sys.c_voice & 3u) {
    case 1: if (n >= 3u && s[n - 2u] >= 12u) s[n - 2u] = (uint8_t)(s[n - 2u] - 12u); break;
    case 2: if (n >= 4u && s[n - 3u] >= 12u) s[n - 3u] = (uint8_t)(s[n - 3u] - 12u); break;
    case 3: for (i = 1; i < n; i += 2u) if (s[i] <= 115u) s[i] = (uint8_t)(s[i] + 12u); break;
    default: break;
    }
    chord_sort(s, v, n);
    for (i = 1, m = 1; i < n; i++)
        if (s[i] != s[m - 1u]) {
            s[m] = s[i];
            v[m++] = v[i];
        }
    return m;
}

static uint32_t arp_sorted(uint8_t *s, uint8_t *v)
{
    uint32_t i, j, n = arp.n;
    for (i = 0; i < n; i++) {
        s[i] = arp.note[i];
        v[i] = arp.vel[i];
    }
    for (i = 1; i < n; i++)
        for (j = i; j > 0 && s[j - 1u] > s[j]; j--) {
            uint8_t t = s[j]; s[j] = s[j - 1u]; s[j - 1u] = t;
            t = v[j]; v[j] = v[j - 1u]; v[j - 1u] = t;
        }
    return chord_voice(s, v, n);
}

static void arp_sound(uint32_t note, uint32_t vel)
{
    if (note > 127u || arp.non >= ARP_MAXN)
        return;
    if (arp.vmul != 100) {                       /* (GROOVE's VELOCITY) */
        int32_t v = (int32_t)vel * arp.vmul / 100;
        vel = (uint32_t)(v < 1 ? 1 : v > 127 ? 127 : v);
    }
    gen_on(note, vel);
    arp.on[arp.non++] = (uint8_t)note;
}

static uint8_t arp_last;                          /* the last note played (ARP_PREV: the echo) */
static uint8_t arp_wk;                            /* ARP_NEXT's place in its order (from the pattern's start) */

/* GROOVE (the ARP's second page): the ARP VELOCITY SEQ, a short pattern over the steps: each step's level, 1 .. 9
 * (x 0.55 .. 1.75 with DEPTH 127), 0 no note on that step (a rest; the step pattern goes on). Shown as eight steps
 * (the pattern repeated); SEQ LENGTH (KNOB 1, 1 .. 8) how many of them loop, so it turns against the step pattern;
 * choosing a pattern sets it to the pattern's own length (0, older settings: that too) */
typedef struct { const char *name, *s; } arp_groove_t;
static const arp_groove_t ARP_VPAT[] = {
    {"OFF", ""}, {"ACCENT 4", "9555"}, {"ACCENT 3", "955"}, {"OFFBEAT", "59"}, {"RAMP UP", "3579"},
    {"RAMP DOWN", "9753"}, {"TRESILLO", "95595595"}, {"WALTZ", "966"}, {"GHOSTS", "9393"}, {"PUMP", "39"},
    {"SWELL", "234567"}, {"FIVE", "95757"}, {"SEVEN", "9473582"}, {"BACKBEAT", "5595"},
    {"SKIP", "90"}, {"OFF SKIP", "09"}, {"3 OF 4", "9770"}, {"CLAVE", "90090090"}, {"GALLOP", "9077"},
    {"BREATH", "77770"}, {"FIVE RESTS", "90970"}, {"STUTTER", "999009"}, {"SPARSE", "9000"}, {"HOLES", "907050"},
};
#define ARP_NVP (sizeof ARP_VPAT / sizeof ARP_VPAT[0])
static char arp_gchar(const char *s, uint32_t pos) { uint32_t n = (uint32_t)str_len(s); return n ? s[pos % n] : 0; }
/* this step's level (before its notes): 0 a rest (no notes), else 1; arp.vmul set */
static uint32_t arp_vlen(void)
{
    uint32_t n = (uint32_t)str_len(ARP_VPAT[sys.arp_vp % ARP_NVP].s);
    return sys.arp_slen >= 1u && sys.arp_slen <= 8u ? sys.arp_slen : n > 8u ? 8u : n ? n : 1u;
}
/* the ARP GATE SEQ (the GROOVE page's lower row, KNOB 4; KNOB 3 its length as SEQ LENGTH's): each step's gate from
 * GATE (the ARP page's KNOB 3) as its base: 1 .. 9 x 0.2 .. 1.8 (5: GATE itself; 100 % at most) */
static const arp_groove_t ARP_GPAT[] = {
    {"OFF", ""}, {"LONG SHORT", "82"}, {"SHORT LONG", "28"}, {"SHORT x3", "3338"}, {"GALLOP", "833"},
    {"DOTTED", "853"}, {"TRESILLO", "83383383"}, {"RAMP UP", "2468"}, {"RAMP DOWN", "8642"}, {"BOUNCE", "8565"},
    {"STAB", "1919"}, {"LEGATO 1/4", "9444"}, {"SWELL", "1357"}, {"STUTTER", "225"}, {"WALTZ", "844"},
    {"BREATH", "66662"},
};
#define ARP_NGP (sizeof ARP_GPAT / sizeof ARP_GPAT[0])
static uint32_t arp_glen(void)
{
    uint32_t n = (uint32_t)str_len(ARP_GPAT[sys.arp_gp % ARP_NGP].s);
    return sys.arp_glen >= 1u && sys.arp_glen <= 8u ? sys.arp_glen : n > 8u ? 8u : n ? n : 1u;
}
/* the gate of the step about to play, % (GATE, through the GATE SEQ) */
static uint32_t arp_gstep(uint32_t gate)
{
    char c = arp_gchar(ARP_GPAT[sys.arp_gp % ARP_NGP].s, arp.ggpos % arp_glen());
    uint32_t g = c >= '1' && c <= '9' ? gate * (uint32_t)(c - '0') / 5u : gate;
    return g < 3u ? 3u : g > 100u ? 100u : g;
}
static int arp_groove(void)
{
    arp.ggpos++;
    char vc = arp_gchar(ARP_VPAT[sys.arp_vp % ARP_NVP].s, arp.gpos % arp_vlen());
    arp.gpos++;
    arp.vmul = 100;
    if (vc == '0')
        return 0;
    if (vc >= '1' && vc <= '9')
        arp.vmul = 100 + ((40 + (vc - '0') * 15) - 100) * (int32_t)(sys.arp_vd & 127u) / 127;
    return 1;
}
/* the step patterns stay in the chord's octave: a note above or below (the pattern's octave steps, its places past
 * the highest held) is folded back by octaves into the lowest note held .. an octave above it (or the highest held, if
 * the chord is wider), so changing the pattern keeps the register */
static int32_t arp_fold(int32_t x, const uint8_t *s, uint32_t n)
{
    int32_t lo = s[0], hi = s[n - 1u] > lo + 11 ? s[n - 1u] : lo + 11;
    while (x > hi)
        x -= 12;
    while (x < lo)
        x += 12;
    return x;
}
static uint32_t arp_vel(uint32_t v, uint32_t acc)
{
    return acc == AA ? v + (127u - v) / 2u : acc == AS ? v * 2u / 3u : acc == AG ? v / 3u + 1u :
           acc == AM ? v * 3u / 4u + 1u : v;
}

/* one step: the notes of the last off (unless tied), the pattern's next on */
static void arp_do_step_(void)
{
    uint8_t s[ARP_MAXN], v[ARP_MAXN];
    uint32_t n = arp_sorted(s, v), type = sys.arp_type % ARP_NTYPE, i, nt, shown = 0;
    if (!n)
        return;
    if (!arp_groove()) {                         /* (GROOVE's NOTE OFF: a rest; the pattern goes on) */
        arp_off_all();
        arp.npend = 0;
        arp.pos++;
        arp_view.note[arp_view.w++ & 31u] = 0;
        return;
    }
    if (type < AT_BASIC) {
        static const uint8_t OCT[3] = {1, 2, 4};
        uint32_t total = n * OCT[type % 3u], p = arp.pos, idx, fam = type / 3u;
        arp_off_all();
        if (fam == 0u)
            idx = p % total;
        else if (fam == 1u)
            idx = total - 1u - p % total;
        else if (fam == 2u) {                    /* A: the ends once (0 1 2 3 2 1 ...) */
            uint32_t c = total > 1u ? 2u * total - 2u : 1u, q = p % c;
            idx = q < total ? q : c - q;
        } else if (fam == 3u) {                  /* B: the ends twice (0 1 2 3 3 2 1 0 ...) */
            uint32_t q = p % (2u * total);
            idx = q < total ? q : 2u * total - 1u - q;
        } else {
            arp.rng = arp.rng * 1664525u + 1013904223u;
            idx = (arp.rng >> 16) % total;
        }
        nt = s[idx % n] + 12u * (idx / n);
        arp_sound(nt, v[idx % n]);
        arp_last = (uint8_t)nt;
        arp_view.note[arp_view.w++ & 31u] = (uint8_t)nt;
        arp.pos++;
        return;
    }
    {   /* a step pattern */
        const arp_pat_t *P = &ARP_STEPS[type - AT_BASIC];
        const arp_step_t *st = &P->s[arp.pos % P->n];
        arp.pos++;
        if (st->sel == ARP_TIE) {                /* (the notes go on) */
            arp_vtie = 1;
            arp_view.note[arp_view.w++ & 31u] = arp.non ? arp.on[0] : 0u;
            return;
        }
        arp_off_all();
        if (st->sel == ARP_REST) {
            arp_view.note[arp_view.w++ & 31u] = 0;
            return;
        }
        if (st->acc == AM && arp.gate > arp.len / 4u)   /* (muted: a quarter of the step at most) */
            arp.gate = arp.len / 4u;
        if (st->sel == ARP_PREV) {               /* an echo: the last note again, softer */
            if (arp_last)
                arp_sound(arp_last, arp_vel(v[0], st->acc));
            arp_view.note[arp_view.w++ & 31u] = arp_last;
            return;
        }
        if (arp.pos == 1u)                       /* (the pattern from its start: NORMAL's order too) */
            arp_wk = 0;
        if (st->sel >= ARP_NEXT) {               /* Waldorf's: NORMAL (up, down), FIRST, LAST, FIRST + LAST, RANDOM */
            uint32_t k, nn = 1u, w[2];
            int32_t x;
            if (st->sel == ARP_NEXT || st->sel == ARP_NEXTD) {
                uint32_t q = arp_wk++ % n;
                w[0] = s[st->sel == ARP_NEXTD ? n - 1u - q : q];
            } else if (st->sel == ARP_RND) {
                arp.rng = arp.rng * 1664525u + 1013904223u;
                w[0] = s[(arp.rng >> 16) % n];
            } else {
                w[0] = arp.note[st->sel == ARP_LAST ? arp.n - 1u : 0u];
                if (st->sel == ARP_FL && arp.n > 1u)
                    w[nn++] = arp.note[arp.n - 1u];
            }
            for (k = 0; k < nn; k++) {
                x = arp_fold((int32_t)w[k] + 12 * st->oct, s, n);
                arp_sound((uint32_t)x, arp_vel(v[0], st->acc));
                if (!k) {
                    arp_last = (uint8_t)x;
                    arp_view.note[arp_view.w++ & 31u] = (uint8_t)x;
                }
            }
            return;
        }
        if (st->sel == ARP_GLS) {                /* semitone by semitone, lowest to highest and back */
            uint32_t lo = s[0], r = s[n - 1u] > lo ? s[n - 1u] - lo : 12u, c = arp.gls++ % (2u * r);
            nt = lo + (c <= r ? c : 2u * r - c);
            arp_sound(nt, arp_vel(v[0], st->acc));
            arp_last = (uint8_t)nt;
            arp_view.note[arp_view.w++ & 31u] = (uint8_t)nt;
            return;
        }
        if (st->sel == ARP_STRUP || st->sel == ARP_STRDN) {   /* strummed: the first string now, the others after */
            for (i = 0; i < n; i++) {
                uint32_t k = st->sel == ARP_STRUP ? i : n - 1u - i;
                int32_t x = arp_fold((int32_t)s[k] + 12 * st->oct, s, n);
                if (!i)
                    arp_sound((uint32_t)x, arp_vel(v[k], st->acc));
                else if (arp.npend < ARP_MAXN) {
                    arp.pend[arp.npend] = (uint8_t)x;
                    arp.pvel[arp.npend++] = (uint8_t)arp_vel(v[k], st->acc) * 7u / 8u + 1u;
                }
            }
            arp.pt = ARP_STRUM;
            arp_last = s[st->sel == ARP_STRUP ? 0u : n - 1u];
            arp_view.note[arp_view.w++ & 31u] = arp_last;
            return;
        }
        for (i = st->sel == ARP_UPPER && n > 1u ? 1u : 0u; i < n; i++) {
            uint32_t k = st->sel == ARP_ALL || st->sel == ARP_UPPER ? i : st->sel == ARP_TOP ? n - 1u : st->sel;
            int32_t o = (int32_t)(k / n) + st->oct, x = arp_fold((int32_t)s[k % n] + 12 * o, s, n);
            arp_sound((uint32_t)x, arp_vel(v[k % n], st->acc));
            if (!shown++) {
                arp_last = (uint8_t)x;
                arp_view.note[arp_view.w++ & 31u] = (uint8_t)x;
            }
            if (st->sel != ARP_ALL && st->sel != ARP_UPPER)
                break;
        }
    }
}

/* (the screen: the step's gate, % of the step) */
static uint32_t arp_gpct(void)
{
    uint32_t g = arp.len ? arp.gate * 100u / arp.len : 100u;
    return g > 100u ? 100u : g < 1u ? 1u : g;
}
static void arp_do_step(void)
{
    uint32_t w0 = arp_view.w;
    arp_vtie = 0;
    arp_do_step_();
    if (arp_view.w != w0)
        arp_view.gate[(arp_view.w - 1u) & 31u] = (uint8_t)(arp_vtie ? 128u + 100u : arp_gpct());
}

static void arp_midi_rt(uint32_t status)
{
    if (sys.clk_int)                             /* (CLOCK INTERNAL: the incoming clock, START ignored) */
        return;
    if (status == 0xF8u) {
        if (arp.ext_age != 0xFFFFFFFFu && arp.ext_age < ARP_EXT_TIMEOUT)
            arp.tick_len = arp.tick_len ? (arp.tick_len * 3u + arp.tick_t) / 4u : arp.tick_t;   /* (smoothed) */
        if (arp.ext_age != 0xFFFFFFFFu && arp.ext_age < ARP_EXT_TIMEOUT) {
            arp.qt += arp.tick_t;
            if (++arp.qn >= 24u) {               /* (a quarter's worth: the tempo, halfway to the new) */
                arp.qlen = arp.qlen ? (arp.qlen + arp.qt) / 2u : arp.qt;
                arp.qt = arp.qn = 0;
            }
        } else
            arp.qt = arp.qn = arp.qlen = 0;
        arp.ext_age = 0;
        arp.tick_t = 0;
        arp.ticks++;
        arp.clk++;
    } else if (status == 0xFAu) {                /* START: the pattern from its first step, at the next clock */
        arp.clk = 0;
        arp.starts++;
        arp.pos = 0;
        arp.ticks = 24u;
        arp.running = 0;
    }
}

static int arp_ext(void) { return !sys.clk_int; }   /* CLOCK EXTERNAL (GLO's SELECT): MIDI clock only, nothing
                                                  * without it (no falling back on the BPM); INTERNAL: the BPM */
static int arp_ext_alive(void) { return arp.ext_age < ARP_EXT_TIMEOUT; }   /* (a clock coming in now) */

/* LOGIC (the ARP and KARMA on at once, the LOGIC page): both play the notes held, on one clock (KARMA's: its phrase
 * started, its clocks counted), and at each clock their hits meet: OR both sound, AND each only where the other hits
 * too, XOR each only where the other does not. The meeting is on the straight grid (the clock both count), SWING
 * after it, each its own; a step let through plays as it would, one held back is a rest (the pattern goes on) */
static int logic_on(void) { return sys.k_logic && sys.arp_on && sys.k_on; }
/* LOGIC's NOTE QUANT: what the two make (KARMA's echoes transposed, the ARP's glissando, its octaves folded) put
 * in a key: CHORD the notes held only; AUTO the scale the chord implies from ROOT (major, or minor with a minor third
 * and no major one; the chord's own notes always in); or a scale of its own from ROOT. ROOT (KNOB 3): AUTO the lowest
 * note held, or C .. B. A note outside to the nearest inside (the lower of two as near) */
enum { LQ_OFF, LQ_CHORD, LQ_AUTO, LQ_SCALES };
static const struct { const char *name; uint16_t mask; } LQ_SCALE[] = {   /* (bit n: n semitones over the root) */
    {"MAJOR", 0xAB5}, {"MINOR", 0x5AD}, {"DORIAN", 0x6AD}, {"PHRYGIAN", 0x5AB}, {"LYDIAN", 0xAD5},
    {"MIXOLYDIAN", 0x6B5}, {"LOCRIAN", 0x56B}, {"HARM MINOR", 0x9AD}, {"MEL MINOR", 0xAAD}, {"PENTA MAJOR", 0x295},
    {"PENTA MINOR", 0x4A9}, {"BLUES", 0x4E9}, {"WHOLE TONE", 0x555}, {"HIRAJOSHI", 0x18D}, {"DOUBLE HARM", 0x9B3},
};
#define LQ_N (LQ_SCALES + sizeof LQ_SCALE / sizeof LQ_SCALE[0])
static const char *logic_q_name(uint32_t q)
{
    return q == LQ_OFF ? "OFF" : q == LQ_CHORD ? "CHORD" : q == LQ_AUTO ? "AUTO" : LQ_SCALE[(q - LQ_SCALES) % (LQ_N - LQ_SCALES)].name;
}
static uint32_t logic_q(uint32_t note)
{
    uint32_t i, lo = 127u, root, held = 0, mask, pc, d, q = sys.k_lq % LQ_N;
    if (q == LQ_OFF || note > 127u)              /* (the ARP's or KARMA's notes: QUANT always, LOGIC or not) */
        return note;
    for (i = 0; i < arp.n; i++) {
        lo = arp.note[i] < lo ? arp.note[i] : lo;
        held |= 1u << (arp.note[i] % 12u);       /* (the chord's pitch classes, from C) */
    }
    if (!arp.n)
        held = karma_pcs(&lo);
    if (!held)
        return note;
    root = sys.k_root ? (sys.k_root - 1u) % 12u : lo % 12u;
    held = ((held >> root) | (held << (12u - root))) & 0xFFFu;   /* (from the root) */
    if (q == LQ_CHORD)
        mask = held;
    else if (q == LQ_AUTO)
        mask = held | ((held >> 3 & 1u) && !(held >> 4 & 1u) ? 0x5ADu : 0xAB5u);
    else
        mask = LQ_SCALE[q - LQ_SCALES].mask;
    if (!mask)
        return note;
    pc = (note + 120u - root) % 12u;
    for (d = 0; d < 7u; d++) {
        if (mask >> ((pc + 12u - d) % 12u) & 1u)
            return note >= d ? note - d : note + 12u - d;
        if (mask >> ((pc + d) % 12u) & 1u)
            return note + d <= 127u ? note + d : note + d - 12u;
    }
    return note;
}
static void arp_lsync(void)                      /* (KARMA's phrase from its start: the pattern too) */
{
    arp.lslave = 1;
    arp.lt = 0;
    arp.pos = 0;
    arp.gls = 0;
    arp.gpos = 0;
    arp.ggpos = 0;
}
static int arp_ltick(void)                       /* (a clock: a step due?) */
{
    return ++arp.lt % ARP_TPS[sys.arp_div % ARP_NDIV] == 0u;
}
static int arp_would_hit(void)                   /* (the next step plays notes: not a rest, not a tie) */
{
    const arp_step_t *st;
    if (!arp.n)
        return 0;
    if (sys.arp_type % ARP_NTYPE < AT_BASIC)
        return 1;
    st = &ARP_STEPS[sys.arp_type % ARP_NTYPE - AT_BASIC].s[arp.pos % ARP_STEPS[sys.arp_type % ARP_NTYPE - AT_BASIC].n];
    return st->sel != ARP_REST && st->sel != ARP_TIE && (st->sel != ARP_PREV || arp_last);
}
static void arp_skip(void)                       /* (a step held back: a rest, the pattern on) */
{
    arp.pos++;
    arp_off_all();
    arp.npend = 0;
    arp_view.note[arp_view.w++ & 31u] = 0;
}
static void arp_lforce(void)                     /* (NOR: neither hit here: the ARP plays its last note, or the lowest
                                                  * held, in the gap) */
{
    uint32_t i, lo = 127u;
    for (i = 0; i < arp.n; i++)
        lo = arp.note[i] < lo ? arp.note[i] : lo;
    arp.t = 0;
    arp.swing_wait = 0;
    arp.gate = arp.len * (8u + (sys.arp_gate & 127u) * 92u / 127u) / 100u;
    arp_skip();
    if (arp.n) {
        uint32_t nt = arp_last ? arp_last : lo;
        arp.vmul = 100;
        arp_sound(nt, arp.vel[0]);
        arp_view.note[(arp_view.w - 1u) & 31u] = (uint8_t)nt;
        arp_view.gate[(arp_view.w - 1u) & 31u] = (uint8_t)arp_gpct();
    }
    arp.step++;
}
static void arp_lstep(int pass)                  /* (a step due at this clock: through or held back) */
{
    uint32_t gate = 8u + (sys.arp_gate & 127u) * 92u / 127u, sw = 50u + (sys.arp_swing & 127u) * 33u / 127u;
    arp.t = 0;
    arp.lpass = (uint8_t)pass;
    if (arp.pos & 1u && sw > 50u) {
        arp.swing_wait = 1u + arp.len * 2u * (sw - 50u) / 100u;
    } else {
        arp.swing_wait = 0;
        arp.gate = arp.len * arp_gstep(gate) / 100u;
        if (pass)
            arp_do_step();
        else
            arp_skip();
        arp.step++;
    }
}

/* the clock, once a block: steps at the note value (swung: every second step later by SWING, the AN1x's 50 % none
 * .. 83 % most: its pair split 50:50 .. 83:17), the notes off at the gate */
/* CLOCK INTERNAL (GLO's SELECT) with USB OUT: the BPM out as MIDI clock (24 a quarter), START when the ARP or KARMA
 * starts, the clocks while they play, STOP when both stop: an instrument behind the USB host follows the FM-1's tempo */
#ifdef BLE_APP_LINKED                            /* (ble_app.c in the build) */
#define CLK_BLE() (ba_live != 0)                 /* (ble_app.c: a Bluetooth MIDI link ready) */
#define CLK_BLE_OUT(p) ble_app_midi_out((p), fm1_ms)
#if FELUCCA_BLE_RUNTIME
#define CLK_BLE_PING(ch) ble_app_ping(ch)         /* (SYNC's measurement: ble_app.c) */
#else
#define CLK_BLE_PING(ch) ((void)0)
#endif
#else
#define CLK_BLE_PING(ch) ((void)0)
#define CLK_BLE() 0
#define CLK_BLE_OUT(p) ((void)0)
#endif
/* Bluetooth (one FM-1 to another, CLOCK INTERNAL to CLOCK EXTERNAL): the clock even with USB OUT off, and SEQ's NOTE
 * QUANT and ROOT (the LOGIC page) as CC 102 and 103 on the TX channel, when they change, when the link comes up, and
 * every 2 s; the other FM-1 takes them (keys.c), its SEQ quantized to the same scale and root */
static void clk_emit(uint32_t pkt, int usb)
{
    if (usb)
        midi_out_event(pkt);                     /* (USB, and Bluetooth with it: usb.c) */
    else
        CLK_BLE_OUT(pkt);
}
static void clk_share(int ble)
{
    static uint8_t lq_s = 0xFF, root_s = 0xFF, live_s;
    static uint32_t at;
    if (ble && sys.clk_int && (sys.arp_on || sys.k_on) &&   /* (leading: playing, first PLAY) */
        (sys.k_lq != lq_s || sys.k_root != root_s || !live_s || fm1_ms - at >= 2000u)) {
        uint32_t ch = sys.midi_tx & 15u;
        CLK_BLE_OUT(0x0Bu | (0xB0u | ch) << 8 | 102u << 16 | (uint32_t)(sys.k_lq & 127u) << 24);
        CLK_BLE_OUT(0x0Bu | (0xB0u | ch) << 8 | 103u << 16 | (uint32_t)(sys.k_root & 127u) << 24);
        lq_s = sys.k_lq;
        root_s = sys.k_root;
        at = fm1_ms;
    }
    if (ble && sys.clk_int)
        CLK_BLE_PING(sys.midi_tx & 15u);
    live_s = (uint8_t)ble;
}
static void clk_out(uint32_t n)
{
    static uint32_t acc, run;
    uint32_t bpm = sys.arp_bpm < 40u ? 40u : sys.arp_bpm > 250u ? 250u : sys.arp_bpm;
    uint32_t tl = 2646000u * 16u / bpm / 24u * 16u;   /* (samples a clock, Q8) */
    uint32_t on = sys.arp_on || sys.k_on;
    int usb = (sys.midi_usb & 2u) != 0, ble = CLK_BLE();
    clk_share(ble);
    if (!sys.clk_int || (!usb && !ble)) {
        run = 0;
        return;
    }
    if (on != run) {
        clk_emit(0x0Fu | (on ? 0xFAu : 0xFCu) << 8, usb);
        run = on;
        acc = tl;                                /* (on START: its first clock now) */
    }
    if (!on)                                     /* (clocks only while they play: START .. STOP) */
        return;
    acc += n * 256u;
    while (acc >= tl) {
        acc -= tl;
        clk_emit(0x0Fu | 0xF8u << 8, usb);
    }
}
static void arp_block(uint32_t n)
{
    gen_due(n);
    clk_out(n);
    uint32_t tps = ARP_TPS[sys.arp_div % ARP_NDIV], gate = 8u + (sys.arp_gate & 127u) * 92u / 127u;   /* 8..100 % */
    uint32_t sw = 50u + (sys.arp_swing & 127u) * 33u / 127u;                                            /* 50..83 % */
    int due = 0;
    arp.bar_now = 0;                             /* (only this block's: karma.c reads it right after) */
    if (arp.ext_age < 0xFFFF0000u)
        arp.ext_age += n;
    arp.tick_t += n;
    if (!sys.arp_on || !arp.n) {
        if (arp.non)
            arp_off_all();
        arp.swing_wait = 0;
        return;
    }
    if (arp_ext()) {                             /* MIDI clock: 24 a quarter, tps a step */
        if (arp.ticks >= tps) {
            arp.ticks = 0;
            due = 1;
        }
        arp.len = arp.tick_len ? arp.tick_len * tps : 5512u;
    } else {                                     /* its own: samples a step, Q8 (FS 60 s / bpm x tps / 24) */
        uint32_t bpm = sys.arp_bpm < 40u ? 40u : sys.arp_bpm > 250u ? 250u : sys.arp_bpm;
        uint32_t len8 = 2646000u * 256u / bpm / 24u * tps;   /* (< 2^32: 2.7e9 at 40 BPM, 3/8) */
        arp.len = len8 >> 8;
        arp.q8 += n * 256u;
        if (arp.q8 >= len8) {
            arp.q8 -= len8;
            due = 1;
        }
    }
    if (logic_on() && (arp.lslave || arp.krun)) {   /* (LOGIC, KARMA playing: the steps on its clock, karma.c;
                                                  * not joined yet: at its next bar) */
        due = 0;
        arp.running = 0;
    } else if (arp.running) {                    /* the first note: at once */
        arp.running = 0;
        due = 1;
        arp.q8 = 0;
        arp.ticks = 0;
        arp.pos = 0;
        arp.gls = 0;
        arp.gpos = 0;
        arp.ggpos = 0;
            arp.bclk = 0;
    }
    if (due) {
        if (arp.bclk % 96u == 0u)                /* (a bar of our own clock: KARMA joining starts here) */
            arp.bar_now = 1;
        arp.bclk += tps;
        arp.t = 0;
        if (arp.pos & 1u && sw > 50u) {          /* the second of a pair: later */
            arp.swing_wait = 1u + arp.len * 2u * (sw - 50u) / 100u;
        } else {
            arp.swing_wait = 0;
            arp.gate = arp.len * arp_gstep(gate) / 100u;
            arp_do_step();
            arp.step++;
        }
        return;
    }
    arp.t += n;
    if (arp.npend) {                             /* a strum: its next strings */
        if (arp.pt > n)
            arp.pt -= n;
        else {
            uint32_t j;
            arp_sound(arp.pend[0], arp.pvel[0]);
            for (j = 1; j < arp.npend; j++) {
                arp.pend[j - 1u] = arp.pend[j];
                arp.pvel[j - 1u] = arp.pvel[j];
            }
            arp.npend--;
            arp.pt = ARP_STRUM;
        }
    }
    if (arp.swing_wait && arp.t >= arp.swing_wait) {   /* the swung step, now (shorter by as much) */
        uint32_t left = arp.len > arp.swing_wait ? arp.len - arp.swing_wait : 1u;
        arp.swing_wait = 0;
        arp.t = 0;
        arp.gate = left * arp_gstep(gate) / 100u;
        if (!logic_on() || arp.lpass)
            arp_do_step();
        else
            arp_skip();
        arp.step++;
        return;
    }
    if (!arp.swing_wait && arp.t >= arp.gate && arp.non && (gate < 100u || arp.gate < arp.len)) {
        const arp_pat_t *P = sys.arp_type % ARP_NTYPE >= AT_BASIC ? &ARP_STEPS[sys.arp_type % ARP_NTYPE - AT_BASIC] : 0;
        if (!P || P->s[arp.pos % P->n].sel != ARP_TIE)   /* (a tie next: they go on) */
            arp_off_all();
    }
}

/* the tempo now, for the screen: BPM, or the MIDI clock's (0: not known yet) */
static uint32_t arp_bpm_now(void);
/* Two FM-1s over Bluetooth, CLOCK INTERNAL on both: the first to PLAY leads. The other, not playing when the leader's
 * clock comes in, follows it (CLOCK EXTERNAL for the while, its PLAY joining on the leader's clock); the leader's
 * STOP, or no clock for 1 s, hands it back: INTERNAL at the tempo it followed, and if it plays on, it leads now.
 * keys.c calls clk_follow_rt for each Bluetooth clock event and clk_follow_tick each block. (CLOCK EXTERNAL set by
 * hand: as before, this does nothing.) */
static uint8_t clk_follow;
static uint32_t clk_follow_seen;
static void clk_follow_end(void)
{
    uint32_t bpm = arp_bpm_now();
    if (bpm >= 40u && bpm <= 250u)
        sys.arp_bpm = (uint8_t)bpm;              /* (the tempo it followed: kept) */
    clk_follow = 0;
    sys.clk_int = 1;
}
static void clk_follow_rt(uint32_t st)
{
    if (clk_follow) {
        clk_follow_seen = fm1_ms;
        if (st == 0xFCu)
            clk_follow_end();
        return;
    }
    if (!CLK_BLE() || !sys.clk_int || st == 0xFCu || sys.arp_on || sys.k_on)
        return;                                  /* (playing: this one leads) */
    clk_follow = 1;
    clk_follow_seen = fm1_ms;
    sys.clk_int = 0;
}
static void clk_follow_tick(void)
{
    if (clk_follow && (!CLK_BLE() || fm1_ms - clk_follow_seen > 1000u))
        clk_follow_end();
}

static uint32_t arp_bpm_now(void)
{
    if (!arp_ext())
        return sys.arp_bpm;
    if (!arp_ext_alive())
        return 0u;
    if (arp.qlen)                                /* (over a quarter: steady to a BPM) */
        return (2646000u + arp.qlen / 2u) / arp.qlen;
    return arp.tick_len ? (2646000u / 24u + arp.tick_len / 2u) / arp.tick_len : 0u;
}
