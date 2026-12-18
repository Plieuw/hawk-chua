/* SPDX-License-Identifier: GPL-3.0-only */
/* ORCH on the FM-1 (FELUCCA_ORCH=1): the canonical orchestra engine from Plieuw/orch, vendored unchanged in
 * firmware/src/orch/ (see orch/VENDORED), and the thin adapter the rest of this firmware calls.
 *
 * Who calls what:
 *   audio ISR   synth.c (notes, render), keys.c (MIDI CC, channel 10), arp.c (ARP notes), karma.c (the SEQ clock)
 *   main loop   orch_ui.c (pages, encoders, drawing; under irq_save where it changes engine state)
 *
 * The orchestra: 8 parts (performance sections: 0-1 strings, 2-3 winds, 4-5 brass, 6-7 percussion), 4 Tonnetz
 * lanes routed to parts, one shared stereo room. What you play on the keys goes to the selected part (HOME, knob
 * 1); SEQ (held chord or LATCH) runs the Tonnetz progression in the key of the chord you hold, with the chord ARP
 * and the percussion table on the same clock; the ARP alone arpeggiates the held keys on the selected part.
 * MIDI channel 10 plays the orchestral kit on part 8.
 *
 * Live notes outside the selected instrument's register are folded by octaves into it (only live input: the
 * Tonnetz, ARP and percussion generators keep ORCH's strict register rule). */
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
#include "orch/orch_ui_input.c"
#include "orch/orch_ui_led.c"
#include "orch/orch_ui_output.c"

/* ---------------------------------------------------- the old adapter API (synth.c, keys.c, arp.c, karma.c) --- */
typedef enum { ORCH_SOURCE_MANUAL = 0, ORCH_SOURCE_ARP = 1, ORCH_SOURCE_SEQ = 2 } orch_source_t;
typedef uint8_t orch_instrument_t;                  /* a preset ID (orch_instrument_preset.h) */
#define ORCH_INSTRUMENT_COUNT ORCH_PRESET_COUNT
#define ORCH_KIT_PART 7u
typedef struct {
    uint32_t rendered_frames, note_ons, note_offs, voice_steals, event_overflows;
    uint8_t active_voices;
    uint8_t part_active_voices[ORCH_MAX_PARTS];
} orch_stats_t;

/* the orchestra's state: big tables in the pool (app.ld), the rest in RAM */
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

static volatile uint32_t o_frame;                   /* frames rendered */
static uint32_t o_tick_q8, o_tick_rem;              /* the conductor's musical tick (96 per quarter), Q8 */
static uint32_t o_bpm = 120u;
static uint16_t o_gain = 32767u;
static uint8_t o_source = ORCH_SOURCE_MANUAL;
static uint32_t o_live_id = 0x100000u;              /* live note IDs (generators use 0x4000 .. 0xFFFF) */
static uint32_t o_note_id[2][128];                  /* per MULTI part (A, B) and key: the sounding note */
static uint8_t o_note_part[2][128];
static uint32_t o_kit_id[128];
static uint32_t o_overflows, o_ons, o_offs;
static uint8_t o_seq_steps_per_chord = 2u;          /* Tonnetz chord length: beats (quarters) */

/* the default scene: a small orchestra that sounds right away */
static const uint8_t O_SCENE[ORCH_MAX_PARTS] = {
    ORCH_PRESET_VIOLIN, ORCH_PRESET_CELLO, ORCH_PRESET_FLUTE, ORCH_PRESET_CLARINET,
    ORCH_PRESET_FRENCH_HORN, ORCH_PRESET_TROMBONE, ORCH_PRESET_HARP, ORCH_PRESET_ORCHESTRAL_KIT
};
static const uint8_t O_LANE_PART[ORCH_TONNETZ_LANES] = {1u, 4u, 3u, 0u};   /* bass cello, tenor horn, alto clarinet,
                                                                              * soprano violin */
static const uint8_t O_PROGRESSION[8] = {          /* an eight-chord Tonnetz walk: HOLD, then P / L / R moves */
    ORCH_TONNETZ_HOLD, ORCH_TONNETZ_L, ORCH_TONNETZ_R, ORCH_TONNETZ_L,
    ORCH_TONNETZ_P, ORCH_TONNETZ_R, ORCH_TONNETZ_L, ORCH_TONNETZ_P
};

static int orch_scene_preset(uint8_t part, uint8_t id)   /* (as orch_ui.c's own: engine, players, lanes, phrasing) */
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
    o_ui.preset[part] = id;
    return 1;
}

