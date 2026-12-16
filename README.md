# ORCH — FM-1 orchestral firmware

ORCH turns the M-VAVE FM-1 into a CPU-conscious, playable orchestral instrument. This branch targets the official FM1 Open platform so the orchestra can retain the device's native connectivity.

## Firmware target

- **Audio engine:** ORCH orchestral parts, instrument families, articulation and shared reverb.
- **Musical system:** Tonnetz, sequence and ARP, conductor phrasing and section/player control.
- **MIDI:** USB-MIDI, TRS-MIDI, Bluetooth LE-MIDI, MIDI clock, program changes and SysEx.
- **UI:** six ORCH pages plus the MIDI/transport page.
- **Platform:** M-VAVE FM1 Open SDK, including display, panel, flash and recovery/update support.

The Hawk Chua oscillator and its dedicated noise, resonator, shimmer, modulation and tape sound paths are not used by the ORCH audio renderer. The ORCH build routes audio directly through the ORCH engine. Legacy platform glue is retained only where the Open SDK and existing MIDI/panel bridge still depend on it.

## Build and verification

See [open/README.md](open/README.md) for the FM1 Open build and installer. Host tests cover ORCH rendering, USB/TRS/BLE-MIDI input and output, UI navigation, payload integrity and sanitizers. A host test is not a hardware test; do not assume the firmware has been tested on a physical FM-1 unless a hardware test is explicitly recorded.

## Repository layout

- `firmware/src/orch_*.c`: ORCH engine and hardware UI bridge.
- `firmware/src/keys.c`: MIDI and key event adapter.
- `open/app/`: FM1 Open SDK platform adapter, BLE/USB/TRS MIDI and runtime payload.
- `open/tools/`: target builder and installer packaging.
- `docs/ORCH_*.md`: engine, articulation, MIDI and UI design notes.
