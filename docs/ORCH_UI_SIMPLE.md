# ORCH simple FM1 interface

Status: interaction contract and audit; the legacy HAWK CHUA screen has not yet been wired to ORCH. Keep the existing interface byte-for-byte in behavior when `FELUCCA_ORCH=0`.

## Audit result

The current `ui.c` describes and implements the HAWK CHUA pages (circuit/noise, ENV, FX, ARP, KARMA/SEQ, MIDI and tape). It does not yet expose the ORCH engine's four parts, 16-voice pool, Tonnetz lanes or per-part envelope API. Do not relabel the old controls and silently reinterpret saved HAWK CHUA presets.

## Simple page model

Reuse the existing page buttons, four encoders, SELECT, PRESETS, PLAY and SAVE. Do not add a new menu system or nested modal navigation.

| Page | Four encoder jobs | Screen content |
|---|---|---|
| ORCH HOME | 1 select part; 2 instrument; 3 register; 4 part level | Four compact part rows: Bass, Cello, Viola, Violin; instrument name, register and live voice meter (0–4) |
| PART | 1 part; 2 section position/pan; 3 range low; 4 range high | Selected part, playable range and section placement |
| ENVELOPE | 1 attack; 2 decay; 3 sustain; 4 release | Profile-aware envelope curve and readable time/level values; Hold is a secondary SELECT action |
| PERFORMANCE | 1 expression; 2 excitation; 3 articulation; 4 realism | CC11 and CC2 remain independent; articulation probability/density default to zero |
| TONNETZ | 1 lane; 2 P/L/R/HOLD step; 3 velocity; 4 gate | Four fixed bass/tenor/alto/soprano lanes with their assigned part and register |
| SPACE | 1 room; 2 decay; 3 damping; 4 wet | One shared stereo space bus and a dry/wet meter |

The PRESETS encoder continues to load a complete scene. PLAY remains transport. SAVE remains explicit. The initial ORCH HOME screen should show voice pressure and voice-steal count without requiring a diagnostics page.

## Native LCD renderer status

The first ORCH-only renderer now lives in `firmware/src/orch_ui.c` and is included by `ui.c` only when `FELUCCA_ORCH=1`. The legacy HAWK CHUA draw path remains the compile-time fallback when the flag is zero.

Current renderer routes the existing page IDs to the six visual scenes without changing the physical key scanner:
- HOME / page 0 → ORCH HOME
- EDIT / page 11 → PART
- ENV / page 1 → ENVELOPE
- LFO / page 8 → PERFORMANCE
- SEQ / page 9 and ARP / page 6 → TONNETZ
- FX / page 2 → SPACE
- GLO / page 7 remains the existing MIDI page

This is deliberately a rendering milestone, not a completed interaction milestone. The page visuals use the native 240×124 canvas and existing LCD drawing primitives. HOME reads allocator telemetry; ENVELOPE reads the selected part's envelope. The first encoder actions are now live in the main-loop dispatcher: HOME selects a part and cycles its instrument; PART selects a part and cycles its instrument; ENVELOPE edits the selected part's ADSR through the public envelope API; PERFORMANCE edits CC11 expression and CC2 excitation and selects the part. The stage-range graphic reads the selected instrument profile and performance meters follow the UI values. Remaining work: instrument preset naming/persistence, section range/pan, articulation/realism, Tonnetz lane/path/ARP focus, shared room parameters/sends, scene save/load and full input/LED polish. Do not treat this as a finished playable ORCH UI.

The renderer is main-loop display code only. It does not run in the audio callback and does not write engine structures. Build with `FELUCCA_ORCH=1` to compile the ORCH page path; build with `FELUCCA_ORCH=0` to retain the legacy renderer. A complete target build and LCD/hardware review are still required before installation.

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