static void orch_init(void)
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
        o_tonnetz.steps[i].transform = O_PROGRESSION[i];
        o_tonnetz.steps[i].velocity = (uint8_t)(i % 4u == 0u ? 108u : 92u);
        o_tonnetz.steps[i].gate = 92u;
    }
    for (i = 0u; i < ORCH_TONNETZ_LANES; i++)
        (void)orch_tonnetz_set_lane_part(&o_tonnetz, i, O_LANE_PART[i]);
    orch_tonnetz_init(&o_tonnetz_state, &o_tonnetz);
    orch_arp_pattern_config_init(&o_arp);
    orch_arp_pattern_init(&o_arp_state);
    orch_arp_config_init(&o_ornaments);
    orch_space_control_init(&o_space, &o_room);
    orch_percussion_config_init(&o_perc, ORCH_PERCUSSION_ORCHESTRAL, ORCH_KIT_PART);
    orch_percussion_state_init(&o_perc_state);
    orch_transport_init(&o_transport, &o_tonnetz, &o_tonnetz_state, &o_arp, &o_arp_state, &o_sched);
    orch_ui_init(&o_ui, &o_engine, &o_perf, &o_tonnetz, &o_tonnetz_state, &o_arp, &o_ornaments, &o_space, 0, 0);
    orch_ui_bind_transport(&o_ui, &o_transport);
    orch_ui_bind_percussion(&o_ui, &o_perc, &o_perc_state);
    for (i = 0u; i < ORCH_MAX_PARTS; i++)
        (void)orch_scene_preset(i, O_SCENE[i]);
    o_ui.selected_part = 0u;
    memset(o_note_id, 0, sizeof o_note_id);
    memset(o_kit_id, 0, sizeof o_kit_id);
    o_frame = 0u;
    o_tick_q8 = o_tick_rem = 0u;
    o_source = ORCH_SOURCE_MANUAL;
    memset(&o_cue, 0, sizeof o_cue);
    orch_performance_update(&o_perf, &o_engine, 0u, &o_cue);
    orch_transport_set_conductor_cue(&o_transport, &o_cue);
}

static uint32_t orch_get_render_frame(void) { return o_frame; }
static void orch_set_event_source(orch_source_t s) { o_source = (uint8_t)s; }
static void orch_set_master_gain(uint16_t q15) { o_gain = q15; }
static void orch_set_seq_on(uint8_t on)            /* (the SEQ off: its transport stops at once) */
{
    if (!on && o_transport.sequence_running)
        orch_transport_set_sequence_running(&o_transport, 0u);
}
static void orch_set_tempo(uint32_t bpm) { o_bpm = bpm < 20u ? 20u : bpm > 300u ? 300u : bpm; }

static uint8_t orch_live_part(uint8_t mp)          /* MULTI A: the selected part; B: the one after it */
{
    return (uint8_t)((o_ui.selected_part + (mp & 1u)) % ORCH_MAX_PARTS);
}

static uint8_t orch_fold(uint8_t part, uint8_t pitch)   /* live notes: into the instrument's register by octaves */
{
    const orch_instrument_preset_t *p = orch_preset_get((orch_preset_id_t)o_ui.preset[part]);
    int32_t n = pitch;
    if (!p || p->range_high - p->range_low < 12u)
        return pitch;
    while (n < p->range_low) n += 12;
    while (n > p->range_high) n -= 12;
    return (uint8_t)n;
}

static int orch_live_event(uint8_t type, uint8_t pitch, uint8_t vel, uint8_t part, uint32_t id)
{
    orch_event_t e;
    memset(&e, 0, sizeof e);
    e.type = type;
    e.source = o_source == ORCH_SOURCE_ARP ? ORCH_EVENT_SOURCE_ARP :
               o_source == ORCH_SOURCE_SEQ ? ORCH_EVENT_SOURCE_SEQUENCE : ORCH_EVENT_SOURCE_MIDI;
    e.pitch = pitch;
    e.velocity = vel;
    e.part = part;
    e.player = 0xFFu;
    e.target_frame = o_frame;
    e.musical_tick = o_tick_q8 >> 8;
    e.note_id = id;
    e.source_event_id = id;
    if (type == ORCH_EVENT_NOTE_ON) {
        if (!orch_preset_prepare_event(&e, (orch_preset_id_t)o_ui.preset[part]))
            return 0;
        e.duration_frames = e.duration_ticks = 0u;  /* (held: the key's own note off ends it) */
        (void)orch_performance_prepare_event(&o_perf, &o_cue, &e);
    } else {
        e.section = o_perf.part_section[part];
        e.target_frame = o_frame + 1u;              /* (the scheduler puts an off before an on at the same frame: an
                                                     * on and its off in one block keep their order this way) */
    }
    if (!orch_scheduler_enqueue(&o_sched, &e, 1u)) {
        o_overflows++;
        return 0;
    }
    return 1;
}

