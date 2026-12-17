/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_TONNETZ_H
#define ORCH_TONNETZ_H
#include <stdint.h>
#include "orch_event.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_TONNETZ_LANES 4u
#define ORCH_TONNETZ_STEPS 32u
typedef enum {
    ORCH_TONNETZ_HOLD=0,
    ORCH_TONNETZ_P=1, /* parallel */
    ORCH_TONNETZ_L=2, /* leading-tone exchange */
    ORCH_TONNETZ_R=3  /* relative */
} orch_tonnetz_transform_t;
typedef struct {
    uint8_t transform;
    uint8_t velocity;
    uint8_t gate;       /* percent of the step, 5..100 */
} orch_tonnetz_step_t;
typedef struct {
    uint8_t root_pc;
    uint8_t minor;
    uint8_t step_count;
    uint8_t lane_mask;
    uint8_t part[ORCH_TONNETZ_LANES];
    uint8_t low[ORCH_TONNETZ_LANES];
    uint8_t high[ORCH_TONNETZ_LANES];
    orch_tonnetz_step_t steps[ORCH_TONNETZ_STEPS];
} orch_tonnetz_config_t;
typedef struct {
    uint8_t root_pc;
    uint8_t minor;
    uint8_t step_index;
    uint8_t tonnetz_distance;
    uint8_t harmonic_tension;
    uint8_t voice_movement;
    uint8_t active_lanes;
    uint16_t next_note_id;
    uint32_t next_source_event_id;
    int16_t last_pitch[ORCH_TONNETZ_LANES];
    uint8_t last_valid[ORCH_TONNETZ_LANES];
} orch_tonnetz_state_t;
void orch_tonnetz_config_init(orch_tonnetz_config_t *config);
void orch_tonnetz_init(orch_tonnetz_state_t *state, const orch_tonnetz_config_t *config);
/* One control/event-rate step. Emits one note intent per enabled lane; duration is preserved
   for the articulation layer. The caller converts tick/frame timing and serializes output. */
uint8_t orch_tonnetz_next_step(orch_tonnetz_state_t *state,
                               const orch_tonnetz_config_t *config,
                               uint32_t target_frame, uint32_t musical_tick,
                               uint32_t step_frames, uint32_t step_ticks,
                               orch_event_t *out, uint8_t capacity);
void orch_tonnetz_get_metrics(const orch_tonnetz_state_t *state,
                              uint8_t *distance, uint8_t *tension, uint8_t *movement);
#ifdef __cplusplus
}
#endif
#endif
