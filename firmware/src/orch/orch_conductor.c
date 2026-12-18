/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_conductor.h"
#include "orch_string.h"

static uint8_t clamp7(uint16_t value)
{
    return (uint8_t)(value > 127u ? 127u : value);
}

void orch_conductor_config_init(orch_conductor_config_t *c)
{
    uint8_t i;
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->ticks_per_quarter = 96u;
    c->beats_per_bar = 4u;
    c->phrase_beats = 16u;
    c->base_dynamics = 96u;
    c->phrase_depth = 20u;
    for (i = 0u; i < ORCH_CONDUCTOR_SECTIONS; ++i)
        c->section_expression[i] = 127u;
}

void orch_conductor_init(orch_conductor_state_t *s)
{
    if (s) memset(s, 0, sizeof(*s));
}

/* A symmetric, deterministic phrase arc: quiet at phrase edges, full at centre. */
static uint8_t phrase_arc(uint8_t phase)
{
    uint16_t x = phase <= 64u ? phase : (uint16_t)(127u - phase);
    return (uint8_t)((x * 127u) / 64u);
}

void orch_conductor_update(orch_conductor_state_t *s,
                           const orch_conductor_config_t *c,
                           uint32_t tick,
                           orch_conductor_cue_t *cue)
{
    uint32_t beat, phrase_ticks, phrase_pos;
    uint8_t arc, i, beats_per_bar, phrase_beats;
    uint16_t tpq;
    uint16_t dynamics;

    if (!s || !c || !cue) return;
    memset(cue, 0, sizeof(*cue));
    tpq = c->ticks_per_quarter ? c->ticks_per_quarter : 96u;
    beats_per_bar = c->beats_per_bar ? c->beats_per_bar : 4u;
    phrase_beats = c->phrase_beats ? c->phrase_beats : beats_per_bar;
    beat = tick / tpq;
    phrase_ticks = (uint32_t)tpq * phrase_beats;
    phrase_pos = tick % phrase_ticks;

    cue->musical_tick = tick;
    cue->beat_index = beat;
    cue->bar_index = beat / beats_per_bar;
    cue->beat_phase = (uint8_t)(((tick % tpq) * 127u) / tpq);
    cue->phrase_phase = (uint8_t)((phrase_pos * 127u) / phrase_ticks);
    cue->downbeat = (uint8_t)((beat % beats_per_bar == 0u) &&
                              ((tick % tpq) == 0u));
    cue->beat_pulse = (uint8_t)((tick % tpq) == 0u &&
                                (!s->initialized || beat != s->last_beat));
    arc = phrase_arc(cue->phrase_phase);
    dynamics = (uint16_t)c->base_dynamics;
    dynamics += ((uint16_t)c->phrase_depth * arc) / 127u;
    cue->dynamics = clamp7(dynamics);
    /* A restrained brightness arc follows the phrase without changing notes. */
    cue->timbre = (uint8_t)(48u + ((uint16_t)arc * 48u) / 127u);
    /* Phrase dynamics shape continuous section expression (CC11), not attack velocity. */
    for (i = 0u; i < ORCH_CONDUCTOR_SECTIONS; ++i)
        cue->expression[i] = clamp7(
            ((uint16_t)c->section_expression[i] * cue->dynamics) / 127u);

    s->last_tick = tick;
    s->last_beat = beat;
    s->initialized = 1u;
}

void orch_conductor_apply_event(const orch_conductor_cue_t *cue,
                                orch_event_t *event)
{
    /* Keep MIDI velocity as attack intent. Phrase shaping is continuous CC11. */
    (void)cue;
    (void)event;
}
