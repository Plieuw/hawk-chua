# ARP / SEQ and orchestral performance integration

## Principle

The FM1's existing ARP and KARMA/SEQ engines remain the authoritative note generators. ORCH does not create a competing clock, duplicate the patterns, or reinterpret their note order. Their generated note events enter the same ORCH voice/event path as live keyboard and MIDI notes.

## Event path

`Keyboard / MIDI chord`
-> `ARP or KARMA/SEQ` (when enabled)
-> `LOGIC` note mapping / quantisation
-> `performance source + velocity`
-> `ORCH event queue`
-> `part instrument profile`
-> `voice allocation / shared output`

The existing owner hand-off in `keys.c` remains intact: ARP and KARMA are mutually exclusive unless LOGIC explicitly enables both. Held notes move between owners using the existing firmware behavior.

## Preserved musical data

- Source note and resulting pitch remain separate, so note-off ownership follows the original source key.
- ARP velocity keeps its held-note velocity, groove multiplier and per-step accent.
- KARMA/SEQ velocity keeps the GE velocity pattern, accent, probability, strum and per-event timing.
- Existing ARP gate, KARMA duration, swing, MIDI clock, latch and MIDI output behavior remain the timing authorities.
- A generated note-off releases the same ORCH part/source-note voice; the engine's queue protection prevents a saturated queue from silently leaving a note held.

## Source-aware instrument response

ORCH now tags note-on events as MANUAL, ARP or SEQ. The tag is captured with the queued event, so it cannot change underneath a pending note.

- MANUAL: instrument's natural baseline attack.
- ARP and SEQ are source labels for traceability, not timbral instructions by themselves.
- The instrument's attack profile is independent of which generator supplied the note.
- Original velocity, gate and event timing remain authoritative; future articulation choices must come from instrument capability, event intent and user settings.

## Parts and instruments

Instrument choice belongs to the part, not to the ARP/SEQ generator. Therefore the same pattern can play as a string section, woodwind section or brass section without rewriting the pattern. In MULTI mode the two currently exposed parts keep their independent instrument selection; layered mode can feed both parts as the existing firmware already does.

## Modulation and control

The existing HOME -> LOGIC -> performance/modulation routing remains the place for musical relationships. Velocity, accent, probability, humanisation, phrase dynamics and articulation should be exposed as sources/destinations there, rather than adding unrelated per-instrument sequencers.

## Non-goals / safety invariants

- The conductor does not generate, delete, transpose or rewrite source notes.
- Instrument profiles do not alter the ARP/SEQ clock or note ordering.
- ARP and SEQ do not bypass the common voice allocator.
- No per-player reverb is created; all parts feed the planned shared room.
- Audio rendering remains fixed-storage and bounded; no allocation or blocking work is added to the audio callback.

## Current implementation boundary

Implemented now: canonical absolute-frame event queue, source and note identity metadata, renderer-side due-event dispatch, legacy note API adapters, ARP/SEQ source tags, per-part instrument selection, and host regression assertions for event timing and source counters. The queue is single-producer/single-consumer; current FM1 ingress is serialized on the audio core. Its compiler barrier follows HAWK CHUA's existing `RING_PUBLISH()` pattern and does not claim cross-core synchronization. Do not move event production to the optional second core without adding and testing a target-specific atomic/fence mechanism.

Still to implement: expressive bow/reed/lip/air excitation, detailed articulation state machines, independent multi-lane orchestral sequencing, full section divisi, per-player phrase variation, and a conductor that coordinates but never composes. Hardware CPU/DMA and musical validation are still required.
