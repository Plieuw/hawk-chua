# ORCH simple FM1 interface

Status: ORCH-only native renderer and live controls implemented on `orch/first-engine`; the seven-page ORCH model is active. The BLE-capable FM1 Open SDK build is the ORCH target. Keep the existing HAWK CHUA interface unchanged when `FELUCCA_ORCH=0`.

## Audit result

The legacy `ui.c` remains the HAWK CHUA interface when ORCH is disabled. ORCH uses a separately guarded renderer and its own control APIs; do not relabel old controls or reinterpret saved HAWK CHUA presets.

## Simple page model

Reuse the existing page buttons, four encoders, SELECT, PRESETS, PLAY and SAVE. Do not add a new menu system or nested modal navigation.

| Page / ID | Encoder 1 | Encoder 2 | Encoder 3 | Encoder 4 | Visual scene |
|---|---|---|---|---|---|
| ORCH HOME / 0 | Select part | Select instrument | Expression | Excitation (CC2) | Four live section rows, voice meters, total voices and steals |
| PART / 11 | Select part | Select instrument | Expression | Excitation (CC2) | Four-stage seating map, conductor and selected instrument range |
| ENVELOPE / 1 | Attack | Decay | Sustain | Release | Live ADSR curve with numeric values |
| PERFORMANCE / 8 | CC11 expression | CC2 excitation | Select part | — | Responsive phrase curve and two independent level meters |
| TONNETZ / SEQ / 9 | Select step | P/L/R/HOLD transform | Velocity | Gate | Dedicated harmonic-path editor, selected node, step numbers and four persistent lane rows |
| TONNETZ / ARP / 6 | Direction | Subdivisions | Gate | Octave span | Dedicated chord-pattern traversal editor; uses the same Tonnetz lanes and sequence clock |
| SPACE / 2 | ROOM (N/A) | DECAY (N/A) | DAMP (N/A) | WET (N/A) | Shared stereo reverb hall illustration; no controls are faked before DSP support exists |
| GLO / 7 | Legacy MIDI page | Legacy MIDI page | Legacy MIDI page | Legacy MIDI page | Existing MIDI configuration remains unchanged |

The PRESETS encoder continues to load a complete scene. PLAY remains transport. SAVE remains explicit. The initial ORCH HOME screen should show voice pressure and voice-steal count without requiring a diagnostics page.

## Native LCD renderer status

The first ORCH-only renderer now lives in `firmware/src/orch_ui.c` and is included by `ui.c` only when `FELUCCA_ORCH=1`. The legacy HAWK CHUA draw path remains the compile-time fallback when the flag is zero.

Current renderer routes the existing page IDs to the six visual scenes without changing the physical key scanner:
- HOME / page 0 → ORCH HOME
- EDIT / page 11 → PART
- ENV / page 1 → ENVELOPE
- LFO / page 8 → PERFORMANCE
- ARP selects page 6 and SEQ selects page 9; each has its own independent editor page
- FX / page 2 → SPACE
- GLO / page 7 remains the existing MIDI page

The native 240×124 renderer is now paired with live main-loop controls. HOME and PART select a part and cycle its instrument; their third and fourth encoders adjust live expression and CC2 excitation. ENVELOPE edits the selected part's ADSR; PERFORMANCE edits CC11 expression and CC2 excitation and selects the part. SEQ page edits the selected step, P/L/R/HOLD transformation, velocity and gate. ARP page edits chord-pattern direction, subdivisions, gate and octave span. They retain separate page state and encoder mappings while sharing the Tonnetz lanes, clock and event flow. New `orch_sequence_*` live setters update configuration without resetting Tonnetz voice-leading state or event IDs. The range graphic reads the selected instrument profile. Remaining work: preset naming/persistence, actual stage position and per-part range controls, articulation/realism mapping, shared room parameters/sends, scene save/load, readback of external MIDI expression values and LED polish. Do not treat this as a finished playable ORCH UI.

The TONNETZ/SEQ page and TONNETZ/ARP page are separate destinations selected with their existing hardware buttons. SEQ edits the harmonic path; ARP edits chord-pattern direction, subdivisions per Tonnetz step, gate and octave span. They share the Tonnetz lane configuration and timing relationship, but page selection, encoder mappings and active-page indication remain independent. Do not label chord-pattern controls as ornament probability or staccato/spiccato.

