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
int orch_transport_submit_chord(orch_transport_t *transport,
 const orch_event_t *chord,uint8_t count,uint32_t frame,uint32_t tick);
#endif
