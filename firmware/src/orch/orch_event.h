/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ORCH_EVENT_H
#define ORCH_EVENT_H
#include <stdint.h>
typedef enum { ORCH_EVENT_NOTE_ON=0, ORCH_EVENT_NOTE_OFF=1 } orch_event_type_t;
typedef enum { ORCH_EVENT_SOURCE_MIDI=0, ORCH_EVENT_SOURCE_SEQUENCE,
 ORCH_EVENT_SOURCE_TONNETZ, ORCH_EVENT_SOURCE_ARP,
 ORCH_EVENT_SOURCE_PERCUSSION } orch_event_source_t;
typedef enum { ORCH_ARTICULATION_NONE=0, ORCH_ARTICULATION_LEGATO,
 ORCH_ARTICULATION_TRILL, ORCH_ARTICULATION_TREMOLO,
 ORCH_ARTICULATION_STACCATO, ORCH_ARTICULATION_MARCATO,
 ORCH_ARTICULATION_PIZZICATO } orch_articulation_t;
typedef struct {
 uint8_t type, source, pitch, velocity, part, section, player, articulation;
 uint8_t midi_channel; /* one-based source/output channel; zero = unspecified */
 uint32_t target_frame, musical_tick, duration_frames, duration_ticks;
 uint32_t source_event_id, parent_event_id, note_id;
} orch_event_t;
#endif
