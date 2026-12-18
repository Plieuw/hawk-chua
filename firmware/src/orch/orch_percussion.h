/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_PERCUSSION_H
#define ORCH_PERCUSSION_H
#include <stdint.h>
#include "orch_event.h"
#include "orch_conductor.h"
#define ORCH_PERCUSSION_STEPS 16u
#define ORCH_PERCUSSION_HITS_PER_STEP 3u
#define ORCH_PERCUSSION_MAX_SUBDIVISIONS 4u
#define ORCH_PERCUSSION_MAX_EVENTS 24u
typedef enum {
 ORCH_PERCUSSION_ORCHESTRAL=0, ORCH_PERCUSSION_MARCH,
 ORCH_PERCUSSION_TIMPANI, ORCH_PERCUSSION_TEXTURE,
 ORCH_PERCUSSION_ROLL, ORCH_PERCUSSION_PRESET_COUNT
} orch_percussion_preset_t;
typedef struct { uint8_t pitch, velocity, offset; } orch_percussion_hit_t;
typedef struct {
 orch_percussion_hit_t hits[ORCH_PERCUSSION_STEPS][ORCH_PERCUSSION_HITS_PER_STEP];
 uint8_t part, subdivisions, gate, swing, preset;
} orch_percussion_config_t;
typedef struct {
 uint32_t next_note_id, next_event_id, generated_steps;
} orch_percussion_state_t;
void orch_percussion_config_init(orch_percussion_config_t *config,
 orch_percussion_preset_t preset, uint8_t part);
void orch_percussion_state_init(orch_percussion_state_t *state);
int orch_percussion_set_hit(orch_percussion_config_t *config,uint8_t step,
 uint8_t slot,uint8_t pitch,uint8_t velocity,uint8_t offset);
void orch_percussion_clear_hit(orch_percussion_config_t *config,uint8_t step,
 uint8_t slot);
int orch_percussion_toggle_hit(orch_percussion_config_t *config,uint8_t step,
 uint8_t slot);
/* Optional conductor-aware variant: cue shapes table velocities only. */
uint8_t orch_percussion_generate_step_cued(orch_percussion_state_t *state,
 const orch_percussion_config_t *config, uint8_t step_index,
 uint32_t frame, uint32_t tick, uint32_t step_frames, uint32_t step_ticks,
 const orch_conductor_cue_t *cue, orch_event_t *out, uint8_t capacity);
uint8_t orch_percussion_generate_step(orch_percussion_state_t *state,
 const orch_percussion_config_t *config, uint8_t step_index,
 uint32_t frame, uint32_t tick, uint32_t step_frames, uint32_t step_ticks,
 orch_event_t *out, uint8_t capacity);
#endif
