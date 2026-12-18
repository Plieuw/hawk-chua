/* SPDX-License-Identifier: GPL-3.0-only */
/* ORCH, the instrument (FELUCCA_ORCH=1). Nothing of HAWK CHUA's sound, keyboard logic, sequencers or UI is in this
 * build: felucca.c gives the platform (HAL, LCD, fonts, canvas, USB / TRS MIDI, panel map, flash store, update entry),
 * orch/ is the canonical engine from github.com/Plieuw/orch (vendored unchanged), and this file is the instrument:
 *
 *   audio ISR   oa_block(): keys and MIDI in, the musical clock (SEQ / ARP / percussion), the conductor, dispatch,
 *               render                                                          (every CTL = 32 frames, ~0.7 ms)
 *   main loop   oa_ui_input(), oa_leds(), oa_draw(): buttons, knobs, LEDs, the screen; under irq_save wherever the
 *               orchestra's state changes, so the audio interrupt sees every change whole
 *
 * Playing (docs/ORCH_HANDLEIDING.md):
 *   nothing running   the keys play the selected part
 *   SEQ running       the lower 12 keys (MIDI: below C4) conduct: from the next chord on the orchestra plays the
 *                     chord held, and the Tonnetz path walks on from it when it is let go; the keys above play the
 *                     selected part over the orchestra
 *   ARP alone         the keys held are the chord the ARP figures (on its own part)
 *   LATCH (REC)       what conducts / feeds the ARP stays when the keys are let go */

#define ORCH_FREESTANDING 1
#include "orch/orch_engine.c"
#include "orch/orch_reverb.c"
#include "orch/orch_conductor.c"
#include "orch/orch_instrument_preset.c"
#include "orch/orch_tonnetz.c"
#include "orch/orch_performance.c"
#include "orch/orch_scheduler.c"
#include "orch/orch_arp.c"
#include "orch/orch_arp_pattern.c"
#include "orch/orch_percussion.c"
#include "orch/orch_transport.c"
#include "orch/orch_space_control.c"
#include "orch/orch_ui.c"

static void ui_cat(char *d, uint32_t n, const char *s)   /* (the platform's string helpers: libc.c) */
{
    uint32_t i = (uint32_t)str_len(d);
    while (*s && i + 1u < n)
        d[i++] = *s++;
    d[i] = 0;
}

/* ------------------------------------------------------------------------------------------------ the state --- */
#define OA_KIT_PART 7u
#define OA_SPLIT_KEYS 12u              /* SEQ running: panel keys 0..11 conduct */
#define OA_SPLIT_NOTE 60u              /* .. and MIDI notes below C4 */
#define OA_PAGE_SETUP 8u               /* the ninth page: GLO (tempo, MIDI channel, chord length, ARP part) */

static orch_engine_t o_engine;
static orch_reverb_t o_room __attribute__((section(".pool"), aligned(4)));
static orch_scheduler_t o_sched __attribute__((section(".pool"), aligned(4)));
static orch_performance_t o_perf;
static orch_tonnetz_config_t o_tonnetz;
static orch_tonnetz_state_t o_tonnetz_state;
static orch_arp_pattern_config_t o_arp;
static orch_arp_pattern_state_t o_arp_state;
static orch_arp_config_t o_ornaments;
static orch_space_control_t o_space;
static orch_percussion_config_t o_perc;
static orch_percussion_state_t o_perc_state;
static orch_transport_t o_transport;
static orch_ui_t o_ui;
static orch_conductor_cue_t o_cue;

static struct {
    /* main loop writes */
    volatile uint8_t seq_req, arp_req, latch, page, midi_ch;    /* midi_ch 0: omni, 1..16 */
    volatile int8_t octave;
    volatile uint16_t bpm;                                      /* the internal tempo (no MIDI clock) */
    volatile uint16_t volume;                                   /* Q15, the MASTER pot x CC 7 */
    /* audio ISR writes */
    uint32_t frame;                                             /* frames rendered */
    uint32_t tick_q8, tick_rem;                                 /* the conductor's tick when nothing runs */
    uint8_t seq_on, arp_on;                                     /* as the clock runs them */
    uint8_t ext;                                                /* MIDI clock seen in the last 500 ms */
    uint32_t ext_last, ext_period_q8, ext_count;                /* frames between clocks, smoothed (Q8) */
    uint16_t ext_bpm;
    uint8_t cc7;
    uint8_t pedal;
    uint32_t live_id;
    uint32_t note_id[128];                                      /* the live note of each note number */
    uint8_t note_part[128];
    uint8_t note_sus[128];                                      /* let go under the pedal */
    uint8_t conduct[128];                                       /* the chord conducting / feeding the ARP */
    uint8_t conduct_down;                                       /* keys / notes holding it now */
    uint8_t cue_valid, cue_root, cue_minor;                     /* its harmony: the SEQ stays on it while held */
    uint8_t midi_role[128];                                     /* a MIDI note: 1 conducts, 2 plays */
    uint32_t kb_prev;
    uint8_t kb_note[NKEYS];
    uint8_t kb_mode[NKEYS];                                     /* 1: it conducts, 0: it plays */
    volatile uint8_t panic;
    uint32_t overflows;
    uint32_t say_ms;
    char say[40];
} oa;

/* the default scene: a chamber orchestra that sounds at once */
static const uint8_t OA_SCENE[ORCH_MAX_PARTS] = {
    ORCH_PRESET_VIOLIN, ORCH_PRESET_CELLO, ORCH_PRESET_FLUTE, ORCH_PRESET_CLARINET,
    ORCH_PRESET_FRENCH_HORN, ORCH_PRESET_TROMBONE, ORCH_PRESET_HARP, ORCH_PRESET_ORCHESTRAL_KIT
};
static const uint8_t OA_LANE_PART[ORCH_TONNETZ_LANES] = {1u, 4u, 3u, 0u};   /* bass: cello, tenor: horn, alto:
                                                                               * clarinet, soprano: violin */
static const uint8_t OA_PATH[8] = {ORCH_TONNETZ_HOLD, ORCH_TONNETZ_L, ORCH_TONNETZ_R, ORCH_TONNETZ_L,
                                   ORCH_TONNETZ_P, ORCH_TONNETZ_R, ORCH_TONNETZ_L, ORCH_TONNETZ_P};

static void oa_say(const char *s)                    /* the status line, 1.5 s (main loop) */
{
    str_cpy(oa.say, s, sizeof oa.say);
    oa.say_ms = fm1_ms;
}

/* an instrument on a part: engine, players, the lanes it plays, phrasing (when the part is silent; else 0) */
static int oa_set_preset(uint8_t part, uint8_t id)
{
    uint8_t lane;
    if (!orch_preset_apply(&o_engine, part, (orch_preset_id_t)id) ||
        !orch_performance_apply_preset(&o_perf, part, (orch_preset_id_t)id))
        return 0;
    for (lane = 0u; lane < ORCH_TONNETZ_LANES; lane++)
        if (o_tonnetz.lane_part[lane] == part) {
            (void)orch_preset_apply_tonnetz_range(&o_tonnetz, lane, (orch_preset_id_t)id);
            (void)orch_tonnetz_reset_lane_history(&o_tonnetz_state, lane);
        }
    (void)orch_transport_set_part_preset(&o_transport, part, id);
    {   /* its section follows its family: strings, winds, brass, percussion (the conductor's levels, the hall's sends) */
        uint8_t sec = (uint8_t)orch_preset_get((orch_preset_id_t)id)->family;
        if (sec < ORCH_CONDUCTOR_SECTIONS) {
            (void)orch_performance_set_part_section(&o_perf, part, sec);
            (void)orch_engine_set_part_section(&o_engine, part, sec);
        }
    }
    o_ui.preset[part] = id;
    return 1;
}

