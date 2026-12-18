/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_UI_INPUT_H
#define ORCH_UI_INPUT_H

#include <stdint.h>
#include "orch_ui.h"

/* Semantic controls: the FM1 adapter translates its physical scan codes here.
 * This layer deliberately knows nothing about a particular button matrix. */
typedef enum {
    ORCH_UI_CONTROL_PAGE_PREVIOUS = 0,
    ORCH_UI_CONTROL_PAGE_NEXT,
    ORCH_UI_CONTROL_PART_PREVIOUS,
    ORCH_UI_CONTROL_PART_NEXT,
    ORCH_UI_CONTROL_LANE_PREVIOUS,
    ORCH_UI_CONTROL_LANE_NEXT,
    ORCH_UI_CONTROL_LANE_ASSIGN_SELECTED_PART,
    ORCH_UI_CONTROL_STEP_TOGGLE_SELECTED_LANE,
    ORCH_UI_CONTROL_SEQUENCE_TOGGLE,
    ORCH_UI_CONTROL_ARP_TOGGLE,
    ORCH_UI_CONTROL_SEQUENCE_STEP_PREVIOUS,
    ORCH_UI_CONTROL_SEQUENCE_STEP_NEXT,
    ORCH_UI_CONTROL_PERCUSSION_STEP_PREVIOUS,
    ORCH_UI_CONTROL_PERCUSSION_STEP_NEXT,
    ORCH_UI_CONTROL_PERCUSSION_SLOT_1,
    ORCH_UI_CONTROL_PERCUSSION_SLOT_2,
    ORCH_UI_CONTROL_PERCUSSION_SLOT_3,
    ORCH_UI_CONTROL_SPACE_FOCUS,
    ORCH_UI_CONTROL_ENCODER
} orch_ui_control_t;

typedef struct {
    orch_ui_control_t control;
    uint8_t encoder;
    int16_t value; /* Encoder detents; ignored by button-like controls. */
} orch_ui_control_event_t;

/* Returns 1 when the semantic event was handled, otherwise 0. */
int orch_ui_handle_control(orch_ui_t *ui,
                           const orch_ui_control_event_t *event);

#endif
