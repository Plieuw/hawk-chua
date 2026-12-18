/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ENGINE_H
#define ORCH_ENGINE_H

#include <stdint.h>
#include "orch_reverb.h"
#include "orch_event.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ORCH_MAX_VOICES 16u
#define ORCH_MAX_PARTS 8u
#define ORCH_SAMPLE_RATE 44100u
#define ORCH_Q15_ONE 32767
/* Percussion excitation_decay value meaning: no per-sample excitation decay. */
#define ORCH_EXCITATION_SUSTAIN 0xffffu

typedef enum {
    ORCH_FAMILY_STRINGS = 0,
    ORCH_FAMILY_WOODWINDS,
    ORCH_FAMILY_BRASS,
    ORCH_FAMILY_PERCUSSION,
    ORCH_FAMILY_COUNT
} orch_family_t;

typedef enum {
    ORCH_STRING_PROFILE_VIOLIN = 0,
    ORCH_STRING_PROFILE_VIOLA,
    ORCH_STRING_PROFILE_CELLO,
    ORCH_STRING_PROFILE_CONTRABASS,
    ORCH_WIND_PROFILE_FLUTE,
    ORCH_WIND_PROFILE_PICCOLO,
    ORCH_WIND_PROFILE_OBOE,
    ORCH_WIND_PROFILE_CLARINET,
    ORCH_WIND_PROFILE_BASSOON,
    ORCH_BRASS_PROFILE_HORN,
    ORCH_BRASS_PROFILE_TRUMPET,
    ORCH_BRASS_PROFILE_TROMBONE,
    ORCH_BRASS_PROFILE_TUBA,
    ORCH_PERCUSSION_PROFILE_TIMPANI,
    ORCH_PERCUSSION_PROFILE_SNARE,
    ORCH_PERCUSSION_PROFILE_BASS_DRUM,
    ORCH_PERCUSSION_PROFILE_CYMBAL,
    ORCH_PERCUSSION_PROFILE_TRIANGLE,
    ORCH_PERCUSSION_PROFILE_TAMTAM,
    ORCH_PERCUSSION_PROFILE_TAMBOURINE,
    ORCH_PERCUSSION_PROFILE_WOODBLOCK,
    ORCH_PERCUSSION_PROFILE_GLOCKENSPIEL,
    ORCH_PERCUSSION_PROFILE_XYLOPHONE,
    ORCH_PERCUSSION_PROFILE_MARIMBA,
    ORCH_PERCUSSION_PROFILE_VIBRAPHONE,
    ORCH_PERCUSSION_PROFILE_TUBULAR_BELLS,
    /* Plucked continuo: struck/plucked one-shot bodies on the shared
     * percussion renderer; melodic routing is decided by event source. */
    ORCH_PERCUSSION_PROFILE_HARP,
    ORCH_PERCUSSION_PROFILE_HARPSICHORD,
    ORCH_MODEL_PROFILE_COUNT
} orch_model_profile_t;

typedef enum {
    ORCH_ENV_OFF = 0,
    ORCH_ENV_ATTACK,
    ORCH_ENV_DECAY,
    ORCH_ENV_SUSTAIN,
    ORCH_ENV_RELEASE
} orch_env_stage_t;

typedef struct {
    uint16_t attack_ms;
    uint16_t decay_ms;
    uint8_t sustain;
    uint16_t release_ms;
} orch_adsr_t;

typedef struct {
    uint32_t note_id;
    uint32_t phase;
    uint32_t phase_inc;
    uint32_t base_inc;  /* the note's own increment; phase_inc = base_inc + vibrato */
    uint32_t noise;
    uint32_t age;
    uint32_t env_level;
    uint32_t env_step;
    uint32_t decay_step;
    uint32_t release_samples;
    uint32_t sustain_level;
    uint16_t excitation;
    uint16_t excitation_decay;
    uint16_t pitch;
    uint16_t vib_phase; /* delayed vibrato LFO (control rate: once per render call) */
    uint16_t vib_age;   /* samples since NOTE_ON, saturating */
    uint8_t vib_cents;  /* profile vibrato depth, cents (0: none) */
    uint8_t vib_rate;   /* LFO phase step per sample (8 ~ 5.4 Hz) */
    uint8_t velocity;
    uint8_t part;
    uint8_t player; /* virtual orchestra player; 0xff = unassigned */
    uint8_t family;
    uint8_t model_profile;
    const int16_t *wave_table; /* selected at NOTE_ON; shared read-only table */
    const int16_t *wave_table_secondary; /* optional string register morph table */
    const int16_t *wave_table_soft; /* the primary's soft (pp) layer, measured; 0: one layer */
    const int16_t *wave_table_secondary_soft;
    uint8_t dyn_mix;        /* 0 soft .. 255 loud layer: velocity x breath / bow (+ CC74); control rate */
    uint8_t wave_table_mix; /* live 0..255 secondary weight; control-rate only */
    uint8_t wave_table_base_mix; /* pitch/register seam weight before CC74 */
    uint8_t articulation;
    uint8_t pan;       /* 0 = left, 64 = centre, 127 = right */
    uint8_t expression;/* CC11, 0..127 */
    uint8_t breath;    /* CC2: breath pressure / bow energy, 0..127 */
    uint8_t wind_noise_mix; /* profile coefficient cached at NOTE_ON */
    uint8_t wind_breath_curve; /* CC2 response, cached at NOTE_ON */
    uint8_t brass_pressure_curve; /* profile coefficient cached at NOTE_ON */
    uint8_t string_bow_curve; /* CC2 bow response, cached at NOTE_ON */
    uint8_t percussion_noise_mix; /* 0..127, cached at NOTE_ON */
    uint8_t stage;
    uint8_t active;
} orch_voice_t;

