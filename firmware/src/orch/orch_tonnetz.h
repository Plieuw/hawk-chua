/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_TONNETZ_H
#define ORCH_TONNETZ_H
#include "orch_event.h"
#include "orch_conductor.h"
typedef enum { ORCH_ROLE_UPPER_MELODY=0, ORCH_ROLE_INNER_HARMONY, ORCH_ROLE_COUNTERLINE, ORCH_ROLE_LOW_FOUNDATION, ORCH_ROLE_BREATHING_LINE, ORCH_ROLE_BRASS_SUPPORT, ORCH_ROLE_PERCUSSIVE_ACCENT } orch_part_role_t;
#define ORCH_TONNETZ_LANES 4u
#define ORCH_TONNETZ_MAX_STEPS 32u
typedef enum { ORCH_TONNETZ_HOLD=0, ORCH_TONNETZ_P, ORCH_TONNETZ_L, ORCH_TONNETZ_R } orch_tonnetz_transform_t;
typedef struct { uint8_t transform, velocity, gate, lane_mask; } orch_tonnetz_step_t;
typedef struct {
 uint8_t root_pc, minor, step_count, lane_mask;
 uint8_t lane_low[ORCH_TONNETZ_LANES];
 uint8_t lane_high[ORCH_TONNETZ_LANES];
 uint8_t lane_center[ORCH_TONNETZ_LANES];
 uint8_t lane_part[ORCH_TONNETZ_LANES]; /* destination orchestra part, 0..7 */
 orch_part_role_t lane_role[ORCH_TONNETZ_LANES];
 orch_tonnetz_step_t steps[ORCH_TONNETZ_MAX_STEPS];
} orch_tonnetz_config_t;
typedef struct {
 uint8_t root_pc, minor, step_index;
 uint32_t next_note_id, next_event_id;
 uint8_t last_degree, transition_count, metric_motion;
 uint8_t previous_pitch[ORCH_TONNETZ_LANES], has_voicing, voiced_lane_mask;
} orch_tonnetz_state_t;
void orch_tonnetz_config_init(orch_tonnetz_config_t *config);
void orch_tonnetz_init(orch_tonnetz_state_t *state, const orch_tonnetz_config_t *config);
/* Invalidate one lane's continuity when its instrument/register is replaced. */
int orch_tonnetz_reset_lane_history(orch_tonnetz_state_t *state, uint8_t lane);
/* Set a preset-specific MIDI register for one orchestral lane. */
int orch_tonnetz_set_lane_range(orch_tonnetz_config_t *config, uint8_t lane,
                                uint8_t low, uint8_t high, uint8_t center);
int orch_tonnetz_set_lane_role(orch_tonnetz_config_t *config, uint8_t lane, orch_part_role_t role);
/* Several lanes may target one part; that part's player pool provides divisi. */
int orch_tonnetz_set_lane_part(orch_tonnetz_config_t *config, uint8_t lane, uint8_t part);
uint8_t orch_tonnetz_next_step_cued(orch_tonnetz_state_t *state,
 const orch_tonnetz_config_t *config,const orch_conductor_cue_t *cue,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 orch_event_t *out,uint8_t capacity);
/* Compatibility entry point without conductor colour preferences. */
uint8_t orch_tonnetz_next_step(orch_tonnetz_state_t *state,const orch_tonnetz_config_t *config,
 uint32_t frame,uint32_t tick,uint32_t step_frames,uint32_t step_ticks,
 orch_event_t *out,uint8_t capacity);
void orch_tonnetz_get_metrics(const orch_tonnetz_state_t *state,uint8_t *degree,uint8_t *transitions,uint8_t *motion);
#endif