static int orch_enqueue_note_on(uint8_t key, uint8_t pitch, uint8_t vel, uint8_t mp)
{
    uint8_t part = orch_live_part(mp), m = (uint8_t)(mp & 1u);
    uint32_t id;
    if (key > 127u || !vel)
        return 0;
    if (o_note_id[m][key])                          /* (the same key again: let the old one go first) */
        (void)orch_live_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, o_note_part[m][key], o_note_id[m][key]);
    id = o_live_id++;
    if (o_live_id > 0xFFFFFFu)
        o_live_id = 0x100000u;
    o_note_id[m][key] = 0u;
    if (!orch_live_event(ORCH_EVENT_NOTE_ON, orch_fold(part, pitch), vel, part, id))
        return 0;
    o_note_id[m][key] = id;
    o_note_part[m][key] = part;
#ifdef ORCH_TRACE
    ORCH_TRACE("on key %u id %x src %u t %u\n", key, id, o_source, o_frame);
#endif
    o_ons++;
    return 1;
}

static int orch_enqueue_note_off(uint8_t key, uint8_t mp)
{
    uint8_t m = (uint8_t)(mp & 1u);
    uint32_t id;
    if (key > 127u || !(id = o_note_id[m][key]))
        return 0;
    o_note_id[m][key] = 0u;
    o_offs++;
#ifdef ORCH_TRACE
    ORCH_TRACE("off key %u id %x t %u\n", key, id, o_frame);
#endif
    if (orch_live_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, o_note_part[m][key], id))
        return 1;
    orch_engine_note_off(&o_engine, id);            /* (queue full: release it now rather than leave it hanging) */
    return 0;
}

static void orch_kit_note(uint8_t key, uint8_t vel)   /* MIDI channel 10: the orchestral kit, part 8 */
{
    uint8_t s = o_source;
    if (key > 127u)
        return;
    o_source = ORCH_SOURCE_MANUAL;
    if (vel) {
        uint32_t id = o_live_id++;
        if (o_live_id > 0xFFFFFFu)
            o_live_id = 0x100000u;
        if (orch_live_event(ORCH_EVENT_NOTE_ON, key, vel, ORCH_KIT_PART, id))
            o_kit_id[key] = id;
    } else if (o_kit_id[key]) {                     /* (one-shots ring on; the off frees the player) */
        (void)orch_live_event(ORCH_EVENT_NOTE_OFF, 0u, 0u, ORCH_KIT_PART, o_kit_id[key]);
        o_kit_id[key] = 0u;
    }
    o_source = s;
}

static void orch_release_players(void)
{
    memset(o_perf.player_active, 0, sizeof o_perf.player_active);
    memset(o_perf.player_note_id, 0, sizeof o_perf.player_note_id);
}

static void orch_enqueue_all_off(void)              /* everything let go (the tails ring out) */
{
#ifdef ORCH_TRACE
    ORCH_TRACE("ALL OFF t %u\n", o_frame);
#endif
    orch_scheduler_init(&o_sched);
    orch_engine_all_notes_off(&o_engine, ORCH_MAX_PARTS);
    orch_release_players();
    memset(o_note_id, 0, sizeof o_note_id);
    memset(o_kit_id, 0, sizeof o_kit_id);
}

static void orch_kill(void)                         /* silence at once */
{
    uint8_t i;
    orch_enqueue_all_off();
    for (i = 0u; i < ORCH_MAX_VOICES; i++) {
        o_engine.voices[i].active = 0u;
        o_engine.voices[i].stage = ORCH_ENV_OFF;
    }
}

/* MIDI CC 11 (expression) feeds the conductor's section level (it owns CC11 on the engine); CC 2 (breath),
 * CC 74 (brightness) go to the part; the player index is MULTI A (0) or B (1) */
static void orch_set_player_expression(uint8_t player, uint16_t q15)
{
    uint8_t part = orch_live_part(player), sec = o_perf.part_section[part] % ORCH_CONDUCTOR_SECTIONS;
    o_perf.conductor.section_expression[sec] = (uint8_t)(((uint32_t)q15 * 127u + 16383u) / 32767u);
    o_perf.expression_initialized = 0u;
}
static void orch_set_player_breath(uint8_t player, uint16_t q15)
{
    orch_engine_control_change(&o_engine, orch_live_part(player), 2u, (uint8_t)(((uint32_t)q15 * 127u + 16383u) / 32767u));
}
static void orch_set_player_timbre(uint8_t player, uint8_t v)
{
    orch_engine_control_change(&o_engine, orch_live_part(player), 74u, v);
}

static void orch_set_room_wet(uint8_t v) { orch_reverb_set_parameter(&o_room, ORCH_REVERB_PARAM_WET, v); }