static void oa_scene_default(void)
{
    uint8_t i;
    orch_reverb_config_t rc;
    orch_engine_init(&o_engine);
    orch_reverb_config_init(&rc);
    orch_reverb_init(&o_room, &rc);
    orch_scheduler_init(&o_sched);
    orch_performance_init(&o_perf);
    orch_tonnetz_config_init(&o_tonnetz);
    o_tonnetz.step_count = 8u;
    for (i = 0u; i < 8u; i++) {
        o_tonnetz.steps[i].transform = OA_PATH[i];
        o_tonnetz.steps[i].velocity = (uint8_t)(i % 4u == 0u ? 104u : 92u);
        o_tonnetz.steps[i].gate = 96u;
    }
    for (i = 0u; i < ORCH_TONNETZ_LANES; i++)
        (void)orch_tonnetz_set_lane_part(&o_tonnetz, i, OA_LANE_PART[i]);
    orch_tonnetz_init(&o_tonnetz_state, &o_tonnetz);
    orch_arp_pattern_config_init(&o_arp);
    o_arp.step_ticks = 24u;                         /* sixteenths */
    o_arp.octave_span = 1u;
    o_arp.gate = 80u;
    orch_arp_pattern_init(&o_arp_state);
    orch_arp_config_init(&o_ornaments);
    orch_space_control_init(&o_space, &o_room);
    orch_percussion_config_init(&o_perc, ORCH_PERCUSSION_ORCHESTRAL, OA_KIT_PART);
    orch_percussion_state_init(&o_perc_state);
    orch_transport_init(&o_transport, &o_tonnetz, &o_tonnetz_state, &o_arp, &o_arp_state, &o_sched);
    orch_transport_bind_percussion(&o_transport, &o_perc, &o_perc_state);
    orch_transport_set_chord_ticks(&o_transport, 192u);   /* a chord every half note */
    (void)orch_transport_set_arp_part(&o_transport, 6u);  /* the harp figures it */
    orch_ui_init(&o_ui, &o_engine, &o_perf, &o_tonnetz, &o_tonnetz_state, &o_arp, &o_ornaments, &o_space, 0, 0);
    orch_ui_bind_transport(&o_ui, &o_transport);
    orch_ui_bind_percussion(&o_ui, &o_perc, &o_perc_state);
    for (i = 0u; i < ORCH_MAX_PARTS; i++)
        (void)oa_set_preset(i, OA_SCENE[i]);
    o_ui.selected_part = 0u;
    o_ui.page = ORCH_UI_HOME;
}

/* ------------------------------------------------------------------------------------------- the scene store --- */
/* SAVE: the whole scene in its own flash object (the store's A/B pair: a torn write keeps the last one) */
#define OA_MAGIC 0x4843524Fu                        /* "ORCH" */
#define OA_VERSION 1u
#define OA_OBJ (OBJ_USER0 + 7u)
typedef struct {
    uint32_t magic, version, size;
    uint8_t preset[ORCH_MAX_PARTS], pan[ORCH_MAX_PARTS], section[ORCH_MAX_PARTS], breath[ORCH_MAX_PARTS];
    orch_adsr_t adsr[ORCH_MAX_PARTS];
    orch_tonnetz_config_t tonnetz;
    orch_arp_pattern_config_t arp;
    orch_percussion_config_t perc;
    orch_reverb_config_t room;
    orch_conductor_config_t conductor;
    uint16_t bpm, chord_ticks;
    uint8_t arp_part, midi_ch, latch, part;
    int8_t octave;
} oa_scene_t;
_Static_assert(sizeof(oa_scene_t) <= 3840u, "the scene fits one store object");

static int oa_scene_save(void)
{
    static oa_scene_t s;
    uint8_t i;
    uint32_t f;
    memset(&s, 0, sizeof s);
    f = irq_save();
    s.magic = OA_MAGIC; s.version = OA_VERSION; s.size = sizeof s;
    for (i = 0u; i < ORCH_MAX_PARTS; i++) {
        s.preset[i] = o_ui.preset[i];
        s.pan[i] = o_engine.part_pan[i];
        s.section[i] = o_perf.part_section[i];
        s.breath[i] = o_engine.part_breath[i];
        s.adsr[i] = o_engine.part_adsr[i];
    }
    s.tonnetz = o_tonnetz; s.arp = o_arp; s.perc = o_perc;
    orch_reverb_get_config(&o_room, &s.room);
    s.conductor = o_perf.conductor;
    s.bpm = oa.bpm; s.chord_ticks = o_transport.chord_ticks; s.arp_part = o_transport.arp_part;
    s.midi_ch = oa.midi_ch; s.latch = oa.latch; s.part = o_ui.selected_part; s.octave = oa.octave;
    irq_restore(f);
    return st_save(OA_OBJ, &s, sizeof s);
}

static int oa_scene_load(void)                       /* boot, before the audio */
{
    static oa_scene_t s;
    uint8_t i;
    if (st_load(OA_OBJ, &s, sizeof s) != (int)sizeof s || s.magic != OA_MAGIC || s.version != OA_VERSION ||
        s.size != sizeof s)
        return 0;
    o_tonnetz = s.tonnetz;
    if (!o_tonnetz.step_count || o_tonnetz.step_count > ORCH_TONNETZ_MAX_STEPS)
        o_tonnetz.step_count = 8u;
    for (i = 0u; i < ORCH_TONNETZ_LANES; i++)
        if (o_tonnetz.lane_part[i] >= ORCH_MAX_PARTS)
            o_tonnetz.lane_part[i] = OA_LANE_PART[i];
    orch_tonnetz_init(&o_tonnetz_state, &o_tonnetz);
    o_arp = s.arp;
    if (o_arp.step_ticks != 6u && o_arp.step_ticks != 12u && o_arp.step_ticks != 24u && o_arp.step_ticks != 48u &&
        o_arp.step_ticks != 96u)
        o_arp.step_ticks = 24u;
    o_perc = s.perc;
    o_perc.part = OA_KIT_PART;
    orch_reverb_set_config(&o_room, &s.room);
    o_perf.conductor = s.conductor;
    o_perf.expression_initialized = 0u;
    for (i = 0u; i < ORCH_MAX_PARTS; i++) {
        if (s.preset[i] < ORCH_PRESET_COUNT)
            (void)oa_set_preset(i, s.preset[i]);
        orch_engine_set_part_pan(&o_engine, i, (uint8_t)(s.pan[i] & 127u));
        if (s.section[i] < ORCH_CONDUCTOR_SECTIONS) {
            (void)orch_performance_set_part_section(&o_perf, i, s.section[i]);
            (void)orch_engine_set_part_section(&o_engine, i, s.section[i]);
        }
        o_engine.part_breath[i] = (uint8_t)(s.breath[i] & 127u);
        (void)orch_engine_set_part_adsr(&o_engine, i, &s.adsr[i]);
    }
    oa.bpm = s.bpm >= 40u && s.bpm <= 240u ? s.bpm : 110u;
    orch_transport_set_chord_ticks(&o_transport, s.chord_ticks);
    (void)orch_transport_set_arp_part(&o_transport, s.arp_part);
    oa.midi_ch = s.midi_ch <= 16u ? s.midi_ch : 0u;
    oa.latch = (uint8_t)(s.latch != 0u);
    o_ui.selected_part = (uint8_t)(s.part % ORCH_MAX_PARTS);
    oa.octave = s.octave >= OCT_MIN && s.octave <= OCT_MAX ? s.octave : 0;
    return 1;
}

