/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_TRANSPORT_H
#define ORCH_TRANSPORT_H
#include <stdint.h>
#include "orch_tonnetz.h"
#include "orch_arp_pattern.h"
#include "orch_percussion.h"
#include "orch_scheduler.h"
#include "orch_conductor.h"

/* Portable musical-clock bridge. SEQ, melodic ARP and percussion remain
 * distinct generators but share one atomic scheduler batch per SEQ step. */
typedef struct {
 orch_tonnetz_config_t *tonnetz_config;
 orch_tonnetz_state_t *tonnetz_state;
 orch_arp_pattern_config_t *arp_config;
 orch_arp_pattern_state_t *arp_state;
 orch_percussion_config_t *percussion_config;
 orch_percussion_state_t *percussion_state;
 orch_scheduler_t *scheduler;
 orch_conductor_cue_t conductor_cue;
 uint8_t conductor_cue_valid;
 uint8_t part_preset[8];
 uint8_t part_preset_mask;
 uint8_t sequence_running, arp_running, arp_steps_per_chord;
 uint32_t sequence_steps, arp_chords, percussion_steps, rejected_batches;
 /* One musical clock (orch_transport_advance): SEQ = harmony, held by the
  * lane parts for a chord length; ARP = a figuration of the current harmony
  * on its own part; percussion = a 16-step sixteenth-note grid. */
 uint32_t clock_tick;          /* next tick to play, 96 per quarter */
 uint32_t clock_frame_q8;      /* its frame, Q8 */
 uint16_t chord_ticks;         /* SEQ chord length (192: a half note) */
 uint8_t arp_part;             /* the ARP's own part */
 uint8_t harmony_count;        /* the current harmony: last SEQ chord, or held chord */
 uint8_t harmony_pitch[ORCH_TONNETZ_LANES];
 uint8_t live_count, live_pitch[ORCH_TONNETZ_LANES];
 uint8_t cue_pending, cue_root, cue_minor;
 uint32_t arp_notes;
} orch_transport_t;

void orch_transport_init(orch_transport_t *transport,
 orch_tonnetz_config_t *tonnetz_config, orch_tonnetz_state_t *tonnetz_state,
 orch_arp_pattern_config_t *arp_config, orch_arp_pattern_state_t *arp_state,
 orch_scheduler_t *scheduler);
void orch_transport_set_conductor_cue(orch_transport_t *transport,
 const orch_conductor_cue_t *cue);
/* Bind immutable phrase/articulation metadata to one destination part. */
int orch_transport_set_part_preset(orch_transport_t *transport,
 uint8_t part,uint8_t preset_id);
void orch_transport_bind_percussion(orch_transport_t *transport,
 orch_percussion_config_t *config, orch_percussion_state_t *state);
void orch_transport_set_sequence_running(orch_transport_t *transport,uint8_t running);
void orch_transport_set_arp_running(orch_transport_t *transport,uint8_t running);
void orch_transport_set_arp_steps_per_chord(orch_transport_t *transport,uint8_t steps);
int orch_transport_sequence_step(orch_transport_t *transport,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks);
/* The clock layer. Call once per audio block from the platform: every SEQ chord,
 * ARP note and percussion step whose tick falls before frame + frames is
 * generated and enqueued (sample-exact target frames). frames_per_tick_q8 is
 * the tempo: FS * 60 * 256 / (bpm * 96). Returns the events enqueued. */
uint16_t orch_transport_advance(orch_transport_t *transport, uint32_t frame,
 uint32_t frames, uint32_t frames_per_tick_q8);
/* Restart the clock at frame (bar 1, beat 1; harmony and ARP cursor kept). */
void orch_transport_clock_reset(orch_transport_t *transport, uint32_t frame);
void orch_transport_set_chord_ticks(orch_transport_t *transport, uint16_t ticks);
int orch_transport_set_arp_part(orch_transport_t *transport, uint8_t part);
/* The chord held on the keys (up to four pitches): the ARP's harmony when the
 * SEQ is stopped. count 0 clears it. */
void orch_transport_set_live_chord(orch_transport_t *transport,
 const uint8_t *pitches, uint8_t count);
/* Re-root the Tonnetz path: the next SEQ chord is root/minor itself (held for
 * that step), the path continues from it. */
void orch_transport_cue_harmony(orch_transport_t *transport, uint8_t root_pc,
 uint8_t minor);
int orch_transport_submit_chord(orch_transport_t *transport,
 const orch_event_t *chord,uint8_t count,uint32_t frame,uint32_t tick);
#endif
