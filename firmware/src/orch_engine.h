/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ENGINE_H
#define ORCH_ENGINE_H
#include <stdint.h>
#include "orch_event.h"
#include "orch_reverb.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_PART_COUNT 4u
#define ORCH_ENVELOPE_MAX_MS 20000u
#ifndef ORCH_MAX_VOICES
/* Four lanes/parts with a four-voice divisi budget each. Override at build time
   only after target CPU/DMA profiling; the host default is not a hardware guarantee. */
#define ORCH_MAX_VOICES 16u
#endif
#if ORCH_MAX_VOICES < ORCH_PART_COUNT || (ORCH_MAX_VOICES % ORCH_PART_COUNT) != 0
#error "ORCH_MAX_VOICES must be a positive multiple of ORCH_PART_COUNT"
#endif
#define ORCH_VOICES_PER_PART (ORCH_MAX_VOICES / ORCH_PART_COUNT)
#define ORCH_EVENT_CAPACITY ORCH_EVENT_QUEUE_CAPACITY
typedef enum {
    /* Bowed strings */ ORCH_VIOLIN=0, ORCH_VIOLA, ORCH_CELLO, ORCH_CONTRABASS,
    /* Woodwinds */ ORCH_PICCOLO, ORCH_FLUTE, ORCH_ALTO_FLUTE, ORCH_OBOE, ORCH_ENGLISH_HORN,
    ORCH_E_FLAT_CLARINET, ORCH_CLARINET, ORCH_BASS_CLARINET, ORCH_BASSOON, ORCH_CONTRABASSOON,
    /* Brass */ ORCH_TRUMPET, ORCH_CORNET, ORCH_FLUGELHORN, ORCH_FRENCH_HORN,
    ORCH_TROMBONE, ORCH_BASS_TROMBONE, ORCH_EUPHONIUM, ORCH_TUBA,
    /* Plucked and keyboard */ ORCH_HARP, ORCH_PIANO, ORCH_CELESTA, ORCH_ORGAN,
    /* Tuned and orchestral percussion */ ORCH_TIMPANI, ORCH_GLOCKENSPIEL, ORCH_XYLOPHONE, ORCH_MARIMBA,
    ORCH_VIBRAPHONE, ORCH_TUBULAR_BELLS, ORCH_TRIANGLE, ORCH_CYMBALS,
    ORCH_SNARE_DRUM, ORCH_BASS_DRUM, ORCH_TAM_TAM, ORCH_WOODBLOCK,
    ORCH_INSTRUMENT_COUNT
} orch_instrument_t;
typedef enum { ORCH_SOURCE_MANUAL=0, ORCH_SOURCE_ARP=1, ORCH_SOURCE_SEQ=2 } orch_source_t;
typedef struct {
    uint16_t attack_ms, hold_ms, decay_ms, sustain_q15, release_ms;
    uint8_t one_shot;
} orch_envelope_t;
typedef struct {
    uint32_t rendered_frames, note_ons, note_offs, arp_note_ons, seq_note_ons;
    uint32_t voice_steals, event_overflows, longest_envelope_remaining;
    uint8_t active_voices, releasing_voices;
    uint8_t part_active_voices[ORCH_PART_COUNT];
} orch_stats_t;
void orch_init(void);
uint32_t orch_get_render_frame(void);
int orch_enqueue_event(const orch_event_t *event);
int orch_enqueue_note_on(uint8_t source_note, uint8_t pitch, uint8_t velocity, uint8_t part);
int orch_enqueue_note_off(uint8_t source_note, uint8_t part);
void orch_enqueue_all_off(void);
void orch_kill(void);
void orch_set_event_source(orch_source_t source);
void orch_set_player_expression(uint8_t player, uint16_t q15);
void orch_set_player_breath(uint8_t player, uint16_t q15);
uint16_t orch_get_player_expression(uint8_t player);
uint16_t orch_get_player_breath(uint8_t player);
void orch_set_part_pan(uint8_t part, uint16_t pan_q15);
uint16_t orch_get_part_pan(uint8_t part);
void orch_reverb_set_control(orch_reverb_param_t parameter, uint8_t value);
uint8_t orch_reverb_get_control(orch_reverb_param_t parameter);
void orch_set_instrument(uint8_t part, orch_instrument_t instrument);
int orch_set_part_envelope(uint8_t part, const orch_envelope_t *envelope);
int orch_set_part_envelope_cc(uint8_t part, uint8_t attack, uint8_t hold, uint8_t decay, uint8_t sustain, uint8_t release, uint8_t one_shot);
int orch_get_part_envelope(uint8_t part, orch_envelope_t *envelope);
void orch_reset_part_envelope(uint8_t part);
void orch_get_instrument_range(orch_instrument_t instrument, uint8_t *low_note, uint8_t *high_note);
void orch_set_master_gain(uint16_t q15);
void orch_render_q15(int32_t *stereo_interleaved, uint32_t frames);
void orch_get_stats(orch_stats_t *out);
#ifdef __cplusplus
}
#endif
#endif