static void oa_boot(void)                            /* power-on, before the audio starts */
{
    memset(&oa, 0, sizeof oa);
    oa.bpm = 110u;
    oa.volume = 32767u;
    oa.cc7 = 127u;
    oa.live_id = 0x100000u;
    oa_scene_default();
    (void)oa_scene_load();
    o_engine.mix_gain = 10923u;                     /* a third per voice inside the engine, x 3 at the output: the
                                                     * same level for a few notes, 9.5 dB of room for the full
                                                     * orchestra with ARP and kit (measured: ~3.5 dB used) */
    oa.page = (uint8_t)o_ui.page;
}

/* ---------------------------------------------------------------------------------- live notes (audio ISR) --- */
static uint8_t oa_fold(uint8_t part, uint8_t pitch)  /* a live note: into the instrument's register by octaves */
{
    const orch_instrument_preset_t *p = orch_preset_get((orch_preset_id_t)o_ui.preset[part]);
    int32_t n = pitch;
    if (!p || p->range_high - p->range_low < 12u || o_engine.part_kit[part])
        return pitch;
    while (n < p->range_low) n += 12;
    while (n > p->range_high) n -= 12;
    return (uint8_t)n;
}

static int oa_event(uint8_t type, uint8_t pitch, uint8_t vel, uint8_t part, uint32_t id)
{
    orch_event_t e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.source = ORCH_EVENT_SOURCE_MIDI;
    e.pitch = pitch;
    e.velocity = vel;
    e.part = part;
    e.player = 0xFFu;
    e.target_frame = oa.frame;
    e.note_id = e.source_event_id = id;
    if (type == ORCH_EVENT_NOTE_ON) {
        if (!o_engine.part_kit[part] && !orch_preset_prepare_event(&e, (orch_preset_id_t)o_ui.preset[part]))
            return 0;
        e.duration_frames = e.duration_ticks = 0u;  /* (held: its own note off ends it) */
        (void)orch_performance_prepare_event(&o_perf, &o_cue, &e);
    } else {
        e.section = o_perf.part_section[part];
        e.target_frame = oa.frame + 1u;             /* (after an on at the same frame: the scheduler puts offs first) */
    }
    if (!orch_scheduler_enqueue(&o_sched, &e, 1u)) {
        oa.overflows++;
        if (type == ORCH_EVENT_NOTE_OFF)
            orch_engine_note_off(&o_engine, id);    /* (full: let it go now rather than leave it hanging) */
        return 0;
    }
    return 1;
}

static void oa_play_on(uint8_t note, uint8_t vel, uint8_t part)
{
    if (note > 127u || !vel)
        return;
    if (oa.note_id[note]) {                         /* (the same note again: the old one goes first) */
        (void)oa_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, oa.note_part[note], oa.note_id[note]);
        oa.note_id[note] = 0u;
    }
    oa.note_sus[note] = 0u;
    if (++oa.live_id > 0xFFFFFFu)
        oa.live_id = 0x100000u;
    if (oa_event(ORCH_EVENT_NOTE_ON, oa_fold(part, note), vel, part, oa.live_id)) {
        oa.note_id[note] = oa.live_id;
        oa.note_part[note] = part;
    }
}

static void oa_play_off(uint8_t note)
{
    if (note > 127u || !oa.note_id[note])
        return;
    if (oa.pedal) {                                 /* HOLD: it sounds on till the pedal comes up */
        oa.note_sus[note] = 1u;
        return;
    }
    (void)oa_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, oa.note_part[note], oa.note_id[note]);
    oa.note_id[note] = 0u;
}

static void oa_pedal(uint8_t down)
{
    uint32_t k;
    oa.pedal = down;
    if (down)
        return;
    for (k = 0; k < 128u; k++)
        if (oa.note_sus[k]) {
            oa.note_sus[k] = 0u;
            oa_play_off((uint8_t)k);
        }
}

/* the chord conducting: its harmony (root, major / minor) for the SEQ, its notes for the ARP */
static void oa_conduct_changed(int added)
{
    uint8_t notes[ORCH_TONNETZ_LANES], n = 0u, pcs[12], i, r, best = 0xFFu, minor = o_tonnetz_state.minor;
    uint32_t k;
    memset(pcs, 0, sizeof pcs);
    for (k = 0; k < 128u; k++)
        if (oa.conduct[k]) {
            pcs[k % 12u] = 1u;
            if (n < ORCH_TONNETZ_LANES)
                notes[n++] = (uint8_t)k;            /* (the lowest four) */
        }
    orch_transport_set_live_chord(&o_transport, notes, n);
    oa.cue_valid = 0u;
    if (!n)
        return;
    for (r = 0u; r < 12u && best == 0xFFu; r++) {  /* a triad first, then a third, then the lowest note alone */
        uint8_t root = (uint8_t)((notes[0] + r) % 12u);
        if (!pcs[root]) continue;
        if (pcs[(root + 4u) % 12u] && pcs[(root + 7u) % 12u]) { best = root; minor = 0u; }
        else if (pcs[(root + 3u) % 12u] && pcs[(root + 7u) % 12u]) { best = root; minor = 1u; }
    }
    for (r = 0u; r < 12u && best == 0xFFu; r++) {
        uint8_t root = (uint8_t)((notes[0] + r) % 12u);
        if (!pcs[root]) continue;
        if (pcs[(root + 4u) % 12u]) { best = root; minor = 0u; }
        else if (pcs[(root + 3u) % 12u]) { best = root; minor = 1u; }
    }
    if (best == 0xFFu)
        best = (uint8_t)(notes[0] % 12u);
    (void)i;
    (void)added;
    oa.cue_root = best;
    oa.cue_minor = minor;
    oa.cue_valid = 1u;
}

static void oa_conduct_clear(void)
{
    memset(oa.conduct, 0, sizeof oa.conduct);
    oa.conduct_down = 0u;
    oa_conduct_changed(0);
}
static void oa_conduct_on(uint8_t note)
{
    if (oa.latch && !oa.conduct_down)               /* LATCH: a new chord after all keys were let go replaces it */
        memset(oa.conduct, 0, sizeof oa.conduct);
    oa.conduct[note] = 1u;
    if (oa.conduct_down < 255u)
        oa.conduct_down++;
    oa_conduct_changed(1);
}
static void oa_conduct_off(uint8_t note)
{
    if (oa.conduct_down)
        oa.conduct_down--;
    if (oa.latch)
        return;
    oa.conduct[note] = 0u;
    oa_conduct_changed(0);
}

/* a note from the keys or MIDI: does it conduct (1) or play the selected part (2)? */
static uint8_t oa_role(uint8_t low)
{
    if (oa.seq_on)
        return low ? 1u : 2u;
    return oa.arp_on ? 1u : 2u;
}
static void oa_note_on(uint8_t note, uint8_t vel, uint8_t low, uint8_t *role)
{
    *role = oa_role(low);
    if (*role == 1u)
        oa_conduct_on(note);
    else
        oa_play_on(note, vel, o_ui.selected_part);
}
static void oa_note_off(uint8_t note, uint8_t *role)
{
    if (*role == 1u)
        oa_conduct_off(note);
    else if (*role == 2u)
        oa_play_off(note);
    *role = 0u;
}

static void oa_all_off(void)                         /* every note let go (tails ring out), the chord cleared */
{
    uint32_t k;
    orch_scheduler_init(&o_sched);
    orch_engine_all_notes_off(&o_engine, ORCH_MAX_PARTS);
    memset(o_perf.player_active, 0, sizeof o_perf.player_active);
    memset(o_perf.player_note_id, 0, sizeof o_perf.player_note_id);
    for (k = 0; k < 128u; k++) {
        oa.note_id[k] = 0u;
        oa.note_sus[k] = 0u;
        oa.midi_role[k] = 0u;
    }
    for (k = 0; k < NKEYS; k++)
        oa.kb_mode[k] = 0u;
    oa_conduct_clear();
}

