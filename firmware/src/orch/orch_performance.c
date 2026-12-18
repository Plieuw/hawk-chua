/* SPDX-License-Identifier: GPL-3.0-only */
#include "orch_performance.h"
#include "orch_string.h"

static uint32_t scale_percent(uint32_t value, uint8_t percent)
{
    return (value / 100u) * percent + ((value % 100u) * percent) / 100u;
}

void orch_performance_init(orch_performance_t *p)
{
    uint8_t i;
    if (!p) return;
    memset(p, 0, sizeof(*p));
    orch_conductor_config_init(&p->conductor);
    orch_conductor_init(&p->conductor_state);
    for (i = 0u; i < ORCH_MAX_PARTS; ++i) {
        p->part_section[i] = (uint8_t)(i / 2u);
        p->part_player_first[i] = (uint8_t)(i * 4u);
        p->part_player_count[i] = 4u;
        p->part_range_low[i] = 0u;
        p->part_range_high[i] = 127u;
        p->part_range_center[i] = 60u;
        p->part_role[i] = ORCH_ROLE_INNER_HARMONY;
        p->part_family[i] = ORCH_FAMILY_STRINGS;
    }
}

int orch_performance_set_part_section(orch_performance_t *p,
                                      uint8_t part, uint8_t section)
{
    if (!p || part >= ORCH_MAX_PARTS || section >= ORCH_CONDUCTOR_SECTIONS)
        return 0;
    p->part_section[part] = section;
    return 1;
}

int orch_performance_reset_divisi_route(orch_performance_t *p,
                                        uint8_t source_part)
{
    if (!p || source_part >= ORCH_MAX_PARTS) return 0;
    p->divisi_route_valid_mask = (uint8_t)(p->divisi_route_valid_mask &
        (uint8_t)~(uint8_t)(1u << source_part));
    p->divisi_route_part[source_part] = source_part;
    p->divisi_route_phrase[source_part] = 0u;
    return 1;
}

static void reset_routes_involving_part(orch_performance_t *p,
                                          uint8_t part)
{
    uint8_t source;
    if (!p || part >= ORCH_MAX_PARTS) return;
    for (source = 0u; source < ORCH_MAX_PARTS; ++source) {
        if (source == part ||
            ((p->divisi_route_valid_mask & (uint8_t)(1u << source)) &&
             p->divisi_route_part[source] == part))
            (void)orch_performance_reset_divisi_route(p, source);
    }
}

int orch_performance_set_part_register(orch_performance_t *p,
                                       uint8_t part, uint8_t low,
                                       uint8_t high, uint8_t center,
                                       orch_part_role_t role)
{
    if (!p || part >= ORCH_MAX_PARTS || low > high ||
        center < low || center > high || high > 127u ||
        (unsigned)role > (unsigned)ORCH_ROLE_PERCUSSIVE_ACCENT)
        return 0;
    if (p->part_range_low[part] != low ||
        p->part_range_high[part] != high ||
        p->part_range_center[part] != center ||
        p->part_role[part] != role)
        reset_routes_involving_part(p, part);
    p->part_range_low[part] = low;
    p->part_range_high[part] = high;
    p->part_range_center[part] = center;
    p->part_role[part] = role;
    return 1;
}

int orch_performance_apply_preset(orch_performance_t *p,
                                  uint8_t part, orch_preset_id_t id)
{
    const orch_instrument_preset_t *preset = orch_preset_get(id);
    if (!p || !preset || part >= ORCH_MAX_PARTS) return 0;
    if (!orch_performance_set_part_register(p, part, preset->range_low,
            preset->range_high, preset->range_center, preset->role)) return 0;
    p->part_family[part] = preset->family;
    return 1;
}