The SPACE page is intentionally display-only until shared-room setters/getters are available. Its encoders are consumed by the ORCH page handler so they cannot fall through to legacy HAWK CHUA FX controls, and the footer no longer advertises nonfunctional ROOM/DECAY/DAMP/WET controls. This is a safety/correctness measure, not completion of the shared-room UI.

The renderer is main-loop display code only. It does not run in the audio callback and does not write engine structures. Build with `FELUCCA_ORCH=1` to compile the ORCH page path; build with `FELUCCA_ORCH=0` to retain the legacy renderer. A complete target build and LCD/hardware review are still required before installation.

## Concert-console refinement (2026-12-16)

The native renderer now adds a restrained nested frame with corner details using only existing line and rectangle primitives. The PERFORMANCE phrase curve responds to the selected part's live CC11 expression and CC2 excitation values; it is not a static decorative waveform. The two independent level bars remain visible below it. These changes are display-only and add no audio-callback work, heap allocation, bitmap assets or framebuffer.

Keep the reference image's visual hierarchy rather than its desktop density: gold rails and section-colour accents, one clearly focused page, and legible labels at 240×124. Do not add photo textures, gradients, or dense ornament that competes with parameter readouts.

## Stage and Tonnetz visual pass (2026-12-16)

The PART stage map now uses four compact colour-coded stands with short section labels; the selected part's full instrument identity is displayed separately above the map so long names such as CONTRABASS are not forced into narrow boxes. The playable-range bar remains tied to the selected instrument profile.

The SEQ Tonnetz view now gives each active step a small sequence index, emphasizes the selected node, highlights the path segment entering or leaving that node, and keeps all four lane identities visible as persistent coloured score rows. This remains a visualization of the existing Tonnetz step configuration and lane mask; it does not invent stage positions, pan controls, or extra note events.


## Unified concert-console page pass (2026-12-16)

All ORCH scenes now share a small line-drawn lyre mark, consistent page title and page index in the header. The visual system uses the same dark ground, nested gold rails, corner ornaments and four-colour orchestral identity on HOME, PART, ENVELOPE, PERFORMANCE, TONNETZ and SPACE. The mark is made from existing LCD line primitives; no font, bitmap, sprite, framebuffer or audio resource was added.

The page contract above reflects the controls actually wired in the current branch. A dash means that encoder is intentionally unused on that page; do not imply a control exists just because a footer slot is available. SPACE remains a visual representation of the single shared stereo reverb only. Its parameter controls are reserved until the engine exposes real shared-room setters/getters.


## Instrument score-card refinement (2026-12-16)

The PART page now presents the selected part as a compact score card: part identity and section colour, instrument family, exact instrument name, and its ordinal position in the 31-entry standard-orchestra-plus-harpsichord catalogue. The stage map remains stable so changing the selected part does not move the other stands. The playable-register strip is paired with the profile's low/high MIDI note values. The family label is derived from the compact enum boundaries and adds no profile storage or DSP work.

## Instrument selector scope (2026-12-16)

The HOME and PART instrument selector exposes only the 31-profile standard-orchestra palette: bowed strings, conventional woodwinds, conventional brass, harp, orchestral percussion, and harpsichord as the single added continuo keyboard instrument. Piano, celesta, organ and specialist alternate winds/brass are not selectable. The four default parts remain bass, cello, viola and violin. Instrument names, selector IDs, range lookup and envelope profile indices share the same compact enum order.

## Divisi and voice policy

- Tonnetz keeps its four fixed musical lanes: bass, tenor, alto and soprano. Each lane retains its own part assignment, register, velocity and gate.
- The audio engine has a shared pool of 16 fixed voices, capped at four active voices per part. This gives every section a predictable minimum share and prevents one dense part from monopolizing the pool.
- Divisi is therefore represented by the lane-to-part assignments plus per-part voice capacity; it is not a second note generator and must not duplicate or rewrite Tonnetz notes.
- Live MIDI and user-authored events still enter the same canonical scheduler and can use the same per-part polyphony.
- Display the per-part active count from `orch_get_stats().part_active_voices[]`; total pool use and voice steals are secondary status values.
- On overload, steal a releasing voice in the same part first, then that part's oldest voice. Never discard note-offs or silently alter the Tonnetz path.

## Implementation constraints

