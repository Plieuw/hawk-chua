# BLE MIDI for the standalone Felucca build

Status: integration research / implementation plan. This branch is intentionally separate from `main`.
No BLE code is enabled yet.

## Target

Add optional Bluetooth Low Energy MIDI to the standalone Felucca build of Hawk-Chua. Do not target the FM1 Open build. USB-MIDI, TRS MIDI, the updater, the audio engine and the existing panel workflow must keep working when BLE is disabled.

## What the current Hawk-Chua code tells us

- `firmware/src/felucca.c` is the unity-build entry point. It includes `core.h`, `usb.c`, optional `midi_uart.c`, `keys.c`, `audio.c` and `main.c` in a deliberate order.
- `usb.c` services USB-MIDI from `usb_poll()`, called by the TIMER5 ISR.
- `midi_uart.c` parses TRS MIDI. Both transports write USB-MIDI-style packets to the common `midi_in_q` ring, with a source/cable marker. `keys.c` drains this ring once per audio block.
- The common input queue is the correct integration boundary for BLE notes and channel messages. However, MIDI realtime clock is currently consumed by `keys.c` as an untimed event; BLE-MIDI timestamps need a separate timing hand-off if clock jitter is to be preserved.
- `main.c` schedules USB and TRS service from TIMER5 and defers the polling while audio is active. The BLE stack must not add lengthy work to TIMER5 or the audio ISR.
- The FM1 interrupt HAL currently names ALNK0 (audio) and TIMER5, but does not yet expose the BLE radio IRQ 45 / 29. Adding those vectors must preserve the fatal-vector setup and top-vector write guard.

## Reference implementation findings

### FOMA

FOMA's Felucca platform implementation is the closest integration example:
- `platform/bt.c` contains BLE MIDI queues, timestamp handling, connection-state handling and transfer into its platform MIDI queue.
- `platform/ble/ble_stack.c` is the unity-build wrapper for the Optimist BLE stack.
- `platform/ble/ble_hw_wl82.c` is the WL82 baseband driver.
- `platform/hal/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_rf_cal.h` and the RF start-up tables provide the chip-specific radio interface and initialization.
- FOMA documents a roughly 30 KiB code / 6 KiB RAM cost for its Bluetooth option. This is a reference estimate, not a measured Hawk-Chua cost.

**Critical hardware caveat:** the fetched FOMA source itself says the radio analog-side initialization has not been validated on a real FM1. Its RF startup notes explicitly list hardware TODOs, including an omitted window-D read-back/calibration sequence and unknown trim effects. The FOMA glue also pauses audio around radio startup because its timed initialization can otherwise conflict with audio. Its comments describe prior startup failures / hangs with some calibration paths. Therefore FOMA is a valuable code and architecture reference, but not proof that its radio driver is safe or reliable on Hawk-Chua hardware.

### fm1-base

`device/bt_own.c` uses the Optimist stack with the Felucca-BSP radio interface. Its documented design runs the link layer in the radio event/RX interrupts and communicates with the rest of the firmware through single-producer rings. It is a useful reference for the stack API and queue design, not a substitute for validating the radio analog initialization.

### Licensing

The Optimist stack and Felucca-BSP radio drivers are documented by the references as GPL-3.0-only OR MPL-2.0. That is compatible with this repository's GPL-3.0-only licensing when used under GPL-3.0-only, provided the required notices are retained. The captured radio initialization tables have a separate Apache-2.0 provenance and must retain their notices and license text if copied. Do not copy closed JieLi binary libraries or Hortator's vendor-library integration into this branch.

## Proposed architecture

1. Keep BLE optional behind a build flag (initially `FELUCCA_BLE=0` by default).
2. Add the Optimist protocol stack separately from the WL82 radio driver. Do not enable the real radio driver until its analog initialization is validated on real FM1 hardware.
3. Keep all register access in `firmware/hal/`, consistent with Hawk-Chua's house rules.
4. Give BLE interrupt handlers a priority below the audio and TIMER5 interrupts. Confirm exact vector priorities and interrupt-controller behavior before enabling IRQ 45 / 29.
5. Have BLE IRQ handlers write to bounded single-producer rings. Transfer a bounded number of events into the existing MIDI input queue from a safe TIMER5 service point.
6. Preserve BLE-MIDI timestamps for MIDI Clock / Start / Continue / Stop. The existing untimed realtime path is insufficient for accurate BLE clock; add a separate timestamped clock hand-off rather than silently discarding timing data.
7. Add outgoing MIDI from Hawk-Chua's existing MIDI output path to a separate BLE TX ring. BLE sends are drained by the BLE stack, not by the audio renderer.
8. Track notes held by the BLE peer. On disconnect, enqueue note-offs or a source-specific release so a lost link cannot leave notes sounding.
9. Do not write flash, perform scans, or run connection management in audio or radio interrupt context.
10. Add a visible enable/connection setting only after the transport is stable. Default must remain OFF.
11. Keep USB and TRS routes unchanged and test the no-BLE build for regression.

## Implementation gates

- Validate the radio analog startup and calibration on real FM1 hardware before making BLE available in a user-facing build. Emulator results and a successful compile are not sufficient.
- Verify the exact radio register/HAL definitions and interrupt-vector ownership in this Hawk-Chua checkout before importing the driver.
- Verify RAM, code-size and stack usage with the actual Hawk-Chua linker map. FOMA's published cost is only a reference estimate.
- Test BLE connect/disconnect, repeated reconnect, MIDI notes, velocity, channels, CC, pitch bend, clock/transport, outbound MIDI, queue overflow and note release.
- Run the existing host tests and firmware build with BLE both OFF and ON. Check audio underruns and timer lateness under BLE traffic.
- Keep a known-good USB/TRS-only firmware package available for recovery.

## Current state

This branch currently contains research and an integration plan only. No BLE radio code has been imported, no BLE option is enabled, and no BLE firmware has been built or tested. The next safe coding step is to port and compile the protocol stack against a stub radio backend first; real RF initialization remains gated on hardware validation.


## Application adapter (compile/test stage)

`firmware/src/ble_app.c` now provides the firmware-side BLE-MIDI callbacks:
- RX callbacks copy decoded USB-MIDI event packets and a mapped 13-bit BLE timestamp into a bounded 64-event ring.
- TIMER5 drains that ring into the shared Felucca MIDI input queue as source 3. USB (source 1) and TRS (source 2) paths are unchanged.
- Note-on state is tracked per channel/note. When the BLE connection/notification state drops, matching note-offs are queued to prevent stuck notes.
- The audio-side MIDI output hook has a bounded TX ring for the BLE stack to consume; no radio work is done in the audio ISR.
- Queue overflow is counted locally; RX overflow drops new BLE events rather than blocking an interrupt. If the shared Felucca MIDI queue itself overflows, the existing global MIDI overflow recovery releases active notes.

The adapter is currently included only in the `FELUCCA_BLE_STUB=1` build. It is not enabled in the normal firmware and cannot receive or transmit real BLE packets until the WL82 radio backend, IRQ routing, initialization and user enable control have been validated and integrated.

The timestamp mapping is retained in `midi_in_ms` on the shared queue. The current Hawk-Chua arpeggiator consumes realtime messages in its existing path; end-to-end clock phase validation remains a later hardware/integration test.