typedef struct {
    orch_voice_t voices[ORCH_MAX_VOICES];
    orch_adsr_t adsr[ORCH_FAMILY_COUNT];
    orch_adsr_t part_adsr[ORCH_MAX_PARTS];
    uint8_t part_family[ORCH_MAX_PARTS];
    uint8_t part_model_profile[ORCH_MAX_PARTS];
    uint8_t part_expression[ORCH_MAX_PARTS];
    uint8_t part_breath[ORCH_MAX_PARTS];
    uint8_t part_timbre[ORCH_MAX_PARTS]; /* CC74, neutral at 64 */
    uint8_t part_mod[ORCH_MAX_PARTS];    /* CC1: added vibrato depth */
    uint8_t part_pan[ORCH_MAX_PARTS];
    uint8_t part_section[ORCH_MAX_PARTS];
    uint8_t part_kit[ORCH_MAX_PARTS]; /* 1: percussion part plays the channel-10 kit by key */
    uint16_t mix_gain; /* Q15 per-voice mix level (headroom for the ensemble; no limiter) */
    uint32_t age_counter;
    uint32_t voice_steals;
    uint32_t rejected_notes;
} orch_engine_t;

void orch_engine_init(orch_engine_t *engine);
void orch_engine_set_adsr(orch_engine_t *engine, orch_family_t family,
                          const orch_adsr_t *adsr);
/* UI-safe per-part read/write accessors; values are copied, never exposed by pointer. */
int orch_engine_set_part_adsr(orch_engine_t *engine, uint8_t part,
                              const orch_adsr_t *adsr);
int orch_engine_get_part_adsr(const orch_engine_t *engine, uint8_t part,
                              orch_adsr_t *adsr);
uint8_t orch_engine_get_part_pan(const orch_engine_t *engine, uint8_t part);
uint8_t orch_engine_get_part_control(const orch_engine_t *engine, uint8_t part,
                                     uint8_t controller);
uint8_t orch_engine_get_part_family(const orch_engine_t *engine, uint8_t part);
uint32_t orch_engine_get_voice_steals(const orch_engine_t *engine);
uint32_t orch_engine_get_rejected_notes(const orch_engine_t *engine);

void orch_engine_set_part_pan(orch_engine_t *engine, uint8_t part, uint8_t pan);
/* Kit mode: each NOTE_ON on a percussion part picks its body by MIDI key
 * (GM-style orchestral kit); unmapped keys are rejected. */
int orch_engine_set_part_kit(orch_engine_t *engine, uint8_t part, uint8_t enabled);
/* Kit piece model profile for a key, or ORCH_MODEL_PROFILE_COUNT if unmapped. */
uint8_t orch_engine_kit_profile(uint8_t pitch);
/* Canonical section assignment shared by performance, mix and room sends. */
int orch_engine_set_part_section(orch_engine_t *engine, uint8_t part,
                                 uint8_t section);
int orch_engine_note_on(orch_engine_t *engine, uint32_t note_id, uint8_t pitch,
                        uint8_t velocity, uint8_t part, orch_family_t family);
int orch_engine_note_on_player(orch_engine_t *engine, uint32_t note_id,
                               uint8_t pitch, uint8_t velocity, uint8_t part,
                               uint8_t player, orch_family_t family);
int orch_engine_note_on_articulated(orch_engine_t *engine, uint32_t note_id,
                                    uint8_t pitch, uint8_t velocity,
                                    uint8_t part, uint8_t player,
                                    orch_family_t family,
                                    orch_articulation_t articulation);
void orch_engine_note_off(orch_engine_t *engine, uint32_t note_id);
void orch_engine_control_change(orch_engine_t *engine, uint8_t part,
                                uint8_t controller, uint8_t value);
void orch_engine_all_notes_off(orch_engine_t *engine, uint8_t part);
void orch_engine_render(orch_engine_t *engine, int16_t *stereo_out,
                        uint16_t frames);
/* Integrated path: routes paired parts to four shared orchestral section
 * sends and returns the single shared room with the dry orchestra.
 * Section assignment comes from engine->part_section, not part numbering. */
void orch_engine_render_reverb(orch_engine_t *engine, orch_reverb_t *reverb,
                               int16_t *stereo_out, uint16_t frames);
uint8_t orch_engine_active_voices(const orch_engine_t *engine);

#ifdef __cplusplus
}
#endif
#endif
