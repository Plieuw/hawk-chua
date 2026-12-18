/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_CONDUCTOR_H
#define ORCH_CONDUCTOR_H
#include <stdint.h>
#include "orch_event.h"

#define ORCH_CONDUCTOR_SECTIONS 4u

typedef struct {
    uint16_t ticks_per_quarter;
    uint8_t beats_per_bar;
    uint8_t phrase_beats;
    uint8_t base_dynamics;       /* 0..127 */
    uint8_t phrase_depth;        /* 0..127 */
    uint8_t section_expression[ORCH_CONDUCTOR_SECTIONS]; /* CC11, 0..127 */
} orch_conductor_config_t;

typedef struct {
    uint32_t musical_tick;
    uint32_t beat_index;
    uint32_t bar_index;
    uint8_t beat_phase;          /* 0..127 */
    uint8_t phrase_phase;        /* 0..127 */
    uint8_t dynamics;            /* phrase-shaped velocity scale, 0..127 */
    uint8_t timbre;              /* phrase brightness target, CC74 0..127 */
    uint8_t expression[ORCH_CONDUCTOR_SECTIONS];
    uint8_t downbeat;
    uint8_t beat_pulse;
} orch_conductor_cue_t;

typedef struct {
    uint32_t last_tick;
    uint32_t last_beat;
    uint8_t initialized;
} orch_conductor_state_t;

void orch_conductor_config_init(orch_conductor_config_t *config);
void orch_conductor_init(orch_conductor_state_t *state);
void orch_conductor_update(orch_conductor_state_t *state,
                           const orch_conductor_config_t *config,
                           uint32_t musical_tick,
                           orch_conductor_cue_t *cue);
void orch_conductor_apply_event(const orch_conductor_cue_t *cue,
                                orch_event_t *event);
#endif
