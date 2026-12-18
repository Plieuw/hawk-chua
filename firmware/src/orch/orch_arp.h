/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_ARP_H
#define ORCH_ARP_H
#include "orch_event.h"
#define ORCH_ARP_MAX_EVENTS 16u
#define ORCH_ARP_MASK(x) ((uint8_t)(1u << (x)))
typedef enum { ORCH_ARP_ARTIC_NONE=0, ORCH_ARP_ARTIC_LEGATO,
 ORCH_ARP_ARTIC_TRILL, ORCH_ARP_ARTIC_TREMOLO, ORCH_ARP_ARTIC_COUNT } orch_arp_articulation_t;
typedef enum { ORCH_ARP_FAMILY_STRINGS=0, ORCH_ARP_FAMILY_WOODWINDS,
 ORCH_ARP_FAMILY_BRASS, ORCH_ARP_FAMILY_PERCUSSION } orch_arp_family_t;
typedef struct { uint32_t random_state, next_note_id, next_event_id; } orch_arp_state_t;
typedef struct { uint8_t enabled_mask, probability, ornament_density, segments, neighbor_interval, gate; } orch_arp_config_t;
typedef struct { uint8_t family; } orch_arp_context_t;
void orch_arp_init(orch_arp_state_t *state);
void orch_arp_config_init(orch_arp_config_t *config);
uint8_t orch_arp_family_capabilities(orch_arp_family_t family);
uint8_t orch_arp_articulate(orch_arp_state_t *state,const orch_arp_config_t *config,
 const orch_arp_context_t *context,const orch_event_t *input,orch_event_t *out,uint8_t capacity);
#endif
