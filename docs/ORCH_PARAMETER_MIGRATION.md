# HAWK CHUA → ORCH parameter migration

Status: design contract for the ORCH firmware branch. This document distinguishes parameters that can be reused now from controls that need new ORCH DSP/UI plumbing. It does **not** claim that every mapped control is already connected.

## 1. Governing rule

ORCH is a modern, user-directed orchestra. Legacy HAWK CHUA controls must not leak their old synthesis meaning into ORCH simply because the same 0–127 storage fields exist.

- Preserve MIDI compatibility, saved-preset readability and the non-ORCH HAWK CHUA path.
- In ORCH mode, expose musical controls in orchestral language: **Part, Section, Instrument, Register, Dynamics, Expression, Excitation, Articulation, Space and Performance**.
- A legacy value is either (A) retained with the same meaning, (B) deliberately remapped to an ORCH macro, or (C) dormant/legacy-only. Never silently reinterpret a saved value as a different musical parameter.
- Keep all note, clock, gate, velocity, swing, strum, probability and note-off semantics authoritative in the existing source generators unless the user explicitly edits the corresponding ORCH setting.
- The conductor only shapes execution. It never writes pitches, changes the Tonnetz path, or rewrites harmony.

## 2. Canonical ORCH parameter groups

| Group | Parameters | Owner / rate |
|---|---|---|
| Master | master level, output headroom, dry/wet master balance | audio mixer; smoothed block-rate |
| Part | instrument, section, register low/high, part level, pan/position, priority | part config; control/event rate |
| Dynamics | velocity response, CC7 volume, CC11 expression, phrase envelope | MIDI/control rate; smoothed audio gain |
| Excitation | CC2 breath/bow/strike pressure, transient amount, excitation profile | per part/player; smoothed control rate |
| Envelope | attack, decay, sustain, release, legato transition | profile defaults + optional part macros |
| Articulation | allowed articulations, probability, ornament density, gate ratios | event rate; bounded event count |
| Performance | timing precision, ensemble cohesion, vibrato depth/rate, section spread | control rate; bounded |
| Space | section sends, pre-delay, room size, RT60/decay, damping, width, wet | one shared stereo bus |
| Modulation | source → destination, depth, slew, bipolar/unipolar | matrix/control rate |

All public macro values may remain normalized 0–127 for the FM1 UI and MIDI CC layer, but DSP conversions must be explicit, unit-aware and clamped. Do not treat 0–127 as a DSP unit.

## 3. Complete legacy field disposition

### Sound engine / HOME

| HAWK CHUA field | Legacy meaning | ORCH disposition |
|---|---|---|
| `chaos` | Chua attractor regime | **Legacy-only.** No Chua attractor in the ORCH additive/profile renderer. Do not map chaos to randomization or conductor behavior. |
| `shape` | Chua circuit beta / orbit shape | **Remap candidate:** instrument spectral colour / harmonic tilt macro, only after profile DSP exposes a bounded control. |
| `output` | Chua x/y/z voltage mix | **Remap candidate:** excitation-to-body balance or section tone blend. Not connected in the current engine; do not write into oscillator output. |
| `ring` | low-pass-gate resonance | **Legacy-only.** ORCH uses explicit instrument excitation and body/resonance models; no LPG assumption. |
| `attack, decay, sustain, release` | global gate ADSR | **Remap:** profile-aware per-part A-H-D-S-R controls. Sustained strings/winds/brass use gated ADSR; plucked/struck parts use natural one-shot AD with optional early damping. The selected profile remains the baseline until the user overrides it. |
| `master_q12` | master output level | **Retain** as master gain with headroom and smoothing. |
| `analog` | per-voice circuit variation | **Remap candidate:** ensemble realism/variation amount, bounded and correlated by section; not independent random detuning. Default precision should be stable. |
| `tune432` | A=432/A=440 | **Retain** only as an explicit global tuning reference; apply before pitch increment lookup and test all instruments. |
| `transpose` | legacy sound octave | **Remap** to explicit per-part transposition. A part's written/sounding register must be visible and user-controlled. |
| `basis, orbit` | legacy stereo cycle / voice image | **Remap** to section width and player-position spread. Keep deterministic positions; avoid per-sample panning calculations. |