int orch_performance_bind_lane_preset(orch_performance_t *p,
                                      orch_tonnetz_config_t *tonnetz,
                                      uint8_t lane, uint8_t part,
                                      orch_preset_id_t id)
{
    const orch_instrument_preset_t *preset = orch_preset_get(id);
    if (!p || !tonnetz || !preset || lane >= ORCH_TONNETZ_LANES ||
        part >= ORCH_MAX_PARTS || preset->range_low > preset->range_high ||
        preset->range_high > 127u ||
        preset->range_center < preset->range_low ||
        preset->range_center > preset->range_high)
        return 0;
    if (!orch_tonnetz_set_lane_range(tonnetz, lane, preset->range_low,
                                     preset->range_high, preset->range_center))
        return 0;
    if (!orch_tonnetz_set_lane_role(tonnetz, lane, preset->role))
        return 0;
    if (!orch_tonnetz_set_lane_part(tonnetz, lane, part))
        return 0;
    if (!orch_performance_apply_preset(p, part, id)) return 0;
    (void)orch_performance_reset_divisi_route(p, part);
    return 1;
}

int orch_performance_set_part_players(orch_performance_t *p, uint8_t part,
                                      uint8_t first, uint8_t count)
{
    uint8_t i;
    uint16_t player, end = (uint16_t)first + count;
    if (!p || part >= ORCH_MAX_PARTS || !count ||
        end > ORCH_PERFORMANCE_PLAYERS) return 0;
    for (i = 0u; i < ORCH_MAX_PARTS; ++i) {
        uint16_t other_first, other_end;
        if (i == part) continue;
        other_first = p->part_player_first[i];
        other_end = other_first + p->part_player_count[i];
        if ((uint16_t)first < other_end && end > other_first) return 0;
    }
    for (player = first; player < end; ++player)
        if (p->player_active[player]) return 0;
    if (p->part_player_first[part] != first ||
        p->part_player_count[part] != count)
        reset_routes_involving_part(p, part);
    p->part_player_first[part] = first;
    p->part_player_count[part] = count;
    p->player_cursor[part] = 0u;
    return 1;
}

/* A small role cost lets the conductor bias available divisi seats without
 * rewriting the requested part, pitches, harmony or event timing. */
static uint16_t conductor_role_cost(const orch_performance_t *p,
                                    orch_part_role_t role)
{
    uint8_t phase;
    if (!p->expression_initialized) return 0u;
    phase = p->last_cue.phrase_phase;
    if (p->last_cue.downbeat) {
        switch (role) {
        case ORCH_ROLE_LOW_FOUNDATION: return 0u;
        case ORCH_ROLE_BRASS_SUPPORT: return 40u;
        case ORCH_ROLE_INNER_HARMONY: return 160u;
        case ORCH_ROLE_COUNTERLINE: return 180u;
        case ORCH_ROLE_BREATHING_LINE: return 200u;
        case ORCH_ROLE_UPPER_MELODY: return 220u;
        default: return 232u;
        }
    }
    if (phase < 20u || phase >= 108u) {
        switch (role) {
        case ORCH_ROLE_LOW_FOUNDATION: return 0u;
        case ORCH_ROLE_INNER_HARMONY: return 160u;
        case ORCH_ROLE_COUNTERLINE: return 176u;
        case ORCH_ROLE_BRASS_SUPPORT: return 184u;
        case ORCH_ROLE_BREATHING_LINE: return 192u;
        case ORCH_ROLE_UPPER_MELODY: return 208u;
        default: return 224u;
        }
    }
    switch (role) {
    case ORCH_ROLE_UPPER_MELODY: return 0u;
    case ORCH_ROLE_BREATHING_LINE: return 40u;
    case ORCH_ROLE_BRASS_SUPPORT: return 80u;
    case ORCH_ROLE_COUNTERLINE: return 120u;
    case ORCH_ROLE_INNER_HARMONY: return 160u;
    case ORCH_ROLE_LOW_FOUNDATION: return 192u;
    default: return 208u;
    }
}

#define ORCH_DIVISI_ROUTE_BONUS 256u
#define ORCH_DIVISI_TRANSITION_BONUS 32u