/* ------------------------------------------------------------------------------- keys and MIDI (audio ISR) --- */
#define OA_KEY_VEL 100u                              /* the panel keys have no velocity */
static void oa_keys(void)
{
    uint32_t cur = fm1_in.notes, ch = cur ^ oa.kb_prev, k;
    oa.kb_prev = cur;
    for (k = 0; ch && k < NKEYS; k++) {
        if (!((ch >> k) & 1u))
            continue;
        if ((cur >> k) & 1u) {
            int32_t n = KEY_BASE_NOTE + (int32_t)k + 12 * oa.octave;
            if (n < 0 || n > 127) { oa.kb_mode[k] = 0u; continue; }
            oa.kb_note[k] = (uint8_t)n;
            oa_note_on((uint8_t)n, OA_KEY_VEL, (uint8_t)(k < OA_SPLIT_KEYS), &oa.kb_mode[k]);
            midi_out_event(0x09u | 0x90u << 8 | (uint32_t)n << 16 | OA_KEY_VEL << 24);
        } else if (oa.kb_mode[k]) {
            oa_note_off(oa.kb_note[k], &oa.kb_mode[k]);
            midi_out_event(0x08u | 0x80u << 8 | (uint32_t)oa.kb_note[k] << 16);
        }
    }
}

static void oa_transport_start(void)                 /* (audio ISR) */
{
    orch_tonnetz_init(&o_tonnetz_state, &o_tonnetz);
    orch_arp_pattern_init(&o_arp_state);
    orch_percussion_state_init(&o_perc_state);
    orch_transport_clock_reset(&o_transport, oa.frame);
}

static void oa_cc(uint8_t part, uint8_t cc, uint8_t v)
{
    switch (cc) {
    case 1: case 2: case 74:                        /* modulation (vibrato depth), breath, brightness */
        orch_engine_control_change(&o_engine, part, cc, v);
        break;
    case 7: oa.cc7 = v; break;                      /* volume */
    case 10: orch_engine_set_part_pan(&o_engine, part, v); break;
    case 11:                                        /* expression: the conductor's level for the part's section */
        o_perf.conductor.section_expression[o_perf.part_section[part] % ORCH_CONDUCTOR_SECTIONS] = v;
        o_perf.expression_initialized = 0u;
        break;
    case 64: oa_pedal(v >= 64u); break;
    case 91: orch_reverb_set_parameter(&o_room, ORCH_REVERB_PARAM_WET, v); break;
    case 120: case 123: oa_all_off(); break;
    default: break;
    }
}

static void oa_midi_clock(uint32_t st)
{
    if (st == 0xF8u) {                              /* clock: the tempo from the time between clocks */
        uint32_t now = oa.frame, d = now - oa.ext_last;
        oa.ext_last = now;
        if (oa.ext_count++ && d && d < FS) {
            oa.ext_period_q8 = oa.ext_period_q8 ? oa.ext_period_q8 + (int32_t)((d << 8) - oa.ext_period_q8) / 8 :
                               d << 8;
            oa.ext_bpm = (uint16_t)(((uint32_t)FS * 60u * 256u / 24u) / (oa.ext_period_q8 ? oa.ext_period_q8 : 1u));
            oa.ext = 1u;
        }
    } else if (st == 0xFAu || st == 0xFBu) {        /* start, continue: the SEQ runs (start: from bar 1) */
        if (st == 0xFAu || !oa.seq_req)
            oa_transport_start();
        oa.seq_req = 1u;
    } else if (st == 0xFCu)                         /* stop */
        oa.seq_req = 0u;
}

static void oa_midi_in(void)
{
    if (midi_in_overflow) {                         /* a note off may be lost: everything off */
        mi_r = mi_w;
        oa_all_off();
        RING_PUBLISH();
        midi_in_overflow = 0;
        return;
    }
    while (mi_r != mi_w) {
        uint32_t pkt = midi_in_q[mi_r % MQ], st = (pkt >> 8) & 0xF0u, chn = (pkt >> 8) & 0x0Fu;
        uint8_t d1 = (uint8_t)((pkt >> 16) & 0x7Fu), d2 = (uint8_t)((pkt >> 24) & 0x7Fu);
        mi_r++;
        if (((pkt >> 8) & 0xFFu) >= 0xF8u) {
            oa_midi_clock((pkt >> 8) & 0xFFu);
            continue;
        }
        if ((st == 0x90u || st == 0x80u) && chn == 9u) {   /* channel 10: the orchestral kit on part 8 */
            if (st == 0x90u && d2) {                /* (one-shots: the off follows at once, freeing the player;
                                                     * the sound rings out) */
                if (++oa.live_id > 0xFFFFFFu) oa.live_id = 0x100000u;
                if (oa_event(ORCH_EVENT_NOTE_ON, d1, d2, OA_KIT_PART, oa.live_id))
                    (void)oa_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, OA_KIT_PART, oa.live_id);
            }
            continue;
        }
        if (oa.midi_ch && chn != (uint32_t)(oa.midi_ch - 1u))
            continue;
        if (st == 0x90u && d2) {
            if (oa.midi_role[d1])
                oa_note_off(d1, &oa.midi_role[d1]);
            oa_note_on(d1, d2, (uint8_t)(d1 < OA_SPLIT_NOTE), &oa.midi_role[d1]);
        } else if (st == 0x80u || st == 0x90u) {
            if (oa.midi_role[d1])
                oa_note_off(d1, &oa.midi_role[d1]);
        } else if (st == 0xB0u)
            oa_cc(o_ui.selected_part, d1, d2);
        else if (st == 0xC0u && d1 < ORCH_PRESET_COUNT) {   /* program change: the part's instrument (when silent) */
            uint8_t part = o_ui.selected_part;
            o_ui.pending_preset[part] = d1;
            o_ui.pending_preset_mask = (uint8_t)(o_ui.pending_preset_mask | (1u << part));
        }
    }
    RING_PUBLISH();
}

/* ---------------------------------------------------------------------------------- the block (audio ISR) --- */
static uint32_t oa_bpm(void) { return oa.ext ? (oa.ext_bpm < 20u ? 20u : oa.ext_bpm > 300u ? 300u : oa.ext_bpm) : oa.bpm; }