static void orch_set_instrument(uint8_t player, orch_instrument_t id)   /* program change: the part's instrument,
                                                                          * when its notes have ended */
{
    uint8_t part = orch_live_part(player);
    if (id >= ORCH_PRESET_COUNT)
        return;
    o_ui.pending_preset[part] = id;
    o_ui.pending_preset_mask = (uint8_t)(o_ui.pending_preset_mask | (1u << part));
}

/* ---- the SEQ (karma.c's clock): the Tonnetz progression, the chord ARP and the percussion table --- */
static void orch_sequence_reset(void)
{
    uint8_t root = o_tonnetz_state.root_pc, minor = o_tonnetz_state.minor;
    orch_transport_set_sequence_running(&o_transport, 0u);
    orch_tonnetz_init(&o_tonnetz_state, &o_tonnetz);
    o_tonnetz_state.root_pc = root;
    o_tonnetz_state.minor = minor;
    orch_arp_pattern_init(&o_arp_state);
    orch_percussion_state_init(&o_perc_state);
}
static void orch_sequence_set_chord(uint8_t root_pc, uint8_t minor)   /* the chord held: the progression's key */
{
    o_tonnetz_state.root_pc = (uint8_t)(root_pc % 12u);
    o_tonnetz_state.minor = (uint8_t)(minor != 0u);
    o_tonnetz.root_pc = o_tonnetz_state.root_pc;
}
static void orch_sequence_set_arp_enabled(uint8_t on) { orch_transport_set_arp_running(&o_transport, on); }
static uint8_t orch_sequence_get_step_ticks(void)  /* MIDI clocks (24 a quarter) per Tonnetz chord */
{
    return (uint8_t)(24u * o_seq_steps_per_chord);
}
static uint8_t orch_sequence_get_step_count(void) { return o_tonnetz.step_count ? o_tonnetz.step_count : 1u; }
static uint8_t orch_sequence_step(uint32_t frame, uint32_t clocks, uint32_t step_frames, uint32_t step_clocks)
{
    uint32_t ticks = step_clocks * 4u, per = o_arp.step_ticks ? o_arp.step_ticks : 24u;   /* (96 a quarter) */
    o_tick_q8 = (clocks * 4u) << 8;                 /* (the conductor follows the SEQ's own clock) */
    o_tick_rem = 0u;
    orch_transport_set_sequence_running(&o_transport, 1u);
    orch_transport_set_arp_steps_per_chord(&o_transport, (uint8_t)(ticks / per > 16u ? 16u : ticks / per ? ticks / per : 1u));
    return (uint8_t)orch_transport_sequence_step(&o_transport, frame, clocks * 4u, step_frames, ticks);
}

/* ---- the audio block --- */
static void orch_render_block(int32_t *out, uint32_t n)
{
    static int16_t buf[2u * CTL];
    uint32_t i;
    /* the conductor: one cue per block, the tick from the tempo (MIDI clock first, else the BPM) */
    {   /* (no 64-bit division on the target: Q8 ticks with the remainder carried) */
        uint32_t num = n * o_bpm * 96u * 256u + o_tick_rem;
        o_tick_q8 += num / (60u * FS);
        o_tick_rem = num % (60u * FS);
    }
    orch_performance_update(&o_perf, &o_engine, o_tick_q8 >> 8, &o_cue);
    orch_transport_set_conductor_cue(&o_transport, &o_cue);
    (void)orch_scheduler_dispatch_performance(&o_sched, &o_engine, &o_perf, o_frame + n, 24u);
    orch_engine_render_reverb(&o_engine, &o_room, buf, (uint16_t)n);
    for (i = 0; i < 2u * n; i++)
        out[i] = ((int32_t)buf[i] * o_gain) >> 15;
    o_frame += n;
}
static void orch_render_q15(int32_t *out, uint32_t n)   /* n stereo frames, Q15 in int32, interleaved */
{
    while (n) {
        uint32_t k = n > CTL ? CTL : n;
        orch_render_block(out, k);
        out += 2u * k;
        n -= k;
    }
}

static uint8_t o_engine_active(void) { return orch_engine_active_voices(&o_engine); }

static void orch_get_stats(orch_stats_t *s)
{
    uint8_t i;
    memset(s, 0, sizeof *s);
    s->rendered_frames = o_frame;
    s->note_ons = o_ons;
    s->note_offs = o_offs;
    s->voice_steals = o_engine.voice_steals;
    s->event_overflows = o_overflows + o_sched.dropped_batches;
    for (i = 0u; i < ORCH_MAX_VOICES; i++)
        if (o_engine.voices[i].active) {
            s->active_voices++;
            if (o_engine.voices[i].part < ORCH_MAX_PARTS)
                s->part_active_voices[o_engine.voices[i].part]++;
        }
}