### Instrument / noise / modulation envelope

| HAWK CHUA field | Legacy meaning | ORCH disposition |
|---|---|---|
| `osc` | Chua or noise-program selector | **Replace** with per-part ORCH instrument ID (31 standard-orchestra profiles plus harpsichord). Never select one global oscillator for the whole orchestra. |
| `np_x, np_y, np_level` | noise-program controls | **Remap candidates:** breath/bow/strike noise colour and level, gated by instrument-family capability. No global noise layer on every voice. |
| `menv_len, menv_skew, menv_height, menv_bend` | per-note modulation envelope | **Retain concept, redesign destination model:** a per-part/per-note performance envelope routed through the modulation matrix. Keep pitch as opt-in destination; never use it to rewrite Tonnetz notes. |
| `menv_target` | legacy mod-envelope target index | **Replace** with a stable destination ID, not an array index into legacy controls. |
| `feg_val, feg_len, feg_depth, feg_target, feg_on, feg_has, feg_npts` | FREE EG recorder/playback | **Remap** as user-authored performance automation lanes. Preserve recorded values and timing; route only to explicitly selected destinations. |
| `mw, mw_target, mw_depth, mw_seen` | CC1 modulation wheel | **Retain** as a matrix source; destination/depth are user-selected and do not override CC2/CC11 semantics. |
| `mw_vib, mw_ringm` | mod-wheel vibrato/ring-mod targets | **Remap** to vibrato depth and optional modulation/ring-mod DSP destinations where available. Ring mod remains an optional effect, not a required orchestra voice cost. |
| `at, at_seen, scream` | aftertouch / breath-like resonator drive | **Remap:** channel/poly aftertouch may contribute to CC2-style excitation or vibrato only by explicit mapping. `scream` is dormant until an ORCH excitation model uses it. |

### Resonator FX / SPACE / modulation FX

| HAWK CHUA field | Legacy meaning | ORCH disposition |
|---|---|---|
| `fx_model` | per-note resonator model | **Remap** to a shared/section body-colour model selection or a per-instrument profile capability. Do not allocate four full Rings resonators per part/player by default. |
| `fx_struct` | resonator structure | **Remap** to instrument body/inharmonicity macro only where the selected model supports it. |
| `fx_bright` | resonator brightness | **Retain concept** as spectral damping/brightness, profile-aware. |
| `fx_damp` | resonator decay/damping | **Retain concept** as damping/decay, but use stable units and model-specific curves. |
| `fx_pos` | resonator excitation position | **Remap** to bow/pluck/strike position only for compatible instrument families. |
| `fx_mix` | resonator wet mix | **Remap** to a section body/resonance send; zero must remain a true bypass. |
| `sh_size` | shimmer tank size / delay length | **Retain** as shared room size / early-to-late space scale. |
| `sh_decay` | shimmer feedback / RT60 | **Retain** as shared decay/RT60 with a bounded stable feedback curve. |
| `sh_shimmer` | pitch-shift feedback amount | **Remap** to optional shimmer amount. Zero is conventional reverb; default zero. |
| `sh_mix` | shimmer wet mix | **Retain** as shared stereo wet level; dry path must remain independent. |
| `sh_interval` | shimmer pitch interval | **Retain** as the optional pitch interval, inactive when shimmer is zero. |
| `sh_tone` | tank damping | **Retain** as high-frequency damping/tone. |
| `sh_space` | room/body/delay algorithm | **Remap** to ORCH space profile: room/hall/chamber/large hall and selected special spaces. Tempo delays stay optional and clock-derived. |
| `mfx_mode, mfx_rate, mfx_slew, mfx_rect, mfx_mix` | modulation FX | **Retain as optional shared modulation bus** (vibrato/tremolo/chorus/ring-mod where implemented). Keep rate/slew smoothed; no per-voice duplicate LFO where one section source suffices. |

### ARP / KARMA / clock / sequencing