static void oa_block(int32_t *out, uint32_t n)       /* n <= CTL stereo frames, Q15 in int32 */
{
    static int16_t buf[2u * CTL];
    uint32_t i, bpm, fpt;
    if (oa.panic) {
        oa.panic = 0u;
        oa_all_off();
    }
    if (oa.ext && oa.frame - oa.ext_last > FS / 2u) /* (no clock for 0.5 s: the internal tempo again) */
        oa.ext = 0u;
    if (oa.seq_req != oa.seq_on) {                  /* SEQ started / stopped (PLAY, MIDI start / stop) */
        oa.seq_on = oa.seq_req;
        if (oa.seq_on)
            oa_transport_start();
        else if (!oa.latch)
            oa_conduct_clear();
        orch_transport_set_sequence_running(&o_transport, oa.seq_on);
    }
    if (oa.arp_req != oa.arp_on) {
        oa.arp_on = oa.arp_req;
        if (oa.arp_on && !oa.seq_on)
            orch_transport_clock_reset(&o_transport, oa.frame);
        orch_transport_set_arp_running(&o_transport, oa.arp_on);
    }
    if (!oa.latch && !oa.conduct_down) {            /* (LATCH turned off with nothing held) */
        uint32_t k, any = 0;
        for (k = 0; k < 128u && !any; k++) any = oa.conduct[k];
        if (any) oa_conduct_clear();
    }
    oa_keys();                                      /* (after the SEQ / ARP state: a key's role follows it) */
    oa_midi_in();
    if (oa.seq_on && oa.cue_valid)                  /* conducting: every chord is the one held (the path resumes from
                                                     * it when it is let go) */
        orch_transport_cue_harmony(&o_transport, oa.cue_root, oa.cue_minor);
    bpm = oa_bpm();
    fpt = (uint32_t)FS * 60u * 256u / (bpm * 96u);  /* frames per tick, Q8 */
    if (o_transport.sequence_running || o_transport.arp_running)
        oa.tick_q8 = o_transport.clock_tick << 8;  /* (the conductor follows the running clock) */
    else {
        uint32_t num = n * 256u * 256u + oa.tick_rem;
        oa.tick_q8 += num / fpt;
        oa.tick_rem = num % fpt;
    }
    orch_performance_update(&o_perf, &o_engine, oa.tick_q8 >> 8, &o_cue);
    orch_transport_set_conductor_cue(&o_transport, &o_cue);
    (void)orch_transport_advance(&o_transport, oa.frame, n, fpt);
    (void)orch_scheduler_dispatch_performance(&o_sched, &o_engine, &o_perf, oa.frame + n, 32u);
    orch_engine_render_reverb(&o_engine, &o_room, buf, (uint16_t)n);
#ifdef OA_PEAK_PROBE
    for (i = 0; i < 2u * n; i++) OA_PEAK_PROBE(buf[i]);
#endif
    {
        int32_t g = (int32_t)(((uint32_t)oa.volume * oa.cc7) / 127u);
        for (i = 0; i < 2u * n; i++) {            /* (x 3; 2 x Q15 is the DAC's full scale, orch_audio.c OUT_SHIFT:
                                                     * beyond it the 24-bit word would wrap, so it stops there) */
            int32_t v = ((int32_t)buf[i] * g * 3) >> 15;
            out[i] = v > 65534 ? 65534 : v < -65534 ? -65534 : v;
        }
    }
    oa.frame += n;
}

/* ---------------------------------------------------------------------------------------- the UI (main loop) --- */
/* The screen: four fixed regions, each drawn into the canvas and sent band by band, only the bands that changed
 * (as gfx.c's cv_blit does for the one big canvas): a still screen sends nothing, a moving meter only its rows.
 * Nothing ever clears the whole screen after the splash.
 *   0  y   0  240 x  24  the transport: tempo, SEQ / ARP / LATCH, the beat
 *   1  y  24  240 x 124  the page (ORCH's own renderer, orch/orch_ui.c)
 *   2  y 148  240 x  40  the four knobs: name and value
 *   3  y 188  240 x  52  the selected part, the octave, messages, the eight parts' activity */
#define OA_BANDS 16u
static const uint8_t OA_REG_Y[4] = {0u, 24u, 148u, 188u}, OA_REG_H[4] = {24u, 124u, 40u, 52u};
static uint32_t oa_hash[4][OA_BANDS];
static uint8_t oa_fresh = 1u;                        /* send everything (after the splash, an update screen) */

static void oa_blit(uint32_t r)
{
    uint32_t h = OA_REG_H[r], nb = (h + 7u) / 8u, b, run = 0;
    for (b = 0; b <= nb; b++) {
        int changed = 0;
        if (b < nb) {
            const uint32_t *p = (const uint32_t *)(const void *)(cv_px + b * 8u * 240u);
            uint32_t rows = (b + 1u) * 8u > h ? h - b * 8u : 8u, i, x = 2166136261u;
            for (i = 0; i < rows * 120u; i++) {
                x = (x ^ p[i]) * 16777619u;
                x = x << 13 | x >> 19;
            }
            changed = oa_fresh || x != oa_hash[r][b];
            oa_hash[r][b] = x;
        }
        if (changed && !run)
            run = b + 1u;
        else if (!changed && run) {
            uint32_t r0 = (run - 1u) * 8u, r1 = b * 8u > h ? h : b * 8u;
            lcd_blit(0, OA_REG_Y[r] + r0, 240u, r1 - r0, cv_px + r0 * 240u);
            run = 0;
        }
    }
}

/* knobs: detents, faster when turned fast (as the platform's other firmware) */
static uint32_t oa_enc_t[NE];
static int8_t oa_enc_dir[NE];
static uint8_t oa_enc_speed[NE];
static int32_t oa_enc(uint32_t role)
{
    int32_t s = panel_enc(role);
    int8_t d;
    uint32_t dt, n, f = 1u;
    if (!s)
        return 0;
    d = (int8_t)(s > 0 ? 1 : -1);
    dt = fm1_ms - oa_enc_t[role];
    n = (uint32_t)(s > 0 ? s : -s);
    if (d == oa_enc_dir[role] && dt <= 150u) {
        uint32_t rate = n * 1000u / (dt ? dt : 1u);
        f = rate < 12u ? 1u : rate < 24u ? 2u : rate < 40u ? 4u : 8u;
        if (f < oa_enc_speed[role])
            f = oa_enc_speed[role] / 2u > f ? oa_enc_speed[role] / 2u : f;
    }
    oa_enc_speed[role] = (uint8_t)f;
    oa_enc_dir[role] = d;
    oa_enc_t[role] = fm1_ms;
    return s * (int32_t)f;
}

static const char *const OA_PAGE_NAME[9] = {"HOME", "PART", "ENVELOPE", "PERFORMANCE", "TONNETZ SEQ", "ARP",
                                             "SPACE", "PERCUSSION", "SETUP"};
static uint8_t oa_hot = 0xFFu;
static uint32_t oa_hot_ms;

static void oa_page(uint8_t page)
{
    oa.page = page;
    if (page < ORCH_UI_PAGE_COUNT)
        o_ui.page = (orch_ui_page_t)page;
}

static void oa_say_part(void)
{
    char t[40], n[4];
    uint8_t part = o_ui.selected_part, pend = (uint8_t)((o_ui.pending_preset_mask >> part) & 1u);
    fmt_int(n, part + 1);
    str_cpy(t, "PART ", sizeof t);
    ui_cat(t, sizeof t, n);
    ui_cat(t, sizeof t, pend ? "  NEXT: " : "  ");
    ui_cat(t, sizeof t, orch_preset_get((orch_preset_id_t)(pend ? o_ui.pending_preset[part] : o_ui.preset[part]))->name);
    oa_say(t);
}

static void oa_setup_turn(uint32_t k, int32_t d)     /* the SETUP page's knobs */
{
    static const uint16_t CHORD[5] = {96u, 192u, 384u, 768u, 48u};
    uint32_t i;
    switch (k) {
    case 0: oa.bpm = (uint16_t)clamp((int32_t)oa.bpm + d, 40, 240); break;
    case 1: oa.midi_ch = (uint8_t)clamp((int32_t)oa.midi_ch + (d > 0 ? 1 : -1), 0, 16); break;
    case 2:
        for (i = 0; i < 4u && CHORD[i] != o_transport.chord_ticks; i++) ;
        i = (uint32_t)clamp((int32_t)i + (d > 0 ? 1 : -1), 0, 3);
        orch_transport_set_chord_ticks(&o_transport, CHORD[i]);
        break;
    case 3:
        (void)orch_transport_set_arp_part(&o_transport,
                                          (uint8_t)((o_transport.arp_part + ORCH_MAX_PARTS * 4u + (d > 0 ? 1u : 7u)) %
                                                    ORCH_MAX_PARTS));
        break;
    default: break;
    }
}

