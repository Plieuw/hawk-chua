/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_INSTRUMENT_PRESET_H
#define ORCH_INSTRUMENT_PRESET_H
#include "orch_engine.h"
#include "orch_tonnetz.h"

typedef enum {
    ORCH_PRESET_VIOLIN = 0, ORCH_PRESET_VIOLA, ORCH_PRESET_CELLO,
    ORCH_PRESET_CONTRABASS, ORCH_PRESET_PIZZICATO_STRINGS,
    ORCH_PRESET_FLUTE, ORCH_PRESET_PICCOLO, ORCH_PRESET_OBOE,
    ORCH_PRESET_CLARINET, ORCH_PRESET_BASSOON,
    ORCH_PRESET_FRENCH_HORN, ORCH_PRESET_TRUMPET,
    ORCH_PRESET_TROMBONE, ORCH_PRESET_TUBA,
    ORCH_PRESET_TIMPANI, ORCH_PRESET_CONCERT_SNARE,
    ORCH_PRESET_BASS_DRUM, ORCH_PRESET_SUSPENDED_CYMBAL,
    ORCH_PRESET_ORCHESTRAL_TRIANGLE,
    /* Full-catalogue additions (appended: existing IDs stay stable). */
    ORCH_PRESET_ENGLISH_HORN, ORCH_PRESET_BASS_CLARINET,
    ORCH_PRESET_CONTRABASSOON, ORCH_PRESET_BASS_TROMBONE,
    ORCH_PRESET_HARP, ORCH_PRESET_HARPSICHORD,
    ORCH_PRESET_TAMTAM, ORCH_PRESET_TAMBOURINE, ORCH_PRESET_WOODBLOCK,
    ORCH_PRESET_GLOCKENSPIEL, ORCH_PRESET_XYLOPHONE, ORCH_PRESET_MARIMBA,
    ORCH_PRESET_VIBRAPHONE, ORCH_PRESET_TUBULAR_BELLS,
    /* Whole channel-10 orchestral kit on one part (piece chosen by key). */
    ORCH_PRESET_ORCHESTRAL_KIT,
    ORCH_PRESET_COUNT
} orch_preset_id_t;

typedef struct {
    uint8_t sequence_velocity;
    uint8_t arp_velocity;
    uint8_t sequence_gate;
    uint8_t arp_gate;
    uint8_t phrase_accent[4];
    uint8_t arp_order[4];
    uint8_t octave_lift[4];
} orch_instrument_phrase_profile_t;

typedef struct {
    const char *name;
    orch_family_t family;
    uint8_t model_profile;
    orch_adsr_t envelope;
    uint8_t default_pan;
    uint8_t default_breath;
    uint8_t range_low;
    uint8_t range_high;
    uint8_t range_center;
    orch_part_role_t role;
    orch_articulation_t default_articulation;
    uint8_t articulation_gate_percent;
} orch_instrument_preset_t;

/* Immutable per-preset phrase data; all values are 0..127 or bounded indices. */
const orch_instrument_phrase_profile_t *orch_preset_phrase_profile(orch_preset_id_t id);
/* Shape a generated NOTE_ON at event rate. phrase_step wraps over four cells.
 * Pitch, timing position, note IDs and NOTE_OFF are never altered. */
int orch_preset_shape_phrase_event(orch_event_t *event, orch_preset_id_t id,
                                   uint8_t phrase_step);
/* Apply a profile-specific brass NOTE_ON accent and MARCATO articulation on a conductor downbeat. */
int orch_preset_apply_downbeat_accent(orch_event_t *event, orch_preset_id_t id);
const orch_instrument_preset_t *orch_preset_get(orch_preset_id_t id);
int orch_preset_apply(orch_engine_t *engine, uint8_t part, orch_preset_id_t id);
/* Apply preset articulation once to a newly-created NOTE_ON before scheduling.
 * NOTE_OFF events and their note IDs/timestamps are never modified. */
int orch_preset_prepare_event(orch_event_t *event, orch_preset_id_t id);
/* Apply only the preset's playable register to a Tonnetz lane. */
int orch_preset_apply_tonnetz_range(orch_tonnetz_config_t *config,
                                    uint8_t lane, orch_preset_id_t id);
/* MIDI channel 10 (zero-based 9): GM-style orchestral kit. Returns the kit
 * piece for a key, or ORCH_PRESET_COUNT for an unmapped key (rejected, never
 * silently replaced by another instrument). */
#define ORCH_MIDI_CHANNEL_DRUMS 9u
orch_preset_id_t orch_drum_map_find(uint8_t midi_note);
/* Short display name (max 8 characters) for the FM1 LCD. */
const char *orch_preset_short_name(orch_preset_id_t id);
int orch_preset_note_on(orch_engine_t *engine, uint32_t note_id, uint8_t pitch,
                        uint8_t velocity, uint8_t part, orch_preset_id_t id);
#endif
