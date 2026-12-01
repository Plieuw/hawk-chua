# BLE MIDI for the standalone Felucca build

Status: integration research / implementation plan. This branch is intentionally separate from `main`.
No BLE code is enabled yet.

## Target

Add optional Bluetooth Low Energy MIDI to the standalone Felucca build of Hawk-Chua. Do not target the FM1 Open build. USB-MIDI, TRS MIDI, the updater, the audio engine and the existing panel workflow must keep working when BLE is disabled.

## What the current Hawk-Chua code tells us

- `firmware/src/felucca.c` is the unity-build entry point. It includes `core.h`, `usb.c`, optional `midi_uart.c`, `keys.c`, `audio.c` and `main.c` in a deliberate order.
- `usb.c` services USB-MIDI from `usb_poll()`, called by the TIMER5 ISR.
- `midi_uart.c` parses TRS MIDI and calls the same `midi_enqueue()` path as USB. It is also polled from TIMER5.
- `keys.c` consumes the common MIDI input queue in the audio-block path. This is the right place to preserve Hawk-Chua's existing channel filtering, note ownership, sustain, ARP/KARMA and MIDI clock behavior.
- `main.c` currently schedules USB polling at 2 kHz and TRS polling at 2 kHz, deferring both while the audio interrupt is active. BLE must not add lengthy work to this ISR.

## Reference implementation findings

### FOMA

FOMA's Felucca platform implementation is the closest integration example:
- `platform/bt.c` contains the BLE MIDI queues, timestamp handling, connection-state handling and transfer into the platform MIDI queue.
- `platform/ble/ble_stack.c` is the unity-build wrapper for the Optimist BLE stack.
- `platform/ble/ble_hw_wl82.c` is the WL82 baseband driver.
- `platform/hal/fm1_ble.h`, `fm1_ble_rf.h`, `fm1_rf_cal.h` and the RF start-up tables provide the chip-specific radio interface and initialization.
- FOMA documents a roughly 30 KiB code / 6 KiB RAM cost for its Bluetooth option. This is a reference estimate, not a measured Hawk-Chua cost.

FOMA's model is useful, but its API/platform glue is not drop-in code for Hawk-Chua.

### fm1-base

`device/bt_own.c` uses the Optimist stack with the Felucca-BSP radio interface. Its documented design runs the link layer in the radio event/RX interrupts and communicates with the rest of the firmware through single-producer rings. Its BLE stack documentation describes the driver contract, peripheral operation, MIDI packet handling and optional central role.

### Licensing

The Optimist stack and Felucca-BSP radio drivers are documented by the references as GPL-3.0-only OR MPL-2.0. That is compatible with this repository's GPL-3.0-only licensing when used under GPL-3.0-only, provided the required notices are retained. The captured radio initialization tables have a separate Apache-2.0 provenance and must retain their notices and license text if copied. Do not copy closed JieLi binary libraries or Hortator's vendor-library integration into this branch.

## Proposed architecture

1. Keep BLE optional behind a build flag (initially `FELUCCA_BLE=0` by default).
2. Add the BLE stack and WL82 driver as a separately included unity-build component. Keep all register access in `firmware/hal/`, consistent with Hawk-Chua's house rules.
3. Give the BLE interrupt handlers a priority below the audio and TIMER5 interrupts. Do not run scans, connection management, flash writes or blocking work in the audio ISR.
4. Have the BLE IRQ side write incoming MIDI events to a bounded single-producer ring. Transfer a bounded number of events into Hawk-Chua's existing `midi_enqueue()` queue from the normal TIMER5 service path.
5. Preserve BLE-MIDI timestamps for MIDI Clock / Start / Continue / Stop. Avoid treating timestamped clock events as ordinary untimed note messages.
6. Add outgoing MIDI from Hawk-Chua's existing MIDI output path to a separate BLE TX ring. BLE sends are drained by the BLE stack, not by the audio renderer.
7. Track notes held by the BLE peer. On disconnect, enqueue note-offs (or an equivalent source-specific release) so a lost link cannot leave notes sounding.
8. Add a visible enable/connection setting only after the transport is stable. Default must remain OFF; radio initialization can affect audio timing.
9. Keep the existing USB and TRS routes unchanged and test the no-BLE build for regression.

## Implementation gates

- Verify the exact radio register/HAL definitions and interrupt-vector ownership in this Hawk-Chua checkout before importing the driver.
- Verify RAM, code-size and stack usage with the actual Hawk-Chua linker map. FOMA's published cost is only an estimate.
- Verify RF startup and calibration on real FM-1 hardware; a successful compile is not proof of radio operation.
- Test BLE connect/disconnect, repeated reconnect, MIDI notes, velocity, channels, CC, pitch bend, clock/transport, outbound MIDI, queue overflow and note release.
- Run the existing host tests and firmware build with BLE both OFF and ON. Check audio underruns and timer lateness under BLE traffic.

## Current state

This commit records the source comparison and integration boundary only. It does not claim that BLE works yet and does not change the default firmware build.
