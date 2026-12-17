# ORCH Tonnetz sequencer + ARP articulation integration

ORCH mode follows the composition/performance separation:

- **Tonnetz** is the user-directed generative sequencer. It creates the selected harmonic path and ensemble voice-leading.
- **ARP page / pattern traversal** is the note-order layer. It distributes the active Tonnetz lane notes across subdivisions using direction, rate, gate and octave span. It has its own page and controls, and shares the SEQ page's Tonnetz lanes and clock.
- **ARP articulation planner** is a second, separate engine layer. It interprets each Tonnetz note intent as legato, détaché, staccato, spiccato, trill, turn, grace-note or tremolo behavior according to family capability and user-set probability/density. It does not replace pattern traversal.
- **Orchestration** assigns lanes to instrument parts and players.
- **LOGIC / modulation matrix** routes Tonnetz distance, harmonic tension and voice movement to performance destinations.

The user controls the Tonnetz path and the permission/density of ornaments. Conductor/player intelligence cannot silently change the chosen harmony or principal pitches.

## FM1 code integration

The portable `orch_tonnetz.c` and `orch_arp.c` modules are now compiled into the opt-in `FELUCCA_ORCH=1` firmware translation unit. Their public interfaces and fixed-size event structures are in `firmware/src/orch_tonnetz.h`, `orch_arp.h` and `orch_event.h`.

The Tonnetz module emits four bounded register-lane note intents with P/L/R/HOLD transformations, velocity, gate, duration, part identity and source-event identity. The ARP planner turns one intent into a bounded sorted event list. The integrated `orch_sequence.c` scheduler merges the four lane streams in frame order and submits them to the shared canonical event queue. Ornament subevents carry `parent_event_id` and use reserved note/event identity ranges. The queue is a 128-entry fixed min-heap ordered by absolute sample frame, so future note-offs do not block later live-MIDI events. Equal-frame events preserve insertion order; a saturated note-off escalates to a queue-clearing all-off latch.

## Compatibility boundary

The existing HAWK CHUA ARP and KARMA/SEQ code remains unchanged as the non-ORCH compatibility path. The new Tonnetz/ARP modules and their shared event-queue scheduler are compiled into the ORCH build and host-tested. The SEQ key now starts/stops the Tonnetz path using the existing internal or incoming MIDI clock; held input notes seed the starting root and major/minor quality. The ARP key enables the articulation planner rather than a second arpeggiator. The UI controls for path editing, detailed articulation settings and HOME/LOGIC matrix routing remain open. Do not describe the new sequencer as fully active until those integration points and the end-to-end event scheduler are implemented and tested.

## Validation still required

- strict C99 host tests for Tonnetz transforms, voice-leading and ARP articulation;
- firmware build using the JieLi toolchain;
- UI/control mapping for Tonnetz path, lanes and articulation permissions;
- exact clock-to-frame scheduling and serialized ingress;
- instrument capability mapping and excitation DSP;
- physical FM1 CPU, RAM, DMA and audio tests.

## Separate pages, shared musical clock

The physical ARP key opens the ARP pattern page (page 6); the physical SEQ key opens the Tonnetz sequencer page (page 9). They are separate editors and independent transport functions, not alternate views of one control. The pattern editor must preserve `pattern_enabled` when changing direction/rate/gate/octaves; editing a parameter must never start playback. The ARP articulation planner's `enabled_mask` is separate from the pattern engine's `pattern_enabled`. The two can be active together on the same Tonnetz-generated material.
