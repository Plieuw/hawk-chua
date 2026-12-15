/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ENGINE_H
#define ORCH_ENGINE_H
#include <stdint.h>
#include "orch_event.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_MAX_VOICES 8u
#define ORCH_EVENT_CAPACITY ORCH_EVENT_QUEUE_CAPACITY
typedef enum {
    ORCH_VIOLIN=0, ORCH_VIOLA, ORCH_CELLO, ORCH_CONTRABASS,
    ORCH_PICCOLO, ORCH_FLUTE, ORCH_OBOE, ORCH_CLARINET, ORCH_BASS_CLARINET,
    ORCH_BASSOON, ORCH_CONTRABASSOON,
    ORCH_TRUMPET, ORCH_FRENCH_HORN, ORCH_TROMBONE, ORCH_BASS_TROMBONE,
    ORCH_EUPHONIUM, ORCH_TUBA,
    ORCH_HARP, ORCH_PIANO, ORCH_CELESTA, ORCH_TIMPANI,
    ORCH_INSTRUMENT_COUNT
} orch_instrument_t;
typedef enum { ORCH_SOURCE_MANUAL=0, ORCH_SOURCE_ARP=1, ORCH_SOURCE_SEQ=2 } orch_source_t;
typedef struct {
    uint32_t rendered_frames;
    uint32_t note_ons;
    uint32_t note_offs;
    uint32_t arp_note_ons;
    uint32_t seq_note_ons;
    uint32_t voice_steals;
    uint32_t event_overflows;
    uint8_t active_voices;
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
void orch_set_instrument(uint8_t part, orch_instrument_t instrument);
void orch_set_master_gain(uint16_t q15);
void orch_render_q15(int32_t *stereo_interleaved, uint32_t frames);
void orch_get_stats(orch_stats_t *out);
#ifdef __cplusplus
}
#endif
#endif