static void oa_button(uint32_t b)
{
    uint8_t p = oa.page;
    switch (b) {
    case B_HOME: oa_page(ORCH_UI_HOME); break;
    case B_EDIT: oa_page(p == ORCH_UI_PART ? ORCH_UI_HOME : ORCH_UI_PART); break;
    case B_ENV: oa_page(p == ORCH_UI_ENVELOPE ? ORCH_UI_HOME : ORCH_UI_ENVELOPE); break;
    case B_LFO: oa_page(p == ORCH_UI_PERFORMANCE ? ORCH_UI_HOME : ORCH_UI_PERFORMANCE); break;
    case B_FX: oa_page(p == ORCH_UI_SPACE ? ORCH_UI_HOME : ORCH_UI_SPACE); break;
    case B_SCL: oa_page(p == ORCH_UI_PERCUSSION ? ORCH_UI_HOME : ORCH_UI_PERCUSSION); break;
    case B_GLO: oa_page(p == OA_PAGE_SETUP ? ORCH_UI_HOME : OA_PAGE_SETUP); break;
    case B_SEQ:                                     /* its page; on its page: SEQ on / off */
        if (p == ORCH_UI_SEQUENCE) {
            oa.seq_req = (uint8_t)!oa.seq_req;
            oa_say(oa.seq_req ? "SEQ ON: LOWER KEYS CONDUCT" : "SEQ OFF");
        } else
            oa_page(ORCH_UI_SEQUENCE);
        break;
    case B_ARP:                                     /* its page; on its page: ARP on / off */
        if (p == ORCH_UI_ARP) {
            oa.arp_req = (uint8_t)!oa.arp_req;
            oa_say(oa.arp_req ? (oa.seq_req ? "ARP ON: IT FIGURES THE SEQ" : "ARP ON: HOLD A CHORD") : "ARP OFF");
        } else
            oa_page(ORCH_UI_ARP);
        break;
    case B_PLAY:                                    /* start / stop: the SEQ (the ARP with it) */
        oa.seq_req = (uint8_t)!oa.seq_req;
        if (!oa.seq_req)
            oa.arp_req = 0u;
        oa_say(oa.seq_req ? "PLAY" : "STOP");
        break;
    case B_REC:                                     /* LATCH: the chord stays when the keys are let go */
        oa.latch = (uint8_t)!oa.latch;
        oa_say(oa.latch ? "LATCH ON" : "LATCH OFF");
        break;
    case B_SAVE:
        oa_say(oa_scene_save() == 0 ? "SCENE SAVED" : "SAVE FAILED");
        break;
    case B_OCTDN:
    case B_OCTUP:
        if ((fm1_in.buttons & btn_bit(B_OCTDN)) && (fm1_in.buttons & btn_bit(B_OCTUP)))
            break;                                  /* (both: the update-mode countdown, main loop) */
        oa.octave = (int8_t)clamp(oa.octave + (b == B_OCTUP ? 1 : -1), OCT_MIN, OCT_MAX);
        {
            char t[16], n[4];
            fmt_int(n, oa.octave);
            str_cpy(t, oa.octave > 0 ? "OCTAVE +" : "OCTAVE ", sizeof t);
            ui_cat(t, sizeof t, n);
            oa_say(t);
        }
        break;
    default: break;
    }
}

static void oa_ui_input(void)
{
    static const uint8_t KN[4] = {EN_K1, EN_K2, EN_K3, EN_K4};
    uint32_t rel, edges = fm1_input_edges(&rel), b, f;
    int32_t d;
    for (b = 0; b < NB; b++)
        if (edges & btn_bit(b))
            oa_button(b);
    f = irq_save();
    for (b = 0; b < 4u; b++)
        if ((d = oa_enc(KN[b])) != 0) {
            if (oa.page == OA_PAGE_SETUP)
                oa_setup_turn(b, d);
            else
                (void)orch_ui_adjust_encoder(&o_ui, (uint8_t)b, (int16_t)d);
            oa_hot = (uint8_t)b;
            oa_hot_ms = fm1_ms;
        }
    if ((d = oa_enc(EN_PRESET)) != 0) {             /* the instrument of the selected part, on every page */
        orch_ui_page_t pg = o_ui.page;
        o_ui.page = ORCH_UI_HOME;
        (void)orch_ui_adjust_encoder(&o_ui, 1u, (int16_t)(d > 0 ? 1 : -1));
        o_ui.page = pg;
        irq_restore(f);
        oa_say_part();
        f = irq_save();
    }
    if ((d = oa_enc(EN_SELECT)) != 0) {
        if (oa.page == ORCH_UI_SEQUENCE)
            orch_ui_select_step(&o_ui, (uint8_t)((o_ui.selected_step + o_tonnetz.step_count * 8u + (uint32_t)d) %
                                                 (o_tonnetz.step_count ? o_tonnetz.step_count : 1u)));
        else if (oa.page == ORCH_UI_PERCUSSION)
            orch_ui_select_percussion_step(&o_ui, (uint8_t)((o_ui.selected_percussion_step + 64u + (uint32_t)d) % 16u));
        else if (oa.page == ORCH_UI_SPACE)
            orch_ui_toggle_space_focus(&o_ui);
        else {
            o_ui.selected_part = (uint8_t)((o_ui.selected_part + ORCH_MAX_PARTS * 8u + (uint32_t)d) % ORCH_MAX_PARTS);
            irq_restore(f);
            oa_say_part();
            f = irq_save();
        }
    }
    if ((d = oa_enc(EN_ALGO)) != 0) {
        if (oa.page == ORCH_UI_SEQUENCE) {         /* the lane; with SEQ held: the lane on / off on this step */
            if (fm1_in.buttons & btn_bit(B_SEQ))
                (void)orch_ui_toggle_step_lane(&o_ui);
            else
                o_ui.selected_lane = (uint8_t)((o_ui.selected_lane + ORCH_TONNETZ_LANES * 8u + (uint32_t)d) %
                                               ORCH_TONNETZ_LANES);
        } else if (oa.page == ORCH_UI_PERCUSSION)
            (void)orch_ui_toggle_percussion_hit(&o_ui, (uint8_t)(d > 0 ? 0u : 1u));
        else if (oa.page == ORCH_UI_SEQUENCE + 1u || oa.page == ORCH_UI_ARP)
            (void)orch_transport_set_arp_part(&o_transport,
                                              (uint8_t)((o_transport.arp_part + ORCH_MAX_PARTS * 8u + (uint32_t)d) %
                                                        ORCH_MAX_PARTS));
        else
            o_ui.selected_part = (uint8_t)((o_ui.selected_part + ORCH_MAX_PARTS * 8u + (uint32_t)d) % ORCH_MAX_PARTS);
    }
    (void)orch_ui_service_pending_presets(&o_ui);   /* an instrument waiting for its part to fall silent */
    irq_restore(f);
}

/* ---- LEDs: the page's button, PLAY on the beat, ARP and LATCH lit; keys: held lit; SEQ: the conducting keys at the
 * mid level and the keys of the harmony now sounding lit */
