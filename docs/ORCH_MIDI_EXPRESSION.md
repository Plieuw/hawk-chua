# ORCH MIDI expression mapping

The first two continuous performance controls are deliberately the standard MIDI assignments:

| CC | Standard name | ORCH destination | Role |
|---:|---|---|---|
| 11 | Expression | Per-part expression multiplier | Musical level after the note envelope and excitation. Use it for phrase shaping and swells. |
| 2 | Breath Controller | Per-part excitation pressure | Drives the player's excitation level. Interpreted as bow/excitation pressure for strings, air pressure for winds/brass, and strike/excitation energy for percussive profiles. |

Both values are 7-bit (0–127), expanded to Q15. Their power-on value is 127 so existing MIDI performances retain full level until a controller sends a value. In MULTI mode, the A input channel controls part 0 and the B channel controls part 1.

## Compatibility decisions

- CC11 and CC2 retain their MIDI Association meanings; they are not swapped.
- CC7 remains assigned to channel volume and CC10 to pan in the original HAWK CHUA mapping; their separate ORCH audio-path integration is still pending.
- CC64 sustain remains unchanged in the MIDI input layer; full sustain-pedal voice ownership in ORCH is still pending.
- HAWK CHUA has a pre-existing custom mapping of CC71–74 to its four HOME oscillator controls. ORCH does not steal CC74 for the common GM Brightness assignment, because that would break existing automation and controller setups.
- CC1 remains the modulation wheel. CC74/brightness and additional timbral controls can be exposed later through an explicit ORCH mapping layer, without silently changing the existing HAWK CHUA profile.
- MIDI channel pressure and polyphonic aftertouch are not silently aliased to CC2. They remain separate message types for a later expressive-control pass.

## Implementation notes

CC11 and CC2 are independent per-part Q15 multipliers. CC2 currently controls excitation level; it does not yet implement separate physical breath/bow models or instrument-specific pressure-to-timbre curves. Those curves should be added only after the instrument families have distinct excitation models. No per-note MPE semantics are implied by this channel-wide mapping.

Reference: [MIDI 1.0 Control Change Messages](https://midi.org/midi-1-0-control-change-messages).
