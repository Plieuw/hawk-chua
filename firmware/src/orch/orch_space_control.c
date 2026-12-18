/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_space_control.h"

static const orch_reverb_param_t s_room_params[4] = {
    ORCH_REVERB_PARAM_ROOM, ORCH_REVERB_PARAM_DECAY,
    ORCH_REVERB_PARAM_DAMPING, ORCH_REVERB_PARAM_WET
};
static const orch_reverb_param_t s_send_params[4] = {
    ORCH_REVERB_PARAM_SEND_BASS, ORCH_REVERB_PARAM_SEND_CELLO,
    ORCH_REVERB_PARAM_SEND_VIOLA, ORCH_REVERB_PARAM_SEND_VIOLIN
};

void orch_space_control_init(orch_space_control_t *c, orch_reverb_t *r)
{
    if (!c) return;
    c->reverb = r;
    c->focus = ORCH_SPACE_FOCUS_ROOM;
}

void orch_space_control_toggle_focus(orch_space_control_t *c)
{
    if (!c) return;
    c->focus = c->focus == ORCH_SPACE_FOCUS_ROOM
             ? ORCH_SPACE_FOCUS_SECTION_SENDS : ORCH_SPACE_FOCUS_ROOM;
}

orch_space_focus_t orch_space_control_get_focus(const orch_space_control_t *c)
{
    return c ? c->focus : ORCH_SPACE_FOCUS_ROOM;
}

void orch_space_control_turn(orch_space_control_t *c,
                             uint8_t encoder, int16_t delta)
{
    orch_reverb_param_t p;
    int16_t value;
    if (!c || !c->reverb || encoder >= 4u || delta == 0) return;
    p = c->focus == ORCH_SPACE_FOCUS_SECTION_SENDS
      ? s_send_params[encoder] : s_room_params[encoder];
    value = (int16_t)orch_reverb_get_parameter(c->reverb, p) + delta;
    if (value < 0) value = 0;
    if (value > 127) value = 127;
    orch_reverb_set_parameter(c->reverb, p, (uint8_t)value);
}

uint8_t orch_space_control_encoder_value(const orch_space_control_t *c,
                                         uint8_t encoder)
{
    orch_reverb_param_t p;
    if (!c || !c->reverb || encoder >= 4u) return 0u;
    p = c->focus == ORCH_SPACE_FOCUS_SECTION_SENDS
      ? s_send_params[encoder] : s_room_params[encoder];
    return orch_reverb_get_parameter(c->reverb, p);
}