static void oa_led_on(uint8_t *nl, uint32_t id)
{
    uint32_t p, r;
    for (p = 0; p < FM1_NCOL; p++)
        for (r = 1; r < 5u; r++)
            if (FM1_KEYMAP[r][p] == (int8_t)id)
                nl[p] |= (uint8_t)(1u << r);
}
static void oa_leds(void)
{
    static const uint8_t PAGE_BTN[9] = {B_HOME, B_EDIT, B_ENV, B_LFO, B_SEQ, B_ARP, B_FX, B_SCL, B_GLO};
    uint8_t nl[FM1_NCOL], ml[FM1_NCOL], pcs[12];
    uint32_t i, k, bpm = oa_bpm(), beat = 60000u / (bpm ? bpm : 120u);
    if (fm1_led_anim_on())
        return;
    memset(nl, 0, sizeof nl);
    memset(ml, 0, sizeof ml);
    memset(pcs, 0, sizeof pcs);
    oa_led_on(nl, panel.btn[PAGE_BTN[oa.page % 9u]]);
    if (oa.seq_on && fm1_ms % beat < beat / 3u)
        oa_led_on(nl, panel.btn[B_PLAY]);
    if (oa.arp_on)
        oa_led_on(nl, panel.btn[B_ARP]);
    if (oa.seq_on)
        oa_led_on(nl, panel.btn[B_SEQ]);
    if (oa.latch)
        oa_led_on(nl, panel.btn[B_REC]);
    if (fm1_ms - oa.say_ms < 600u && oa.say[0] == 'S' && oa.say[1] == 'C')
        oa_led_on(nl, panel.btn[B_SAVE]);
    if (oa.seq_on)
        for (i = 0; i < o_transport.harmony_count; i++)
            pcs[o_transport.harmony_pitch[i] % 12u] = 1u;
    for (k = 0; k < NKEYS; k++) {
        int32_t n = KEY_BASE_NOTE + (int32_t)k + 12 * oa.octave;
        if ((fm1_in.notes >> k) & 1u)
            oa_led_on(nl, 14u + k);
        else if (oa.seq_on && n >= 0 && pcs[n % 12])
            oa_led_on(k < OA_SPLIT_KEYS ? nl : ml, 14u + k);
        else if (oa.seq_on && k < OA_SPLIT_KEYS)
            oa_led_on(ml, 14u + k);
        else if (n >= 0 && n < 128 && oa.conduct[n])
            oa_led_on(nl, 14u + k);
    }
    for (i = 0; i < FM1_NCOL; i++) {
        fm1_led[i] = nl[i];
        fm1_led_mid[i] = ml[i];
    }
}
static void oa_leds_init(void)                        /* the idle glow under every LED */
{
    uint8_t nl[FM1_NCOL];
    uint32_t i;
    memset(nl, 0, sizeof nl);
    for (i = 0; i < 14u + NKEYS; i++)
        oa_led_on(nl, i);
    for (i = 0; i < FM1_NCOL; i++)
        fm1_led_dim[i] = nl[i];
}

/* ---- the screen ---- */
static uint16_t oa_col(uint16_t c)                    /* the renderer's colours in the palette's */
{
    switch (c) {
    case UI_BG: return T_BG;
    case UI_PANEL: return T_SURF;
    case UI_GOLD: return T_THEME;
    case UI_IVORY: return T_TEXT;
    case UI_DIM: return T_MID;
    default: return c;
    }
}
static void oa_fill_cb(void *c, uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t col)
{ (void)c; cv_rect(x, y, w, h, oa_col(col)); }
static void oa_line_cb(void *c, uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t col)
{ (void)c; cv_line(x1, y1, x2, y2, oa_col(col)); }
static void oa_text_cb(void *c, uint16_t x, uint16_t y, const char *s, uint16_t col)
{ (void)c; cv_text(x, (int32_t)y - 2, &AF_S, s, oa_col(col)); }

static void oa_draw_transport(void)
{
    char t[16];
    uint32_t bpm = oa_bpm(), x;
    cv_begin(240u, 24u, T_SURF);
    cv_text(6, 4, &AF_M, "ORCH", T_THEME);
    fmt_int(t, (int32_t)bpm);
    x = (uint32_t)cv_text(58, 6, &AF_S, t, T_TEXT);
    x = (uint32_t)cv_text((int32_t)x + 3, 6, &AF_S, oa.ext ? "MIDI" : "BPM", T_MID);
    if (oa.seq_on || oa.arp_on) {                   /* the beat: four dots, the one now lit */
        uint32_t b = (o_transport.clock_tick / 96u) % 4u, i;
        for (i = 0; i < 4u; i++)
            cv_rect((int32_t)x + 5 + (int32_t)i * 5, 11, 3, 3, i == b ? T_ACCENT : T_LINE);
    }
    cv_text(136, 6, &AF_S, "SEQ", oa.seq_on ? T_ACCENT : T_DIM);
    cv_text(166, 6, &AF_S, "ARP", oa.arp_on ? T_ACCENT : T_DIM);
    cv_text(197, 6, &AF_S, "LATCH", oa.latch ? T_THEME : T_DIM);
    cv_rect(0, 23, 240, 1, T_LINE);
    oa_blit(0);
}

static void oa_draw_setup(void)
{
    char t[24];
    static const char *const LEN[4] = {"1 BEAT", "2 BEATS", "1 BAR", "2 BARS"};
    uint32_t i;
    cv_begin(240u, 124u, T_BG);
    cv_text(8, 4, &AF_M, "SETUP", T_THEME);
    cv_text(8, 30, &AF_S, "TEMPO", T_MID);
    fmt_int(t, oa.bpm); ui_cat(t, sizeof t, oa.ext ? " BPM (MIDI CLOCK LEADS)" : " BPM");
    cv_text(112, 30, &AF_S, t, T_TEXT);
    cv_text(8, 48, &AF_S, "MIDI CHANNEL", T_MID);
    if (oa.midi_ch) fmt_int(t, oa.midi_ch); else str_cpy(t, "OMNI", sizeof t);
    cv_text(112, 48, &AF_S, t, T_TEXT);
    cv_text(8, 66, &AF_S, "CHORD LENGTH", T_MID);
    for (i = 0; i < 3u && (96u << i) != o_transport.chord_ticks; i++) ;
    cv_text(112, 66, &AF_S, LEN[i < 4u ? i : 1u], T_TEXT);
    cv_text(8, 84, &AF_S, "ARP PART", T_MID);
    fmt_int(t, o_transport.arp_part + 1);
    ui_cat(t, sizeof t, "  ");
    ui_cat(t, sizeof t, orch_preset_get((orch_preset_id_t)o_ui.preset[o_transport.arp_part])->name);
    cv_text(112, 84, &AF_S, t, T_TEXT);
    cv_text(8, 104, &AF_S, "SAVE STORES THE SCENE", T_DIM);
}