| HAWK CHUA field | Legacy meaning | ORCH disposition |
|---|---|---|
| `arp_on` | ARP transport enable | **Remap** to ARP articulation-layer enable, not a second note-order generator. |
| `arp_type` | legacy ARP note-order pattern | **Legacy-only in ORCH.** Tonnetz/source event order remains authoritative. |
| `arp_bpm, arp_div` | tempo and subdivision | **Retain** as clock/step-rate controls; follow incoming MIDI clock when configured. |
| `arp_gate` | generated-note gate | **Remap** only to source step gate when the user edits it; articulation gate ratios are separate. |
| `arp_swing` | legacy ARP swing | **Retain** only at the source sequencer clock layer. Do not apply a second swing in the conductor or ARP ornament layer. |
| `arp_hold` | latch | **Retain** as input-note hold/latch state. |
| `arp_vp, arp_vd, arp_slen` | ARP velocity pattern/depth/length | **Remap** to the source lane's per-step velocity/accent pattern. Must not be overwritten by ornament velocity. |
| `arp_gp, arp_glen` | ARP gate pattern/length | **Remap** to source lane per-step gate pattern. |
| `k_on, k_ge, k_latch, k_m[4]` | KARMA GE and four macro controls | **Replace** with Tonnetz lane enable, transform (P/L/R/HOLD), register bounds and per-step velocity/gate. Do not translate GE macro numbers into hidden note-generation rules. |
| `k_logic, k_inv` | ARP/KARMA Boolean logic | **Legacy-only in ORCH** unless a user explicitly configures a source-routing matrix. Never let logic silently suppress or replace source notes. |
| `k_lq, k_root` | chord/scale quantization | **Remap** to visible Tonnetz seed/root and user-selected scale context. No implicit quantization of live MIDI notes. |
| `clk_int, autoplay` | internal/external clock policy and MIDI START behavior | **Retain** transport policy. Clock source changes timing only; it must not alter notes or harmony. |
| `tape_lv[4], tape_len, tape_arm, tape_spd` | four-track tape recorder | **Future optional phrase/automation recorder.** Do not include in the first ORCH audio budget or silently activate. |

### MIDI / multi / global compatibility

| HAWK CHUA field | Legacy meaning | ORCH disposition |
|---|---|---|
| `multi, ch_b` | two-sound mode / second channel | **Expand** to explicit per-part MIDI channel assignment. Preserve omni and channel filtering. |
| `midi_trs, midi_usb, midi_rx, midi_tx` | MIDI port/channel settings | **Retain unchanged**. |
| `bend_range` | MIDI pitch-bend range | **Retain** as expressive pitch offset; smooth and clamp. Do not confuse it with part transposition. |
| `pedal` | sustain pedal | **Retain** note ownership/hold behavior; percussive and bowed instrument responses may differ, but note-offs must remain correct. |
| `spk_bass` | small-speaker bass compensation | **Retain as output-stage EQ only**, not as per-instrument tone shaping. |
| `lvl_match` | preset loudness matching | **Retain** as per-preset/per-part gain metadata. Never normalize every note independently. |
| `vel_to, vel_amt` | velocity-to-sound mapping | **Remap** to explicit velocity destinations: dynamics, excitation, brightness and/or attack. Defaults should preserve velocity as musical dynamics; optional timbre response is profile-aware. |
| MIDI CC7 | channel volume | **Retain** as channel/part gain. |
| MIDI CC10 | pan | **Retain** as part position; combine with section width using a documented pan law. |
| MIDI CC11 | expression | **Primary ORCH dynamics control.** Already routed to `orch_set_player_expression`; independent of excitation. |
| MIDI CC2 | breath | **Primary ORCH excitation control.** Already routed to `orch_set_player_breath`; profile interprets it as breath, bow energy or strike/excitation pressure. |
| MIDI CC1 | modulation | **Retain** as a modulation-matrix source. |
| MIDI aftertouch | channel/poly pressure | **Map explicitly** to excitation or vibrato via matrix; do not silently make it a second expression fader. |
| MIDI CC91/93/94 | effect sends/variation | **Retain compatibility**, but route to the shared ORCH space/body/modulation buses, not per-player inserts. |

## 4. ORCH defaults and invariants