static uint32_t current_phrase_index(const orch_performance_t *p)
{
    uint32_t phrase_ticks;
    if (!p->expression_initialized) return 0u;
    phrase_ticks = (uint32_t)p->conductor.ticks_per_quarter *
                   (uint32_t)p->conductor.phrase_beats;
    if (!phrase_ticks) return 0u;
    return p->last_cue.musical_tick / phrase_ticks;
}

int orch_performance_assign_player_event(orch_performance_t *p,
                                         orch_event_t *event)
{
    uint8_t i, part, count, chosen = ORCH_MAX_PARTS, player = ORCH_PERFORMANCE_PLAYERS;
    uint8_t source_part, source_candidate_available = 0u;
    uint32_t phrase_index;
    uint16_t best_score = 0xffffu;
    if (!p || !event || event->part >= ORCH_MAX_PARTS || !event->note_id)
        return 0;
    source_part = event->part;
    phrase_index = current_phrase_index(p);
    if (event->type == ORCH_EVENT_NOTE_ON) {
        for (i = 0u; i < ORCH_PERFORMANCE_PLAYERS; ++i) {
            if (p->player_active[i] && p->player_note_id[i] == event->note_id) {
                ++p->rejected_player_events;
                return 0;
            }
        }
        for (part = 0u; part < ORCH_MAX_PARTS; ++part) {
            uint8_t offset, count, first, free_player = ORCH_PERFORMANCE_PLAYERS;
            uint16_t score, distance;
            if ((event->source == ORCH_EVENT_SOURCE_PERCUSSION &&
                 part != event->part) ||
                event->pitch < p->part_range_low[part] ||
                event->pitch > p->part_range_high[part]) continue;
            count = p->part_player_count[part];
            first = p->part_player_first[part];
            if (!count) continue;
            for (offset = 0u; offset < count; ++offset) {
                uint8_t slot = (uint8_t)(first +
                    ((p->player_cursor[part] + offset) % count));
                if (!p->player_active[slot]) { free_player = slot; break; }
            }
            if (free_player == ORCH_PERFORMANCE_PLAYERS) continue;
            if (part == source_part) {
                source_candidate_available = 1u;
                if (!p->conductor_divisi) {      /* the musician's orchestration first */
                    chosen = part; player = free_player; best_score = 0u;
                    break;
                }
            }
            distance = (uint16_t)((event->pitch > p->part_range_center[part]) ?
                (event->pitch - p->part_range_center[part]) :
                (p->part_range_center[part] - event->pitch));
            score = (uint16_t)(distance + ((part == source_part) ? 0u : 128u) +
                ((p->part_role[part] == p->part_role[source_part]) ? 0u : 16u) +
                conductor_role_cost(p, p->part_role[part]));
            /* Keep a melodic source's destination stable within one phrase.
             * The preference is soft: range and free-player checks above remain
             * hard constraints, and a new phrase is scored afresh. */
            if (event->source != ORCH_EVENT_SOURCE_PERCUSSION &&
                (p->divisi_route_valid_mask & (uint8_t)(1u << source_part)) &&
                p->divisi_route_part[source_part] == part) {
                uint32_t previous_phrase = p->divisi_route_phrase[source_part];
                if (previous_phrase == phrase_index) {
                    score = (score > ORCH_DIVISI_ROUTE_BONUS) ?
                        (uint16_t)(score - ORCH_DIVISI_ROUTE_BONUS) : 0u;
                } else if (previous_phrase != UINT32_MAX &&
                           previous_phrase + 1u == phrase_index) {
                    /* A much smaller one-phrase carry-over avoids an
                     * arbitrary route flip at the boundary, while allowing
                     * a meaningful new conductor role to take precedence. */
                    score = (score > ORCH_DIVISI_TRANSITION_BONUS) ?
                        (uint16_t)(score - ORCH_DIVISI_TRANSITION_BONUS) : 0u;
                }
            }
            if (chosen == ORCH_MAX_PARTS || score < best_score) {
                chosen = part; player = free_player; best_score = score;
            }
        }
        if (chosen == ORCH_MAX_PARTS) {
            ++p->rejected_player_events;
            return 0;
        }
        if (event->source != ORCH_EVENT_SOURCE_PERCUSSION &&
            source_candidate_available) {
            p->divisi_route_part[source_part] = chosen;
            p->divisi_route_phrase[source_part] = phrase_index;
            p->divisi_route_valid_mask |= (uint8_t)(1u << source_part);
        }
        p->player_active[player] = 1u;
        p->player_part[player] = chosen;
        p->player_note_id[player] = event->note_id;
        count = p->part_player_count[chosen];
        if (count) {
            uint8_t offset = (uint8_t)(player - p->part_player_first[chosen]);
            p->player_cursor[chosen] = (uint8_t)((offset + 1u) % count);
        }
        event->part = chosen;
        event->player = player;
        event->section = p->part_section[chosen];
        return 1;
    }
    if (event->type == ORCH_EVENT_NOTE_OFF) {
        for (i = 0u; i < ORCH_PERFORMANCE_PLAYERS; ++i) {
            if (p->player_active[i] && p->player_note_id[i] == event->note_id) {
                event->part = p->player_part[i];
                event->section = p->part_section[event->part];
                event->player = i;
                p->player_active[i] = 0u;
                p->player_note_id[i] = 0u;
                return 1;
            }
        }
        ++p->rejected_player_events;
        return 0;
    }
    return 0;
}

