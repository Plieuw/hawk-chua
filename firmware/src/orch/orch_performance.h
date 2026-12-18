/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_PERFORMANCE_H
#define ORCH_PERFORMANCE_H

#include <stdint.h>
#include "orch_conductor.h"
#include "orch_engine.h"
#include "orch_tonnetz.h"
#include "orch_instrument_preset.h"

#define ORCH_PERFORMANCE_PLAYERS 32u

typedef struct {
    orch_conductor_config_t conductor;
    orch_conductor_state_t conductor_state;
    orch_conductor_cue_t last_cue;
    uint8_t part_section[ORCH_MAX_PARTS];
    uint8_t part_player_first[ORCH_MAX_PARTS];
    uint8_t part_player_count[ORCH_MAX_PARTS];
    uint8_t part_range_low[ORCH_MAX_PARTS];
    uint8_t part_range_high[ORCH_MAX_PARTS];
    uint8_t part_range_center[ORCH_MAX_PARTS];
    orch_part_role_t part_role[ORCH_MAX_PARTS];
    orch_family_t part_family[ORCH_MAX_PARTS];
    uint8_t player_active[ORCH_PERFORMANCE_PLAYERS];
    uint8_t player_part[ORCH_PERFORMANCE_PLAYERS];
    uint32_t player_note_id[ORCH_PERFORMANCE_PLAYERS];
    uint8_t player_cursor[ORCH_MAX_PARTS];
    uint8_t divisi_route_part[ORCH_MAX_PARTS];
    uint32_t divisi_route_phrase[ORCH_MAX_PARTS];
    uint8_t divisi_route_valid_mask;
    uint32_t rejected_player_events;
    uint8_t last_expression[ORCH_CONDUCTOR_SECTIONS];
    uint8_t last_timbre[ORCH_CONDUCTOR_SECTIONS];
    uint8_t expression_initialized;
    /* 0 (default): a note stays on the part the musician gave it while that part
     * has a free player; other parts only take the overflow (divisi). 1: the
     * conductor may also move notes to a part with a better phrase role. */
    uint8_t conductor_divisi;
} orch_performance_t;

/* Default map: parts 0-1 strings, 2-3 winds, 4-5 brass, 6-7 percussion. */
void orch_performance_init(orch_performance_t *performance);
int orch_performance_set_part_section(orch_performance_t *performance,
                                      uint8_t part, uint8_t section);
/* Invalidate phrase divisi memory after a lane/part orchestration remap. */
int orch_performance_reset_divisi_route(orch_performance_t *performance,
                                        uint8_t source_part);
int orch_performance_apply_preset(orch_performance_t *performance,
                                  uint8_t part, orch_preset_id_t preset);
int orch_performance_bind_lane_preset(orch_performance_t *performance,
                                      orch_tonnetz_config_t *tonnetz,
                                      uint8_t lane, uint8_t part,
                                      orch_preset_id_t preset);
int orch_performance_set_part_register(orch_performance_t *performance,
                                       uint8_t part, uint8_t low,
                                       uint8_t high, uint8_t center,
                                       orch_part_role_t role);
int orch_performance_set_part_players(orch_performance_t *performance,
                                      uint8_t part, uint8_t first_player,
                                      uint8_t player_count);
int orch_performance_assign_player_event(orch_performance_t *performance,
                                         orch_event_t *event);
void orch_performance_update(orch_performance_t *performance,
                             orch_engine_t *engine, uint32_t musical_tick,
                             orch_conductor_cue_t *cue);
/* Call once per newly-created event. Family articulation is event-rate only. */
int orch_performance_prepare_event(const orch_performance_t *performance,
                                   const orch_conductor_cue_t *cue,
                                   orch_event_t *event);

#endif