static void oa_draw_knobs(const orch_ui_snapshot_t *s)
{
    static const char *const L[9][4] = {
        {"PART", "INSTRUMENT", "PAN", "SECTION"}, {"PART", "SECTION", "LOW", "HIGH"},
        {"ATTACK", "DECAY", "SUSTAIN", "RELEASE"}, {"CC11", "CC2", "PHRASE", "DYNAMICS"},
        {"ROOT", "MOVE", "VELOCITY", "GATE"}, {"PATTERN", "RATE", "OCTAVES", "GATE"},
        {"ROOM", "DECAY", "DAMPING", "WET"}, {"PATTERN", "DIVISION", "GATE", "SWING"},
        {"TEMPO", "MIDI CH", "CHORD", "ARP PART"},
    };
    static const char *const SEND[4] = {"STRINGS", "WINDS", "BRASS", "PERC"};
    static const char *const PC[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static const char *const MV[4] = {"HOLD", "P", "L", "R"};
    static const char *const RATE[5] = {"1/64", "1/32", "1/16", "1/8", "1/4"};
    static const char *const MODE[8] = {"PLAYED", "UP", "DOWN", "UP-DN", "ROTATE", "STRINGS", "WINDS", "BRASS"};
    char v[4][16];
    int32_t val[4] = {0, 0, 0, 0};
    uint32_t i, pg = oa.page < 9u ? oa.page : 0u;
    for (i = 0; i < 4u; i++) v[i][0] = 0;
    switch (pg) {
    case ORCH_UI_HOME:
        val[0] = s->selected_part + 1;
        str_cpy(v[1], orch_preset_short_name((orch_preset_id_t)s->preset), 16);
        val[2] = s->pan; str_cpy(v[3], SEND[s->section & 3u], 16); break;
    case ORCH_UI_PART:
        val[0] = s->selected_part + 1; str_cpy(v[1], SEND[s->section & 3u], 16);
        val[2] = s->range_low; val[3] = s->range_high; break;
    case ORCH_UI_ENVELOPE: val[0] = s->adsr.attack_ms; val[1] = s->adsr.decay_ms; val[2] = s->adsr.sustain;
        val[3] = s->adsr.release_ms; break;
    case ORCH_UI_PERFORMANCE: val[0] = s->section_expression; val[1] = s->excitation; val[2] = s->phrase_depth;
        val[3] = s->base_dynamics; break;
    case ORCH_UI_SEQUENCE:
        str_cpy(v[0], PC[s->root_pc % 12u], 16); if (s->minor) ui_cat(v[0], 16, "m");
        str_cpy(v[1], MV[s->step_transform & 3u], 16); val[2] = s->step_velocity; val[3] = s->step_gate; break;
    case ORCH_UI_ARP:
        str_cpy(v[0], MODE[s->arp_mode & 7u], 16);
        for (i = 0; i < 4u && (6u << i) != s->arp_step_ticks; i++) ;
        str_cpy(v[1], RATE[i], 16); val[2] = s->arp_octaves + 1; val[3] = s->arp_gate; break;
    case ORCH_UI_SPACE:
        if (s->room_focus) for (i = 0; i < 4u; i++) val[i] = s->room_send[i];
        else { val[0] = s->room; val[1] = s->decay; val[2] = s->damping; val[3] = s->wet; }
        break;
    case ORCH_UI_PERCUSSION: val[0] = s->percussion_preset + 1; val[1] = s->percussion_subdivisions;
        val[2] = s->percussion_gate; val[3] = s->percussion_swing; break;
    default:
        val[0] = oa.bpm;
        if (oa.midi_ch) val[1] = oa.midi_ch; else str_cpy(v[1], "OMNI", 16);
        val[2] = o_transport.chord_ticks / 96u; str_cpy(v[2], val[2] == 1 ? "1/4" : val[2] == 2 ? "1/2" :
                                                          val[2] == 4 ? "1 BAR" : "2 BARS", 16);
        val[3] = o_transport.arp_part + 1; break;
    }
    cv_begin(240u, 40u, T_BG);
    for (i = 0; i < 4u; i++) {
        const char *name = pg == ORCH_UI_SPACE && s->room_focus ? SEND[i] : L[pg][i];
        int hot = oa_hot == i && fm1_ms - oa_hot_ms < 1000u;
        int32_t x = (int32_t)i * 60;
        if (!v[i][0]) fmt_int(v[i], val[i]);
        cv_rect(x + 6, 1, 48, 1, hot ? T_ACCENT : T_LINE);
        cv_text(x + 30 - text_w(&AF_S, name) / 2, 4, &AF_S, name, T_MID);
        cv_text(x + 30 - text_w(&AF_S, v[i]) / 2, 21, &AF_S, v[i], hot ? T_ACCENT : T_TEXT);
    }
    oa_blit(2);
}

static void oa_draw_footer(const orch_ui_snapshot_t *s)
{
    char t[40], n[4];
    uint32_t i;
    uint8_t part = o_ui.selected_part;
    cv_begin(240u, 52u, T_SURF);
    fmt_int(n, part + 1);
    cv_text(8, 3, &AF_M, n, T_THEME);
    cv_text(24, 3, &AF_M, orch_preset_get((orch_preset_id_t)o_ui.preset[part])->name, T_TEXT);
    str_cpy(t, "OCT ", sizeof t);
    if (oa.octave > 0) ui_cat(t, sizeof t, "+");
    fmt_int(n, oa.octave); ui_cat(t, sizeof t, n);
    cv_text_r(232, 5, &AF_S, t, T_MID, T_SURF);
    if (fm1_ms - oa.say_ms < 1500u && oa.say[0])
        cv_text(8, 24, &AF_S, oa.say, T_ACCENT);
    else
        cv_text(8, 24, &AF_S, oa.seq_on ? "LOWER KEYS: CHORD   UPPER: SOLO" :
                              oa.arp_on ? "HOLD A CHORD FOR THE ARP" : "PRESET: INSTRUMENT  SELECT: PART",
                T_MID);
    for (i = 0; i < ORCH_MAX_PARTS; i++) {          /* the eight parts: how many voices each sounds */
        uint32_t v = s->part_voices[i] > 6u ? 6u : s->part_voices[i];
        int32_t x = 8 + (int32_t)i * 29;
        cv_rect(x, 44, 24, 5, i == part ? T_SEL : T_RAISE);
        if (v) cv_rect(x, 44, (int32_t)(v * 4u), 5, i == o_transport.arp_part && oa.arp_on ? T_ACCENT : T_THEME);
    }
    oa_blit(3);
}

static void oa_draw(void)
{
    static uint32_t last;
    orch_ui_snapshot_t s;
    orch_ui_display_t d;
    uint32_t f;
    int ok;
    if (!oa_fresh && fm1_ms - last < 33u)           /* ~30 frames a second at most */
        return;
    last = fm1_ms;
    f = irq_save();
    o_ui.page = (orch_ui_page_t)(oa.page < ORCH_UI_PAGE_COUNT ? oa.page : ORCH_UI_HOME);
    ok = orch_ui_read(&o_ui, &s);
    irq_restore(f);
    if (!ok)
        return;
    oa_draw_transport();
    if (oa.page == OA_PAGE_SETUP)
        oa_draw_setup();
    else {
        d.context = 0;
        d.fill_rect = oa_fill_cb;
        d.line = oa_line_cb;
        d.text = oa_text_cb;
        cv_begin(240u, 124u, T_BG);
        orch_ui_render(&s, &d);
    }
    oa_blit(1);
    oa_draw_knobs(&s);
    oa_draw_footer(&s);
    lcd_sync();
    oa_fresh = 0u;
}

/* the splash: the 8-bit letters (as the platform's), plieuwski */
static const struct { char ch; uint8_t row[7]; } OA_PIX[] = {
    {'O', {0x3E, 0x63, 0x63, 0x63, 0x63, 0x63, 0x3E}}, {'R', {0x7E, 0x63, 0x63, 0x7E, 0x6C, 0x66, 0x63}},
    {'C', {0x3E, 0x63, 0x60, 0x60, 0x60, 0x63, 0x3E}}, {'H', {0x63, 0x63, 0x63, 0x7F, 0x63, 0x63, 0x63}},
};
static void oa_splash(void)
{
    static const char W[] = "ORCH";
    int32_t c = 7, gap = 8, w = 4 * 7 * c + 3 * gap, x0 = (240 - w) / 2, l, r, k;
    lcd_fill(0, 0, 240, 240, T_BG);
    cv_begin(240u, (uint32_t)(7 * c), T_BG);
    for (l = 0; l < 4; l++) {
        const uint8_t *g = OA_PIX[0].row;
        uint32_t i;
        for (i = 0; i < sizeof OA_PIX / sizeof OA_PIX[0]; i++)
            if (OA_PIX[i].ch == W[l]) g = OA_PIX[i].row;
        for (r = 0; r < 7; r++)
            for (k = 0; k < 7; k++)
                if (g[r] >> (6 - k) & 1u)
                    cv_rect(x0 + l * (7 * c + gap) + k * c, r * c, c - 1, c - 1, T_THEME);
    }
    cv_blit(0, 44);
    draw_text_box(0, 118, 240, &AF_M, "VIRTUAL ORCHESTRA", T_TEXT, 1);
    draw_text_box(0, 160, 240, &AF_M, "plieuwski", T_THEME, 1);
    draw_text_box(0, 216, 240, &AF_S, FELUCCA_VERSION, T_DIM, 1);
    oa_fresh = 1u;
}