void orch_performance_update(orch_performance_t *p, orch_engine_t *e,
                             uint32_t tick, orch_conductor_cue_t *cue)
{
    uint8_t section, part;
    if (!p || !e || !cue) return;
    orch_conductor_update(&p->conductor_state, &p->conductor, tick, cue);
    p->last_cue = *cue;
    for (part = 0u; part < ORCH_MAX_PARTS; ++part)
        (void)orch_engine_set_part_section(e, part, p->part_section[part]);
    for (section = 0u; section < ORCH_CONDUCTOR_SECTIONS; ++section) {
        uint8_t value = cue->expression[section];
        if (!p->expression_initialized || p->last_expression[section] != value) {
            for (part = 0u; part < ORCH_MAX_PARTS; ++part)
                if (p->part_section[part] == section)
                    orch_engine_control_change(e, part, 11u, value);
            p->last_expression[section] = value;
        }
        if (!p->expression_initialized || p->last_timbre[section] != cue->timbre) {
            for (part = 0u; part < ORCH_MAX_PARTS; ++part)
                if (p->part_section[part] == section)
                    orch_engine_control_change(e, part, 74u, cue->timbre);
            p->last_timbre[section] = cue->timbre;
        }
    }
    p->expression_initialized = 1u;
}

int orch_performance_prepare_event(const orch_performance_t *p,
                                   const orch_conductor_cue_t *cue,
                                   orch_event_t *event)
{
    uint8_t family, gate = 100u, accent = 100u;
    if (!p || !cue || !event || event->part >= ORCH_MAX_PARTS) return 0;
    event->section = p->part_section[event->part];
    if (event->type != ORCH_EVENT_NOTE_ON ||
        event->source == ORCH_EVENT_SOURCE_PERCUSSION) return 1;
    family = (uint8_t)p->part_family[event->part];
    if (family == (uint8_t)ORCH_FAMILY_STRINGS) {
        gate = 96u;
        if (cue->downbeat) accent = 102u;
    } else if (family == (uint8_t)ORCH_FAMILY_WOODWINDS) {
        gate = 92u;
    } else if (family == (uint8_t)ORCH_FAMILY_BRASS) {
        gate = 97u;
        if (cue->downbeat) accent = 106u;
    }
    /* Release space is created only at the final phrase edge. */
    if (cue->phrase_phase >= 120u) {
        event->duration_frames = scale_percent(event->duration_frames, gate);
        event->duration_ticks = scale_percent(event->duration_ticks, gate);
    }
    if (accent != 100u) {
        uint16_t velocity = (uint16_t)event->velocity * accent / 100u;
        event->velocity = (uint8_t)(velocity > 127u ? 127u : velocity);
    }
    return 1;
}