- Four initial parts remain bass, cello, viola and violin. The shared pool is now 16 fixed slots, with a four-voice cap per part; it is not 16 independent instrument parts. The cap preserves room for each section and prevents one part from consuming the entire pool.
- Part instrument and range are selected per part. Profile defaults define the baseline attack/decay/sustain/release and family capabilities.
- CC11 expression and CC2 excitation initialize to full scale (127/127) and remain independent.
- ARP ornaments are opt-in. Probability and ornament density initialize to zero. Enabling the ARP page must not silently turn ornament probability on.
- Tonnetz owns the path and four lane note intents. Existing source clock, velocity, gate and note identity remain traceable.
- Conductor output is limited to bounded performance controls: expression envelopes, section cohesion, articulation coordination and timing compensation. No note edits.
- One shared stereo reverb/space bus is reserved. The documented 64 KiB pool ceiling is protected; the existing HAWK CHUA shimmer tank's approximately 54.5 KiB delay storage is a reference implementation, not a requirement to instantiate it alongside another full reverb.
- Keep the dry signal independent. Reverb tails must decay naturally on normal bypass; hard bypass is a separate CPU-saving action.
- Do not claim a CPU/polyphony target until worst-case FM1 measurements exist.

## 5. DSP execution plan (tightened)

1. **Control rate:** decode/smooth parameter changes, update part/section state, evaluate modulation matrix and conductor envelopes. No per-sample mapping curves or allocation.
2. **Event rate:** resolve CC and articulation changes, Tonnetz steps, note ownership and bounded ornament events. Keep the canonical timestamped event queue as the single ingress.
3. **Audio rate:** fixed-point oscillator/exciter, profile envelope, expression/excitation gain, section mix, shared space. No heap, locks, logging, float math or expensive parameter conversions.
4. **Share:** read-only tables, LFO/clock, section modulation, reverb and early reflections. Keep note phase, envelope, note-off and articulation state per voice.
5. **Graceful degradation:** reduce ornament density (never source notes), player micro-variation, optional transient/noise, secondary resonators, then optional modulation FX. Never shed note-offs, pitch correctness, dry signal or the shared room's stability.
6. **Parameter smoothing:** use the existing HAWK CHUA level/mix glide pattern for master, CC7, CC11, CC2, section sends and wet level. Smooth slowly moving DSP coefficients at block/control rate; never clear or resize delay memory on a control change.

## 6. Implementation gaps to close

- Replace the legacy HOME/ENV/FX page labels and knob targets in ORCH mode with Part / Dynamics / Excitation / Articulation / Space / Performance / Matrix pages. The legacy HAWK CHUA UI remains unchanged when `FELUCCA_ORCH=0`.
- Add stable ORCH parameter IDs and one conversion layer between 0–127 UI/MIDI values and DSP units.
- Wire CC2/CC11, CC7/CC10, pitch bend, velocity, aftertouch and sustain into the correct per-part/per-voice state. CC2 and CC11 have an initial implementation; verify channel-to-part routing beyond the current two-part compatibility path.
- The per-part A-H-D-S-R / one-shot AD engine, direct millisecond API, normalized 0–127 cubic-time API and preset readback API are implemented. Still wire the FM1 Envelope page and preset persistence; do not replace profile defaults globally.
- Implement profile-aware excitation/timbre controls and explicit section sends.
- Implement shared stereo reverb, then profile and measure memory/CPU against the protected budget.
- Add host tests for parameter endpoints, monotonic mappings, clamping, smoothing, reset behavior, MIDI channel routing and preset migration.
- Add regression tests proving the non-ORCH HAWK CHUA path and old presets are unchanged.

## 7. Source references

- `firmware/src/sys.h`: canonical legacy field inventory and defaults.
- `firmware/src/keys.c`: MIDI CC map; CC11 expression and CC2 breath already call the ORCH engine.
- `firmware/src/ui.c`: current legacy page/knob semantics and preset structures.
- `firmware/src/orch_engine.c`: current 16-slot shared voice pool (four per part), four parts, fixed-point renderer, expression/excitation gain.
- `firmware/src/orch_sequence.c` / `orch_arp.c`: Tonnetz and articulation defaults and enable behavior.
- `docs/DSP_BUDGET.md`: FM1 sample rate, render block, DMA deadline and memory reservation.
- `docs/ARCHITECTURE.md`: composition/performance boundary and shared effects architecture.
