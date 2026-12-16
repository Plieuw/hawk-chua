# ORCH FM1 test beta 0.2.0

**Branch:** `orch/beta-0.2.0`  
**Base:** `orch/first-engine`  
**Build mode:** `FELUCCA_ORCH=1`  
**Purpose:** test the six-page ORCH control surface and one shared stereo room on real FM1 hardware.

## Included in this beta candidate

- Six native 240×124 ORCH pages remain behind the ORCH build guard: HOME, PART, ENVELOPE, PERFORMANCE, TONNETZ and SPACE. The legacy HAWK CHUA UI is retained when `FELUCCA_ORCH=0`.
- HOME: four-part overview, instrument selection, octave register shift and CC11 part level.
- PART: per-part stage pan and playable low/high note range.
- ENVELOPE: per-part ADSR.
- PERFORMANCE: live CC11, CC2 excitation, ornament probability and density.
- TONNETZ/SEQ: P/L/R/HOLD path, velocity and gate, plus SELECT-switched lane mask and per-lane register editing.
- ARP: ornament probability/density and staccato/spiccato gates; ornament probability/density remain zero by default.
- SPACE: one shared fixed-point stereo Schroeder room, with room/decay/damping/wet controls plus SELECT-switched bass/cello/viola/violin send controls.
- Public getters/setters for expression, pressure, pan and shared-room parameters.
- Host tests link the shared room into the ORCH engine test and assert its static state remains below a 16 KiB budget. The compact stereo delay storage is 13,600 bytes (plus bounded metadata).

## Architecture constraints

- The shared room is the only ORCH FX stage. No chorus, harmonizer, delay rack, per-part inserts or per-voice FX were added.
- The room is one static instance shared by all four parts. Section sends feed the same stereo return.
- Feedback and damping coefficients are calculated when room parameters change; the per-sample room loop contains no coefficient divisions. Delay lines are deliberately compacted for the FM1 RAM ceiling: four combs per channel use 541/587/631/673-sample bases and two allpasses use 271/211-sample bases, with the original 0.75–1.0 room scaling retained.
- UI drawing and parameter changes remain in the main loop; the audio callback performs only bounded fixed-point rendering.
- The renderer still uses the HAWK CHUA ORCH prototype engine on this integration branch. It is not yet a full source-level replacement with every module from canonical `Plieuw/orch:fm1-integration`.

## Required validation before installation

1. GitHub Actions target build and all host tests must pass.
2. Inspect the linker map and confirm the room's 13,600-byte delay arrays fit in the intended memory region with adequate RAM headroom.
3. Measure worst-case audio-block CPU and DMA timing with 16 active voices and the room enabled.
4. Check note-off, dense Tonnetz/ARP bursts and voice allocation.
5. Check all six LCD pages, encoder direction/range, section pan and room controls on the physical FM1.
6. Listen for clipping, unstable feedback, room tail buildup and loss of transient clarity.

A GitHub Actions `.fwsc` artifact is a **test image**, not proof of safe hardware operation. Do not install until the target build succeeds; test with recovery access available. This branch does not publish or replace the stable installer/release.

## ORCH-only legacy modulation removal

The ORCH build no longer runs the HAWK CHUA synth's unused parameter-modulation path:
- MIDI CC1 mod-wheel routing is ignored in ORCH; CC11 Expression and CC2 instrument excitation remain active.
- Legacy MOD ENV, FREE EG/LFO, mod-wheel automation and tape-FX block processing are not called from the ORCH audio-block path.
- Legacy tape FX is not initialized in ORCH.
- The ORCH button map exposes ENVELOPE, PERFORMANCE and the single shared SPACE page; MOD ENV, MOD FX, FREE EG/LFO and tape pages are not reachable. REC is intentionally disabled.
- The legacy HAWK CHUA build with FELUCCA_ORCH=0 retains its original modulation and tape behavior.

This removes unused modulation behavior from the ORCH runtime path without deleting the independent HAWK CHUA implementation or changing the orchestra's instrument excitation, ADSR, Tonnetz, articulation or section controls.
