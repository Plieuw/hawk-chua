/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_SPACE_CONTROL_H
#define ORCH_SPACE_CONTROL_H

#include <stdint.h>
#include "orch_reverb.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ORCH_SPACE_FOCUS_ROOM = 0,
    ORCH_SPACE_FOCUS_SECTION_SENDS = 1
} orch_space_focus_t;

typedef struct {
    orch_reverb_t *reverb;
    orch_space_focus_t focus;
} orch_space_control_t;

/* Main-loop UI adapter. It owns no DSP memory and never clears the room. */
void orch_space_control_init(orch_space_control_t *control,
                             orch_reverb_t *reverb);
void orch_space_control_toggle_focus(orch_space_control_t *control);
orch_space_focus_t orch_space_control_get_focus(
    const orch_space_control_t *control);
/* Encoder index 0..3. Delta is a signed increment; values clamp to 0..127. */
void orch_space_control_turn(orch_space_control_t *control,
                             uint8_t encoder, int16_t delta);
uint8_t orch_space_control_encoder_value(
    const orch_space_control_t *control, uint8_t encoder);

#ifdef __cplusplus
}
#endif
#endif
