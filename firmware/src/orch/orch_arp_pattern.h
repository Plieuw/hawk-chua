/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ARP_PATTERN_H
#define ORCH_ARP_PATTERN_H
#include "orch_event.h"
#define ORCH_ARP_PATTERN_MAX_STEPS 16u
typedef enum {
 ORCH_ARP_PATTERN_AS_PLAYED=0, ORCH_ARP_PATTERN_UP, ORCH_ARP_PATTERN_DOWN,
 ORCH_ARP_PATTERN_UP_DOWN, ORCH_ARP_PATTERN_ROTATE,
 ORCH_ARP_PATTERN_STRINGS, ORCH_ARP_PATTERN_WOODWINDS,
 ORCH_ARP_PATTERN_BRASS
} orch_arp_pattern_mode_t;
typedef struct {
 uint8_t mode, gate, octave_span;
 uint16_t step_frames, step_ticks;
} orch_arp_pattern_config_t;
typedef struct {
 uint8_t cursor, direction;
 uint32_t next_note_id, next_event_id;
} orch_arp_pattern_state_t;
void orch_arp_pattern_config_init(orch_arp_pattern_config_t *config);
void orch_arp_pattern_init(orch_arp_pattern_state_t *state);
uint8_t orch_arp_pattern_generate(orch_arp_pattern_state_t *state,
 const orch_arp_pattern_config_t *config,const orch_event_t *chord,uint8_t chord_count,
 uint32_t start_frame,uint32_t start_tick,uint8_t steps,
 orch_event_t *out,uint8_t capacity);
#endif
