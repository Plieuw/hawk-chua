/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_ui.h"
#include "orch_string.h"

static uint8_t scale_u16(uint16_t value, uint16_t maximum)
{
    if (!maximum) return 0u;
    if (value >= maximum) return 127u;
    return (uint8_t)(((uint32_t)value * 127u) / maximum);
}

void orch_ui_build_led_frame(const orch_ui_snapshot_t *s,
                             uint8_t leds[ORCH_UI_LED_COUNT])
{
    uint8_t i;
    if (!leds) return;
    memset(leds, 0, ORCH_UI_LED_COUNT);
    if (!s) return;

    switch (s->page) {
    case ORCH_UI_HOME:
        /* ORCH owns eight parts; give every part its own LED position.
         * The last eight positions remain available for pool diagnostics. */
        for (i = 0u; i < ORCH_MAX_PARTS && i < ORCH_UI_LED_COUNT; ++i)
            leds[i] = (i == s->selected_part) ? 127u : 28u;
        leds[8] = scale_u16(s->active_voices, ORCH_MAX_VOICES);
        leds[9] = scale_u16(s->voice_steals, 16u);
        break;
    case ORCH_UI_PART: {
        uint8_t low = (uint8_t)(((uint16_t)s->range_low * 15u) / 128u);
        uint8_t high = (uint8_t)(((uint16_t)s->range_high * 15u) / 128u);
        for (i = low; i <= high && i < ORCH_UI_LED_COUNT; ++i)
            leds[i] = 48u;
        if (low < ORCH_UI_LED_COUNT) leds[low] = 127u;
        if (high < ORCH_UI_LED_COUNT) leds[high] = 96u;
        break;
    }
    case ORCH_UI_ENVELOPE:
        leds[0] = scale_u16(s->adsr.attack_ms, 2000u);
        leds[1] = scale_u16(s->adsr.decay_ms, 4000u);
        leds[2] = s->adsr.sustain;
        leds[3] = scale_u16(s->adsr.release_ms, 5000u);
        break;
    case ORCH_UI_PERFORMANCE:
        leds[0] = s->expression;
        leds[1] = s->excitation;
        leds[2] = s->phrase_depth;
        leds[3] = s->base_dynamics;
        leds[4] = s->conductor_phrase_phase;
        leds[5] = s->conductor_beat_phase;
        leds[6] = s->conductor_dynamics;
        leds[7] = s->conductor_beat_pulse ? 127u : 12u;
        leds[8] = s->conductor_timbre;
        break;
    case ORCH_UI_SEQUENCE:
        for (i = 0u; i < s->step_count && i < ORCH_UI_LED_COUNT; ++i)
            leds[i] = 36u;
        if (s->step_count && s->selected_step < ORCH_UI_LED_COUNT)
            leds[s->selected_step] = 127u;
        break;
    case ORCH_UI_ARP:
        if (s->arp_mode < 5u) leds[s->arp_mode] = 127u;
        if (s->arp_octaves < 4u) leds[5u + s->arp_octaves] = 127u;
        leds[9] = scale_u16(s->arp_step_ticks, 96u);
        leds[10] = s->arp_gate;
        leds[11] = s->arp_running ? 127u : 20u;
        leds[12] = s->sequence_running ? 127u : 20u;
        break;
    case ORCH_UI_SPACE:
        for (i = 0u; i < 4u; ++i) leds[i] = s->room_focus ? s->room_send[i] : s->wet;
        leds[4] = s->room;
        leds[5] = s->decay;
        leds[6] = s->damping;
        break;
    case ORCH_UI_PERCUSSION:
        for (i = 0u; i < ORCH_PERCUSSION_STEPS; ++i) {
            if (s->percussion_active_steps & (uint16_t)(1u << i))
                leds[i] = 64u;
        }
        if (s->percussion_selected_step < ORCH_UI_LED_COUNT)
            leds[s->percussion_selected_step] = 127u;
        break;
    default:
        break;
    }
}