1. Compile the ORCH page branch only under `FELUCCA_ORCH`; preserve all legacy pages and preset meanings when it is off.
2. Keep the four-encoder model and existing button navigation. No graphical editor is required for the first pass.
3. UI code calls control APIs only from the main/control loop. It must not write engine structures directly or run DSP from the display callback.
4. Presets must save instrument, range, part mapping, envelope overrides, Tonnetz path, articulation permissions and shared-space settings as a versioned ORCH scene.
5. The 16-voice default is a host-testable allocation budget, not a claim about FM1 real-time capacity. Hardware CPU, DMA, RAM and listening tests remain mandatory before calling it the supported maximum.

## First implementation order

1. Add an ORCH-only HOME view with four part rows and live voice counts.
2. Wire ENVELOPE to `orch_get_part_envelope`, `orch_set_part_envelope_cc` and reset-to-profile.
3. Add PART instrument/register selection and preserve the Tonnetz lane assignments.
4. Add PERFORMANCE and TONNETZ controls, keeping ornaments disabled by default.
5. Add shared SPACE and complete scene persistence after the reverb implementation is selected.

The four footer encoder graphics must always reflect the live value supplied by the page. A previous regression called `ui_knob()` with a constant zero, so the controls looked visually empty while encoder input still changed the underlying parameter. The current footer takes four normalized 0–127 values and draws the corresponding ring position in the part colour. Do not change the encoder handlers to compensate for a drawing-only fault.

The ARP focus on TONNETZ is a chord-pattern arpeggiator, separate from the instrument ornament transformer. It displays the actual lane order as a score and controls direction, subdivisions per Tonnetz step, gate and octave span. The pattern scheduler uses a fixed 16-event buffer (eight note-ons plus paired note-offs maximum), no heap allocation, and runs only at Tonnetz step boundaries. Pattern mode preserves each chord tone's part/section identity and parent event reference.


## Concert-hall visual direction (FM1 adaptation)

The visual reference is an ornate orchestra console: near-black ground, warm gold framing, restrained section colours, clear page titles, stage/score imagery and a coherent instrument-panel footer. The FM1 implementation must interpret this at native 240×124 resolution rather than reproduce a desktop multi-panel layout.

- One focused page is shown at a time; the existing page buttons remain the navigation model.
- Use the existing amber LCD palette and low-cost line/rectangle primitives. No photographic assets, large bitmaps, gradients, anti-aliased graphs or extra framebuffer allocation.
- HOME presents four compact orchestral section rows with a live per-part voice meter, selected-part emphasis, total voices and voice steals.
- PART uses a compact top-down stage map and the selected instrument's playable range.
- ENVELOPE keeps a readable A-D-S-R curve and numeric values; PERFORMANCE keeps CC11 expression and CC2 excitation distinct.
- TONNETZ keeps the connected harmonic lattice and four lane identities in both focuses; ARP changes the score/traversal region, not the page identity.
- SPACE depicts one shared concert-hall stereo reverb only. Its controls remain visibly pending until the shared-room API is actually connected.
- Every page must preserve encoder-value feedback, readable labels, safe plot bounds and the four-encoder footer. No touch-only controls.
- Renderer work stays in the main loop, makes no allocations, does not enter the audio callback, and must not write engine structures directly.


## Instrument-aware envelope display (2026-12-16)

The ENVELOPE scene now identifies the selected instrument and shows whether its profile is one-shot or sustaining. Its contour includes the configured hold stage as well as attack, decay, sustain and release. The horizontal plot is fitted to the combined configured stage durations so the visual contour remains useful across short plucked profiles and long sustained profiles. The four encoder assignments and envelope API remain unchanged; this is a display-only refinement and does not add DSP cost.

## Platform and transport boundary

The release target is the FM1 Open SDK route, not the bare-metal HAWK CHUA/Felucca build. Keep `open/app/hc_midi.c` and the SDK MIDI ports: USB-MIDI, TRS/DIN-MIDI and Bluetooth LE MIDI. The ORCH build excludes the CHUA oscillator, built-in CHUA preset bank, trace plot and animated CHUA UI; the Open build checks the final symbol table for those legacy symbols. The old `firmware.yml` HAWK CHUA/VIBE FM pipeline is skipped on `orch/**` branches. See [the platform boundary](https://github.com/Plieuw/orch/blob/feature/full-instrument-catalogue/docs/ORCH_PLATFORM_BOUNDARY.md).
