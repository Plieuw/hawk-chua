/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ARP_H
#define ORCH_ARP_H
#include <stdint.h>
#include "orch_event.h"
#ifdef __cplusplus
extern "C" {
#endif
#define ORCH_ARP_MAX_EVENTS 16u
typedef enum {
    ORCH_ARP_ARTIC_NONE=0, ORCH_ARP_ARTIC_LEGATO, ORCH_ARP_ARTIC_DETACHE,
    ORCH_ARP_ARTIC_STACCATO, ORCH_ARP_ARTIC_SPICCATO, ORCH_ARP_ARTIC_TRILL,
    ORCH_ARP_ARTIC_TURN, ORCH_ARP_ARTIC_GRACE, ORCH_ARP_ARTIC_TREMOLO
} orch_arp_articulation_t;
typedef enum {
    ORCH_ARP_FAMILY_STRINGS=0, ORCH_ARP_FAMILY_WOODWIND,
    ORCH_ARP_FAMILY_BRASS, ORCH_ARP_FAMILY_PLUCKED,
    ORCH_ARP_FAMILY_PERCUSSION
} orch_arp_family_t;
#define ORCH_ARP_MASK(a) (1u << (a))
typedef struct {
    uint16_t enabled_mask;
    uint8_t probability;       /* 0..127 */
    uint8_t ornament_density;  /* 0..127; matrix destination */
    uint8_t neighbor_interval; /* semitones, normally 1 or 2 */
    uint8_t segments;           /* trill/tremolo subdivisions, 2..8 */
    uint8_t staccato_gate;      /* percent of source duration */
    uint8_t spiccato_gate;      /* percent of source duration */
    uint8_t grace_direction;    /* 0 upper, 1 lower */
} orch_arp_config_t;
typedef struct {
    uint8_t tonnetz_distance;
    uint8_t harmonic_tension;
    uint8_t voice_movement;
    uint8_t phrase_position;
    uint8_t family;
} orch_arp_context_t;
typedef struct {
    uint16_t next_note_id;
    uint32_t next_source_event_id;
    uint32_t decisions;
    uint32_t ornaments;
} orch_arp_state_t;
void orch_arp_config_init(orch_arp_config_t *config);
void orch_arp_init(orch_arp_state_t *state);
/* Convert one Tonnetz note intent into bounded, time-ordered performance events.
   The principal note remains traceable through parent_event_id; ornament events are
   explicitly tagged as ARP output. Returns zero if input/capacity is invalid. */
uint8_t orch_arp_articulate(orch_arp_state_t *state,
                            const orch_arp_config_t *config,
                            const orch_arp_context_t *context,
                            const orch_event_t *note_intent,
                            orch_event_t *out, uint8_t capacity);
uint16_t orch_arp_family_capabilities(uint8_t family);
#ifdef __cplusplus
}
#endif
#endif
