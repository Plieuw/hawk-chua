# ORCH on FM1 Open

ORCH is the FM-1's CPU-efficient playable orchestra. This target uses M-VAVE's official [FM1 Open SDK](https://github.com/m-vave/fm1_open) for the hardware platform and connectivity.

## Kept platform services

- USB-MIDI input and output
- TRS/DIN MIDI input and output
- Bluetooth LE MIDI input and output
- MIDI clock, transport and SysEx support
- FM1 Open audio output, panel, display, flash and official recovery/update path

The Open SDK owns the transports. ORCH owns sound generation, orchestral parts, articulation, Tonnetz, sequence/ARP and the six-page UI. The former Chua page navigation is bypassed: the panel exposes the six ORCH pages plus the dedicated MIDI/transport page. The former Chua oscillator, noise instruments, resonator/shimmer synth effects, legacy synth preset banks and tape recorder are not part of the ORCH sound path. Reverb remains the only effects layer in the orchestra design.

## Build and installation

The firmware app and its checked runtime payload are packaged separately because the FM1 Open application partition is limited. The installer writes the app first and the matching ORCH runtime payload second. The payload is tied to the exact firmware build ID.

- Installer: `https://plieuw.github.io/hawk-chua/open/`
- Build: `python3 open/tools/build_open.py open ~/.jieli/toolchain --out open/build/orch-open.fwsc`
- Runtime payload: `open/build/orch-engine-data.bin`
- Host integration tests: `sh open/tests/run_tests.sh`

Do not install a runtime payload from a different firmware build. The device validates the build ID and CRC before starting the engine.

## Source layout

| Path | Role |
|---|---|
| `app/hc_open.c` | FM1 Open single-translation-unit app |
| `app/hc_midi.c` | USB, TRS and BLE-MIDI transport adapter |
| `app/hc_sdk.c` | FM1 Open SDK callbacks, boot and recovery |
| `app/hc_audio.c` | SDK audio callback into ORCH |
| `app/hc_data.c` | Checked ORCH runtime payload storage and upload |
| `../firmware/src/orch_*.c` | ORCH engine, Tonnetz, ARP, sequence |
| `../firmware/src/keys.c` | Hardware-key and MIDI event adapter |
| `../firmware/src/orch_ui.c` | Six-page ORCH UI renderer |
| `../firmware/src/ui.c` | FM1 panel/input bridge and MIDI configuration page |

The `hc_` source prefix remains as an internal platform-adapter namespace; it no longer denotes the Hawk Chua instrument engine.

## Verification status

Host integration tests cover audio generation and MIDI input/output over USB, TRS and BLE, UI rendering, data validation and sanitizers. A successful host test is not a substitute for testing on a physical FM-1. The target firmware build and hardware test status are reported by the branch's Actions runs.
