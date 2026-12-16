/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_SEQUENCE_H
#define ORCH_SEQUENCE_H
#include <stdint.h>
#include "orch_tonnetz.h"
#include "orch_arp.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_SEQUENCE_MAX_BATCH (ORCH_TONNETZ_LANES * ORCH_ARP_MAX_EVENTS)
typedef enum {
    ORCH_PATTERN_UP=0, ORCH_PATTERN_DOWN, ORCH_PATTERN_UP_DOWN,
    ORCH_PATTERN_DOWN_UP, ORCH_PATTERN_ROTATE
} orch_pattern_direction_t;
typedef struct {
    orch_tonnetz_config_t tonnetz;
    orch_arp_config_t arp;
    uint8_t family[ORCH_TONNETZ_LANES];
    uint8_t step_ticks;
    uint8_t pattern_enabled;
    uint8_t pattern_direction;
    uint8_t pattern_rate;   /* notes per Tonnetz step: 1..4 */
    uint8_t pattern_gate;   /* percent of each subdivision: 5..100 */
    uint8_t pattern_octaves;/* 1..2 */
} orch_sequence_config_t;
typedef struct {
    uint32_t steps;
    uint32_t generated_intents;
    uint32_t queued_events;
    uint32_t rejected_events;
} orch_sequence_stats_t;
void orch_sequence_config_init(orch_sequence_config_t *config);
void orch_sequence_init(void);
void orch_sequence_configure(const orch_sequence_config_t *config);
void orch_sequence_reset(void);
void orch_sequence_set_chord(uint8_t root_pc, uint8_t minor);
void orch_sequence_set_arp_enabled(uint8_t enabled);
void orch_sequence_set_part_family(uint8_t part, uint8_t family);
void orch_sequence_set_part_range(uint8_t part, uint8_t low_note, uint8_t high_note);
/* Live, bounded controls: these do not reset Tonnetz voice-leading or event IDs. */
int orch_sequence_get_config(orch_sequence_config_t *config);
int orch_sequence_set_step(uint8_t step, uint8_t transform, uint8_t velocity, uint8_t gate);
void orch_sequence_set_step_count(uint8_t count);
void orch_sequence_set_lane_mask(uint8_t mask);
void orch_sequence_set_arp_performance(uint8_t probability, uint8_t density,
                                       uint8_t staccato_gate, uint8_t spiccato_gate);
void orch_sequence_set_pattern(uint8_t enabled, uint8_t direction,
                               uint8_t rate, uint8_t gate, uint8_t octaves);
uint8_t orch_sequence_get_step_ticks(void);
uint8_t orch_sequence_get_step_count(void);
/* Call at Tonnetz step boundaries from the serialized control/event scheduler, never per sample. */
uint8_t orch_sequence_step(uint32_t target_frame, uint32_t musical_tick,
                           uint32_t step_frames, uint32_t step_ticks);
void orch_sequence_get_metrics(uint8_t *distance, uint8_t *tension, uint8_t *movement);
void orch_sequence_get_stats(orch_sequence_stats_t *stats);
#ifdef __cplusplus
}
#endif
#endif
