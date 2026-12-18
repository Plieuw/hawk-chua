/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_UI_H
#define ORCH_UI_H
#include <stdint.h>
#include "orch_engine.h"
#include "orch_instrument_preset.h"
#include "orch_performance.h"
#include "orch_tonnetz.h"
#include "orch_arp_pattern.h"
#include "orch_arp.h"
#include "orch_space_control.h"
#include "orch_transport.h"
#define ORCH_UI_PAGE_COUNT 8u
#define ORCH_UI_ENCODERS 4u
#define ORCH_UI_LED_COUNT 16u
typedef enum {
 ORCH_UI_HOME=0, ORCH_UI_PART, ORCH_UI_ENVELOPE, ORCH_UI_PERFORMANCE,
 ORCH_UI_SEQUENCE, ORCH_UI_ARP, ORCH_UI_SPACE, ORCH_UI_PERCUSSION
} orch_ui_page_t;
typedef struct {
 orch_ui_page_t page;
 uint8_t selected_part, selected_lane, selected_step, selected_percussion_step;
 uint8_t preset[ORCH_MAX_PARTS];
 uint8_t pending_preset[ORCH_MAX_PARTS];
 uint8_t pending_preset_mask;
 orch_engine_t *engine;
 orch_performance_t *performance;
 orch_tonnetz_config_t *tonnetz;
 orch_tonnetz_state_t *tonnetz_state;
 orch_arp_pattern_config_t *arp_pattern;
 orch_arp_config_t *ornaments;
 orch_space_control_t *space;
 orch_transport_t *transport;
 orch_percussion_config_t *percussion;
 orch_percussion_state_t *percussion_state;
 uint8_t *sequence_running, *arp_running;
} orch_ui_t;
typedef struct {
 orch_ui_page_t page;
 uint8_t selected_part, selected_lane, selected_step, selected_lane_part;
 uint8_t lane_part[ORCH_TONNETZ_LANES];
 uint8_t active_voices, voice_steals, rejected_notes;
 uint8_t preset, family, pan, section, expression, excitation;
 uint8_t preset_pending, pending_preset;
 uint8_t sequence_running, arp_running;
 uint8_t root_pc, minor, step_count, step_transform, step_velocity, step_gate, step_lane_mask;
 uint8_t arp_mode, arp_gate, arp_octaves, ornament_mask, ornament_probability;
 uint16_t arp_step_ticks;
 uint8_t percussion_preset, percussion_subdivisions, percussion_gate;
 uint8_t percussion_swing, percussion_part, percussion_step_hits, percussion_selected_step;
 uint16_t percussion_active_steps;
 orch_adsr_t adsr;
 uint8_t room, decay, damping, wet, room_focus;
 uint8_t available_encoders;
 uint8_t range_low, range_high, phrase_depth, base_dynamics;
 uint8_t section_expression;
 uint8_t conductor_beat_phase, conductor_phrase_phase, conductor_dynamics;
 uint8_t conductor_timbre;
 uint8_t conductor_downbeat, conductor_beat_pulse;
 uint8_t room_send[ORCH_REVERB_SECTIONS];
 uint8_t part_preset[ORCH_MAX_PARTS];
 uint8_t part_voices[ORCH_MAX_PARTS];
} orch_ui_snapshot_t;
void orch_ui_init(orch_ui_t *ui, orch_engine_t *engine,
 orch_performance_t *performance, orch_tonnetz_config_t *tonnetz,
 orch_tonnetz_state_t *tonnetz_state, orch_arp_pattern_config_t *arp_pattern,
 orch_arp_config_t *ornaments, orch_space_control_t *space,
 uint8_t *sequence_running, uint8_t *arp_running);
void orch_ui_bind_transport(orch_ui_t *ui, orch_transport_t *transport);
void orch_ui_bind_percussion(orch_ui_t *ui, orch_percussion_config_t *config,
 orch_percussion_state_t *state);
void orch_ui_set_sequence_running(orch_ui_t *ui, uint8_t running);
void orch_ui_set_arp_running(orch_ui_t *ui, uint8_t running);
void orch_ui_toggle_sequence(orch_ui_t *ui);
void orch_ui_toggle_arp(orch_ui_t *ui);
int orch_ui_set_page(orch_ui_t *ui, orch_ui_page_t page);
void orch_ui_page_button(orch_ui_t *ui, orch_ui_page_t page);
void orch_ui_select_step(orch_ui_t *ui, uint8_t step);
int orch_ui_toggle_step_lane(orch_ui_t *ui);
int orch_ui_toggle_step_lane(orch_ui_t *ui);
void orch_ui_select_percussion_step(orch_ui_t *ui,uint8_t step);
int orch_ui_set_percussion_hit(orch_ui_t *ui,uint8_t slot,uint8_t pitch,
 uint8_t velocity,uint8_t offset);
void orch_ui_clear_percussion_hit(orch_ui_t *ui,uint8_t slot);
int orch_ui_toggle_percussion_hit(orch_ui_t *ui,uint8_t slot);
void orch_ui_toggle_space_focus(orch_ui_t *ui);
uint8_t orch_ui_service_pending_presets(orch_ui_t *ui);
int orch_ui_read(const orch_ui_t *ui, orch_ui_snapshot_t *snapshot);
int orch_ui_adjust_encoder(orch_ui_t *ui, uint8_t encoder, int16_t detents);
typedef struct {
 void *context;
 void (*fill_rect)(void *context,uint16_t x,uint16_t y,uint16_t width,uint16_t height,uint16_t color);
 void (*line)(void *context,uint16_t x1,uint16_t y1,uint16_t x2,uint16_t y2,uint16_t color);
 void (*text)(void *context,uint16_t x,uint16_t y,const char *text,uint16_t color);
} orch_ui_display_t;
void orch_ui_render(const orch_ui_snapshot_t *snapshot,
 const orch_ui_display_t *display);
/* Logical 16-step LED surface, each output is a 7-bit intensity (0..127).
 * The FM1 adapter maps logical indices to its physical LED/key matrix. */
void orch_ui_build_led_frame(const orch_ui_snapshot_t *snapshot,
                             uint8_t leds[ORCH_UI_LED_COUNT]);
typedef struct {
 orch_ui_display_t display;
 void *led_context;
 void (*write_leds)(void *context,const uint8_t *values,uint8_t count);
} orch_ui_output_t;
/* Read once, then present the same snapshot to LCD and LEDs. Main loop only. */
int orch_ui_present(orch_ui_t *ui,const orch_ui_output_t *output);
#endif
