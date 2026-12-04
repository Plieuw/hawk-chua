# BLE MIDI for the standalone Felucca build

Status: experimental WL82 BLE backend, BLE-MIDI protocol stack, Device/Host lifecycle and UI are present on this branch. The real-radio and runtime configurations compile in CI, but the RF analog startup sequence and complete MIDI behavior have not yet passed physical FM1 validation. This branch is intentionally separate from `main`.
The runtime build defaults to BLE Off; radio initialization is deferred until the user explicitly selects Device or Host. Historical notes below are retained for design traceability; the authoritative status and remaining gates are at the end of this document.


## READ FIRST: status and lessons, 2026-12-03 (for people and AI agents)

The sections below this one are the history of the port (2026-12-01); where they disagree with this section, this
section is right. Branch `beta/2.1.8`; not on `main`; on the user's FM-1 BLE starts and runs (Device mode, with and
without USB), the clock between two FM-1s is in test.

### What works, what it took
BLE MIDI (Off / Device / Host on the GLO page BLE MIDI, page 21; Off at every boot, not saved) runs on an FM-1 only
because the radio's start-up (`ble_app_radio_start`, `firmware/src/ble_app.c`) now does, in this order:
1. attaches the two WL82 interrupt vectors (first enable only);
2. **raises the chip's supplies to M-VAVE's own levels** (`hal/fm1_power.h`, from felucca-bsp / SIDOU, MPL-2.0,
   unchanged): VDC14 to 7 (1.60 V), SYSVDD to 15 (1.38 V), the 1.3 V supply onto its DC-DC, VDDIO 3.2 V, interrupts
   off. The boot loader leaves 3 (1.40 V) and 11 (1.26 V); M-VAVE's V15 raises them as it starts; the always-on P33
   keeps whatever ran last, so an FM-1 that has not run V15 lately is at the boot loader's levels. There, under the
   radio's calibration current, **flash and SRAM reads come back wrong**: the crash is wherever the CPU happened
   to be. Source: SIDOU's `docs/design-notes.md` ("The stock power setup before the radio", 2026-11-07);
3. measures the radio's calibration (`fm1_rf_cal_on = 1`), with the interrupts on and the audio running, exactly as
   fm1-base and SIDOU do on FM-1s.

### Dead ends (do not repeat)
Every one was a guess at a software cause for what was a supply problem. Five crash photos, five places: each
"fix" only moved the crash.
- `fm1_rf_cal_on = 2` (FOMA's: the VCO bands measured, the rest of record 187 from `ba_trims.x187`, which is all
  zeros): ran without USB, crashed with USB in or just after an install.
- Stopping the audio around the start-up (FOMA's `ble_app_audio_hold`): a misaligned store in `synth_render_` after.
- Holding every interrupt for the whole start-up: the calibration needs them; the FM-1 froze.
- Setting M-VAVE's 360 MHz clock first (`fm1_clock_stock`): froze at once. SIDOU does not do it either (the SDK's
  SPL leaves 360 MHz).
- The unit's stored calibration from stock V15's VM (0x0E8000, `ble_vm.c`): not needed once the supplies were right.

### How to read a CRASH screen (debug.yml)
The screen (main.c `fm1_fault`): vec, pc, emu, dbg, rets, rete, retx, sp, four ETM branch addresses, uptime s,
then P(page) S(main-loop stage: 1 ui_input, 2 ui_leds, ...) A(1: in the audio interrupt) C(core 1 on) K L U(cpu %).
Map addresses with `gh workflow run debug -f crash_addrs="..." -f build_env="FELUCCA_BLE_RUNTIME=1
FELUCCA_BLE_CENTRAL=3" -f version="v0.1-<sha>-ble-runtime"` (the version string as the crashed build had it: the
same layout; the job prints `image N B`, compare it with the build's). A PC at a tiny address, a fetch from RAM
code that never runs there, a misaligned access in plain code: suspect the supplies / the flash path first.
A CRASH screen with only its title: the report's own code could not be read either.

### Two FM-1s on one clock (SYNC)
- Bluetooth carries only the clock and transport (F8 FA FB FC; `usb.c midi_out_event`) and SEQ's NOTE QUANT / ROOT
  (CC 102 / 103 on the TX channel, `arp.c clk_share`), from the FM-1 on CLOCK INTERNAL; no notes. The clock goes
  out over Bluetooth even with USB OUT off.
- A received clock is played at its sender's BLE-MIDI time + `BA_PLAYOUT_MS` (15 ms; `ble_app_when`): a constant
  delay, no jitter (as BLE-MIDI's timestamps are meant to be used).
- The sender plays its own ARP and KARMA notes late by SYNC (`arp.c gen_play`: a queue of note events, sounded by
  `arp_block`; the keys played by hand stay at once), only while a link is up and it sends the clock. (A 40 ms
  audio delay line was tried first: the pool's 8 KB headroom check refused its 7 KB.) SYNC = half the shortest of the last eight ping round
  trips (CC 104 out, CC 105 back: any HAWK CHUA answers) + 15 ms when the follower is a HAWK CHUA ("MEAS"); else
  the measured wait of a clock for the radio (`ble_app_midi_pop`) + 5 ms ("EST"); + the user's offset (knob 2 in
  DEVICE, -20..+30 ms, saved in the settings, version 33).

### The first to PLAY leads the tempo (arp.c: clk_follow_*)

Both FM-1s on CLOCK INTERNAL: the one that plays sends START and the clock (and SEQ's NOTE QUANT and ROOT); the
other, not playing when that clock comes in, follows it (sys.clk_int 0 for the while, clk_follow set, settings
still save INTERNAL) and its PLAY joins on that clock. The leader's STOP or 1 s without clock hands it back:
INTERNAL at the tempo followed (sys.arp_bpm), and if it plays on it leads now. CLOCK EXTERNAL chosen by hand
works as before. Untested on hardware (2026-12-04).

### ON: two FM-1s link by themselves (ble_app.c: BLE_APP_AUTO, ble_app_auto_task)

KNOB 1 goes OFF, ON, DEVICE, HOST. ON is a DEVICE most of the time (phones and computers find it) and every
1.8-2.8 s a HOST for 1.2 s, looking for another FM-1 (BLE_KIND_FM1). Two that see each other: the lower address
connects, the higher stays a DEVICE for 15 s to be found. Linked, the phases wait; lost, they start again. It
switches roles with ble_app_set_role, the same path as turning KNOB 1 by hand. Untested on hardware (2026-12-04):
if the role switching every few seconds makes the radio unstable, lengthen the phases before anything else.

### The guide on screen (ui.c: ble_guide, draw_ble, ble_popup)

The BLE page's picture is a card with the next step for the link's state (OFF: what DEVICE and HOST are; DEVICE:
the name it is seen as, `ble_app_name`; HOST: searching, found, connecting; linked: who leads the clock; failed).
On any page a card shows for 3 s when the link comes up, is lost or fails. HOST picks the likeliest device itself
(an FM-1 with this firmware, "Optimist "/"FM-1 " as ble_scan.c's BLE_KIND_FM1, else the strongest) until KNOB 3
picks one; it never connects by itself (HOST's own reconnect to the last chosen peer stays as it was). Screens:
tests/ui_shot.c, `q_ble_*`.

### Rules that still hold
- CLAUDE.md: nothing that touches the platform layer goes onto an install page untested; betas are the run's
  artifacts, installed with the installer's `?beta` page. The BLE builds are `hawk-chua-ble-runtime-*`.
- Copy proven radio code (fm1-base, SIDOU, felucca-bsp) unchanged; when something fails on the device, look first
  at what they do *around* the radio (supplies, order, interrupts), not inside it.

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

The branch contains the imported Optimist protocol stack, a no-radio stub backend, and a firmware-side MIDI adapter. CI has passed the BLE stub compile check and the ordinary Felucca build for the adapter commit; the full workflow's host tests and packaging were still running at the last status check. This validates compilation only: there is no real BLE radio backend, no advertising or pairing, and no hardware test. The normal firmware still defaults to BLE OFF.


## Application adapter (compile/test stage)

`firmware/src/ble_app.c` now provides the firmware-side BLE-MIDI callbacks:
- RX callbacks copy decoded USB-MIDI event packets and a mapped 13-bit BLE timestamp into a bounded 64-event ring.
- TIMER5 drains that ring into the shared Felucca MIDI input queue as source 3. USB (source 1) and TRS (source 2) paths are unchanged.
- Note-on state is tracked per channel/note. When the BLE connection/notification state drops, matching note-offs are queued to prevent stuck notes.
- The audio-side MIDI output hook has a bounded TX ring for the BLE stack to consume; no radio work is done in the audio ISR.
- Queue overflow is counted locally; RX overflow drops new BLE events rather than blocking an interrupt. If the shared Felucca MIDI queue itself overflows, the existing global MIDI overflow recovery releases active notes.

The adapter is currently included only in the `FELUCCA_BLE_STUB=1` build. It is not enabled in the normal firmware and cannot receive or transmit real BLE packets until the WL82 radio backend, IRQ routing, initialization and user enable control have been validated and integrated.

The adapter maps incoming 13-bit BLE timestamps and stores the mapped millisecond value in `midi_in_ms`. However, `keys.c` currently consumes realtime messages through `arp_midi_rt(status)` and does not read `midi_in_ms`. Thus MIDI Clock / Start / Continue / Stop are routed, but the original BLE event timing is not yet applied to the arpeggiator. Do not describe BLE clock as phase-accurate until a timestamp-aware clock hand-off is implemented and tested. The FOMA reference uses a hardware-tick timestamp and a dedicated `clock_in(...)` path; Hawk-Chua does not currently have that same timestamp-aware clock API.


## WL82 hardware review (not yet ported)

The FOMA reference keeps the radio-independent Optimist stack separate from the WL82 baseband driver. The driver owns two hardware interrupt paths: BLE event IRQ 45 and BLE RX IRQ 29. FOMA attaches both at priority 2, below audio and TIMER5, and services TX from the RX interrupt path. This priority and ownership model must be checked against Hawk-Chua's existing IRQ table before any vectors are attached.

The reference's radio bring-up is deliberately deferred until Bluetooth is first enabled; it pauses audio around the timed RF startup sequence. The accompanying FM1 HAL notes explicitly mark the window-D read-back/calibration sequence as incomplete or unverified on hardware, and report that some RF initialization paths have hung during testing. The RF calibration header also says nothing else may drive the radio while calibration runs. Therefore the WL82 driver and RF initialization must not be copied into an enabled build yet.

Next hardware gate: verify the RF analog initialization and calibration sequence on a real FM1 with recovery firmware available; confirm IRQ vector availability, priority nesting, register ownership, startup timing, and audio restart behavior; then measure audio underruns and timer lateness during advertising and MIDI traffic. Until these gates pass, keep this branch compile-only and keep BLE disabled in the user-facing firmware.


## Baud Girl FM-1+VA: host-role reference

Reviewed the public Version 102 manual (the current release shown on the author's site). This is a useful product/behavior reference, not source code to copy: the FM-1+VA firmware is distributed as a closed-source build.

Important distinction: **Bluetooth Host** here means the FM-1 acts as the BLE Central and initiates a connection to a BLE MIDI Peripheral (for example a Bluetooth MIDI keyboard or another FM-1). It does not mean USB Host. Baud Girl's separate MIDI Hub product description mentions USB MIDI Host, but that is a different device/project.

The FM-1+VA manual describes three BT Mode choices: Off, Device and Host. Device advertises BLE MIDI so a phone/computer can connect. Host stops advertising, scans for BLE MIDI devices, lists nearby devices, connects to a selected/remembered peripheral and reconnects when it is in range. The manual describes one role at a time, so Host and Device are mutually exclusive. In Host mode the firmware receives notes, note-offs, pressure, CC, Program Change, pitch bend and transport; with Sync enabled it follows incoming MIDI clock. It also transmits its own notes, CC, pitch bend and Program Change to the connected device, and sends clock/Start/Stop/Continue according to Clock Out settings. Version 97 introduced FM-1-to-FM-1 peer clock sync; Version 102 adds broader MIDI output in Host mode.

### What this means for Hawk-Chua

The target should support the same role model, not just BLE peripheral mode:

- **Off**: radio fully off; default after install and after a fault.
- **Device**: advertise BLE MIDI; phone/tablet/computer connects to Hawk-Chua.
- **Host**: scan for BLE MIDI peripherals, show a bounded list, connect to one, remember the selected peer, and reconnect safely.
- Keep Device and Host mutually exclusive initially. Do not attempt simultaneous central + peripheral operation until the radio driver and stack are proven stable.
- Route incoming Host-mode MIDI into the same source-aware MIDI input path as USB/TRS, including notes, velocity, note-off, CC, pressure, program change, pitch bend and transport.
- Route Hawk-Chua's outgoing MIDI to the connected peer through a separate bounded TX queue. Respect channel/output settings and avoid MIDI echo loops.
- For clock sync, use timestamped clock events end-to-end. Baud Girl's documented behavior makes clear that clock input and clock output must coordinate: when externally slaved, do not send an independent clock back to the source; when the external clock disappears, define a controlled timeout/fallback to the internal tempo.
- On disconnect, release all notes owned by that BLE peer and clear its controller/clock state.
- Perform scanning, peer selection, connection setup and reconnect policy in the main/control context, never in the audio ISR. Keep BLE radio interrupt work bounded.
- Add a small status UI: Off / Advertising / Scanning / Connecting / Connected / Not MIDI / Not paired / Error, with explicit disconnect/forget action.

### FOMA stack feasibility

The FOMA reference already contains the central-role building blocks in addition to peripheral advertising: BLE_CENTRAL, ble_scan, ble_central_connect, ble_gattc.c, and ble_central.c. Its platform/bt.c documents a central role that can connect to a controller or another FM-1, with one link at a time and no pairing. The stack source includes the scan parser/table and GATT client. This is strong evidence that the protocol stack direction can support a Host mode, but it does not validate the WL82 radio initialization or prove compatibility with every paired/secured BLE MIDI peripheral.

**Implementation choice:** first finish and test the peripheral-only path and timestamp-aware MIDI clock. Then enable central scanning/connection as a separate phase using the existing FOMA central components, with one peer and no simultaneous roles. Pairing/bonding and multiple peers remain out of scope until the no-pairing central mode works reliably on real FM1 hardware.


## Implementation plan and acceptance gates (updated 2026-12-01)

The implementation is deliberately split into stages. A compile-only success must never be presented as working Bluetooth on the physical FM1.

### Stage 0 — keep the experiment isolated
- [x] Work on `feature/ble-midi-felucca`, not `main`.
- [x] Keep the draft PR open; do not merge without explicit approval.
- [x] Default normal firmware to BLE disabled.
- [x] Import the Optimist protocol stack with upstream license headers.
- [x] Add a no-radio stub so the protocol stack can be compile-checked without touching WL82 hardware.

**Exit condition:** normal Felucca build remains unchanged when the BLE flag is off; stub build compiles; no claim of radio functionality.

### Stage 1 — harden the firmware MIDI adapter
- [x] Verify the adapter callback signatures against FOMA's `platform/bt.c` and Optimist `ble_midi.h`: `ble_app_midi_peek`, `ble_app_midi_pop`, `ble_app_midi_in`, and `ble_app_state`.
- [x] Keep BLE RX/TX in fixed-size 64-entry rings and preserve the decoded USB-MIDI packet representation.
- [x] Bound TIMER5 RX work to eight MIDI events per poll.
- [x] Spread disconnect note-offs across polls: at most 32 note slots scanned and eight note-offs queued per poll. This avoids a 2,048-note worst-case burst in one higher-priority interrupt.
- [ ] Verify the SPSC memory-ordering assumptions on the target compiler/CPU and check the queue counters for wraparound behavior.
- [ ] Add host-side tests for packet routing, ring full/empty, timestamp wrap at 8191 -> 0, note-on velocity zero, and disconnect release over multiple polls.
- [ ] Confirm the shared MIDI queue overflow path safely clears notes without corrupting other MIDI sources.

**Important source audit:** FOMA's reference uses a hardware-tick timestamp and calls a dedicated timestamp-aware `clock_in(...)` path for BLE clock. Hawk-Chua currently stores mapped milliseconds in `midi_in_ms`, but `keys.c` calls `arp_midi_rt(status)` without consuming that timestamp. Clock/Start/Continue/Stop are therefore routed but are not yet phase-accurate. Do not mark clock sync complete until the timestamp-aware clock API is implemented and measured.

### Stage 2 — complete the peripheral protocol path (still no physical radio)
- [ ] Confirm the Optimist peripheral configuration and BLE-MIDI service/characteristic setup used by the exact imported stack revision.
- [ ] Connect the stack's notification/indication output to the bounded TX ring and verify packet timestamp ordering.
- [ ] Test decoded incoming notes, note-offs, velocity, CC, channel pressure, poly pressure, program change, pitch bend, and realtime transport.
- [ ] Test outgoing notes and controller events; prevent MIDI echo loops and ensure the source/channel routing policy is explicit.
- [ ] Implement timestamp-aware clock handoff, external-clock ownership, timeout, and internal-clock fallback.
- [ ] Add a testable connection-state transition model: Off, Advertising, Connected, Disconnecting, Error.

**Exit condition:** protocol-level tests pass with a deterministic fake radio backend. This is still not a flashable BLE feature.

### Stage 3 — WL82 hardware feasibility and safe bring-up
- [ ] Audit Hawk-Chua's interrupt vector table and top-vector guard for IRQ 45 and IRQ 29.
- [ ] Confirm exact interrupt priorities and nesting against audio and TIMER5; keep radio handlers lower priority and strictly bounded.
- [ ] Reconcile the FOMA radio driver and calibration source revisions, preserving all license notices.
- [ ] Resolve the documented RF window-D read-back/calibration gap and unknown trim behavior before using those routines.
- [ ] Establish a known-good Felucca recovery path and a tested USB/TRS-only firmware image before first radio initialization.
- [ ] Bring up the radio in a diagnostic-only test build with audio stopped/restarted under watchdog supervision; measure startup time and failure modes.
- [ ] Measure RF receive/transmit reliability, TIMER5 lateness, audio underruns, RAM use, stack use, and linker-map code size.

**Exit condition:** repeatable cold boot, radio startup, shutdown/restart, and sustained BLE traffic on real FM1 hardware without audio or watchdog regressions. Until then, do not enable the radio in a user-facing build.

### Stage 4 — BLE MIDI Device mode
- [ ] Add an explicit user setting for Off / Device, default Off.
- [ ] Advertise the standard BLE-MIDI service and verify discovery/connection from iOS, Android, macOS, and Windows where available.
- [ ] Validate incoming and outgoing MIDI, disconnect note release, repeated reconnect, and coexistence with USB/TRS.
- [ ] Ensure radio failure returns safely to Off and never blocks normal firmware boot.

**Exit condition:** stable peripheral mode on the physical FM1, with a known recovery image and no regression to existing USB/TRS MIDI.

### Stage 5 — BLE MIDI Host mode (Central)
- [ ] Enable the existing FOMA/Optimist central components only after Device mode is stable.
- [ ] Initially support one connection, one role at a time, and no pairing/bonding.
- [ ] Scan and filter for the BLE-MIDI service UUID; show a bounded list of discovered peripherals.
- [ ] Add explicit connect, disconnect, forget, and safe reconnect behavior; do not reconnect-loop on a device that requires pairing.
- [ ] Route received and transmitted MIDI through the same source-aware queues as Device mode.
- [ ] Verify controller interoperability; document that no-pairing mode cannot connect to every secured peripheral.

**Exit condition:** tested central mode with a supported controller/peripheral, with reliable reconnect and no effect on audio timing.

### Stage 6 — panel/UI and release
- [ ] Add a compact Bluetooth page/status indicator using the existing panel workflow; keep the default Off state obvious.
- [ ] Show role and state (Off, Advertising, Scanning, Connecting, Connected, Not MIDI, Not paired, Error), plus peer name and signal information when available.
- [ ] Add a clear disconnect/forget action and avoid automatic radio startup during boot unless the user explicitly enables it.
- [ ] Build and test the installer/update package only after the hardware gates pass.
- [ ] Publish a beta with release notes, checksum, recovery instructions, and a matching known-good non-BLE fallback.
- [ ] Keep the PR draft until code review, CI, and physical-device tests are complete.

### Current verification status (checked 2026-12-01)
- Latest PR head checked before the ARP clock integration: `a01d2a546bc153681d402f909b03c73f31510d40`.
- No PR-triggered workflow run was returned for this head at the time of this update. The new scheduler host test is therefore not yet confirmed by CI.
- The preceding run `46684480555` completed the BLE stub compile check, ordinary firmware build, host tests and browser build successfully. The overall run was cancelled during a later VIBE FM build step; Pages/release jobs were cancelled as a consequence.
- No physical WL82 radio initialization, advertising, BLE connection, BLE MIDI transfer, or BLE clock synchronization has been tested. This branch is not a user-ready BLE firmware.

### TIMER5 and ring audit update (2026-12-01)
- The suspected USB dependency was checked against `fm1_timer5_irq()`: `usb_due` is a TIMER5 cadence flag (`sub % 5 == 0`, 2 kHz), not a test of whether a USB device is connected or USB MIDI is enabled. The BLE adapter poll is therefore not gated on USB being connected.
- The BLE adapter poll currently runs on that 2 kHz cadence after the USB/TRS service calls, when TIMER5 is not nested inside audio rendering. It drains at most eight RX events per call and limits disconnect release work to 32 note slots scanned / eight note-offs queued. If audio is active, TIMER5 defers the service until a later eligible tick.
- `RING_PUBLISH()` in `core.h` is a compiler memory barrier (`asm volatile("" ::: "memory")`) before publishing ring indices. This confirms compiler reordering is fenced at the publish point; it does not by itself prove every producer/consumer pairing, counter wrap assumption, or interrupt nesting scenario. Keep target-level SPSC/wrap tests open.
- The Optimist `ble.h` declarations and FOMA `platform/bt.c` expose the same adapter callback names and signatures. The app callbacks match those declarations. This is interface-level verification, not runtime verification of radio callbacks.
- The imported BLE stack wrapper is only included under `FELUCCA_BLE_STUB`; the normal build remains outside that include path. The no-radio stub is used for compile validation only. Do not mistake the stack wrapper's real-driver fallback code for an integrated or tested WL82 backend.
- Timestamp caveat remains: BLE packet timestamps are mapped and stored in `midi_in_ms`, but `keys.c` does not consume that timestamp for arpeggiator clock. Phase-accurate BLE clock is not implemented.
- Next code-quality tasks: add host tests for BLE packet routing and timestamp wrap (codec tests are now added below); inspect shared queue overflow/recovery with mixed USB/TRS/BLE sources; then implement a dedicated timestamp-aware clock handoff before any claim of sync support.


### BLE-MIDI codec host tests added (2026-12-01)
- Added `tests/ble_midi_test.c`, a hardware-independent test that compiles the production `ble_midi.c` codec directly.
- Added the test to `tests/run_tests.sh`, so it runs in the standard host-test CI job after the TRS MIDI parser test.
- Covered:
  - Encoding two note events across the 13-bit millisecond wrap (8190 -> 0), including running-status compression and exact expected BLE packet bytes.
  - Decoding that packet back into the exact USB-MIDI event packets and preserving timestamps 8190 and 0.
  - `ble_midi_last_ts()` returning zero at the wrap boundary.
  - Realtime Clock interleaving without losing channel-message running status.
  - Invalid BLE packet header rejection and invalid USB-MIDI CIN rejection.
- This is protocol-code coverage only. It does not exercise the application adapter's interrupt rings, real radio callbacks, RF initialization, or end-to-end clock phase.
- CI for the new test has not yet completed; wait for the workflow run on the current branch head before calling this test verified.


### Timestamp-aware arpeggiator clock design review (2026-12-01)
- The current `keys.c` MIDI input loop reads the queued packet and source but not `midi_in_ms[]`. It calls `arp_midi_rt(status)` for F8/FA/FB/FC, so BLE's reconstructed millisecond timestamps currently do not affect the arpeggiator's phase.
- `arp.c` accumulates `arp.tick_t` by audio-block sample count in `arp_block(n)`. `arp_midi_rt()` consumes the elapsed samples between clocks to estimate tempo and update the clock counter. A timestamp-aware change must preserve that sample-domain contract; simply passing a millisecond value into the existing function would be incorrect.
- The FM1 nominal sample rate is 44.1 kHz, while the audio clock is documented as approximately 44,117.6 Hz. Any ms-to-sample mapping must use the measured/selected clock basis consistently and account for block-boundary delivery latency.
- Proposed implementation sequence:
  1. Add a separate timestamped realtime queue/API rather than changing the USB/TRS call semantics abruptly.
  2. At the audio-block boundary, convert event age from the same monotonic timebase used by the adapter into a bounded sample offset; clamp late/future events and preserve FIFO order.
  3. Split or account for `arp.tick_t` at the event's position within the block, then continue accumulating the remainder of the block. Keep START/CONTINUE/STOP behavior and source ownership explicit.
  4. Add deterministic tests for jitter, out-of-order timestamps, 13-bit wrap, late events, clock timeout and internal-clock fallback.
  5. Compare phase/tempo behavior against USB and TRS clock on hardware before advertising BLE clock sync as supported.
- This remains a design step only. No `arp.c`/`keys.c` timing behavior was changed in this commit; phase-accurate BLE clock is still unsupported.


### Realtime transport semantics audit (2026-12-01)
- The realtime branch in `keys.c` forwards F8, FA, FB and FC to `arp_midi_rt()`, but the current implementation in `arp.c` only handles F8 (clock) and FA (Start). FB (Continue) and FC (Stop) do not directly alter the arpeggiator clock state.
- With Autoplay enabled and external clock selected, `keys.c` separately maps FA/FB to the existing start automation and FC to stop automation (turning ARP/KARMA off). With Autoplay disabled, FB/FC are currently effectively ignored by the ARP clock routine. This is existing behavior; do not silently change USB/TRS semantics as part of the BLE timestamp work.
- The current external-clock timeout is sample-domain (`ARP_EXT_TIMEOUT = 22050`, approximately 0.5 s at 44.1 kHz). `arp_block(n)` advances `arp.ext_age` and `arp.tick_t` once per audio block. Timestamped events must be inserted into that same sample timeline, not treated as a second independent clock.
- Proposed compatibility boundary:
  1. Keep the existing `arp_midi_rt(status)` entry point for USB/TRS until tests establish a safe migration.
  2. Add a distinct timestamped-event entry point or small event queue for BLE; do not call the legacy function and the new path for the same BLE event.
  3. Give each event an explicit source identifier and monotonically extended event time. The 13-bit BLE timestamp is only a transport timestamp; extend it across wrap before calculating sample offsets.
  4. At each audio block, consume only events belonging to that block, preserving FIFO order. Events already late at block entry are clamped to offset zero and counted; future events remain queued. Bound the number consumed per block.
  5. Advance the clock state from block start to each event offset, apply F8/FA/FB/FC there, then advance through the remaining samples. This preserves tempo estimation and phase while avoiding work in the BLE IRQ/TIMER5 context.
  6. Define transport behavior explicitly: FA resets position and starts on the next clock; FB resumes without resetting position; FC stops clock-following and clears or freezes pending step/gate state according to the existing ARP design. Confirm these choices against the current USB/TRS behavior before enabling them globally.
  7. External clock ownership must be tracked by source. A BLE disconnect or timeout must not leave the ARP waiting forever, nor should a BLE source's loss cancel a still-active USB/TRS clock. Define a deterministic priority/ownership rule before mixing clock sources.
- No production timing code was changed by this audit. BLE phase-accurate clock remains unimplemented.


### Timestamped realtime scheduler created (2026-12-01)
- Added `firmware/src/ble_clock.h`: a fixed 32-event single-producer/single-consumer queue with local-millisecond-to-sample conversion, FIFO-preserving timestamp clamping, bounded per-block collection (maximum eight events), late-event accounting and overflow accounting.
- Added `tests/ble_clock_test.c` and wired it into `tests/run_tests.sh`.
- Tests cover sample-domain conversion, 32-bit sample-counter wrap, ordered FA/F8/FC delivery with offsets, out-of-order timestamp clamping, late-event delivery at offset zero, block-end deferral, future-block delivery and queue overflow.
- This is the scheduler primitive only. It is not yet connected to `keys.c` or `arp.c`; therefore BLE does not yet gain phase-accurate ARP clock behavior. The caller must provide a correctly anchored absolute sample timeline. Millisecond timestamp quantization and the measured I2S rate discrepancy remain explicit integration concerns.
- The module intentionally does not interpret START/CONTINUE/STOP or change existing USB/TRS behavior. That policy belongs in the later ARP integration after source ownership and transport semantics are tested.


### BLE realtime clock connected to the ARP block timeline (2026-12-01)

- Added an absolute audio sample counter advanced once per `keys_block_()` audio block. The BLE adapter maps each reconstructed local-millisecond timestamp to that sample timeline using the current `(fm1_ms, audio_sample_clock)` anchor and the nominal `FS` sample rate.
- BLE F8/FA/FB/FC events now enter the bounded `ble_clock_t` queue rather than the ordinary MIDI queue. At the audio block, Hawk-Chua collects at most eight events and splits the ARP block at each event's sample offset: process samples up to the event, apply the realtime status through the existing `arp_midi_rt()` logic, then process the remainder. USB/TRS realtime handling remains on its original path.
- BLE Start/Continue/Stop also preserve the existing Autoplay request behavior. If internal clock is selected, queued BLE events are drained without splitting the internal ARP block, so they cannot perturb internal-clock timing.
- The scheduler's existing host tests now include direct sample-domain enqueue and intra-block offset delivery.
- **Limitations:** this is compiled only in the `FELUCCA_BLE_STUB` experiment. No physical BLE radio is active. The anchor uses 1 ms local timestamp resolution and nominal `FS=44100` while the hardware I2S rate is approximately 44,117.6 Hz; it is therefore block/sample-offset scheduling, not guaranteed sample-accurate BLE clock. The scheduler is single-producer/single-consumer and still needs target interrupt/ring validation. The segmented ARP path needs build/host regression and then physical USB/TRS/BLE comparison before it can be enabled in normal firmware.


### Verification after ARP clock integration (2026-12-01)
- The BLE realtime scheduler is now connected to `keys_block_()` and the existing `arp_midi_rt()` entry point. The integration is isolated behind `FELUCCA_BLE_STUB`; the default firmware build does not compile it.
- The scheduler host test now also covers direct audio-sample-domain enqueue and an intra-block offset. The standard test runner includes the test.
- No workflow run has yet been returned for the latest PR head, so neither the new host test nor the BLE-stub firmware compile is marked passed. No physical-device test has been performed.
- The PR remains draft and unmerged. Continue with CI/build validation and review of audio/TIMER5 concurrency before any hardware activation.


### Follow-up review of segmented ARP processing (2026-12-01)
- Preserved `arp.bar_now` across the partial `arp_block()` calls used to place BLE realtime events. `arp_block()` clears this per-call flag; without preserving it, a later segment could erase a bar boundary before `karma_block()` reads it.
- Added a consumer-side compiler publication barrier before reading slots from the BLE clock SPSC queue.
- These are code-review fixes, not a substitute for target verification. The segmented ARP path still requires CI regression and comparison against USB/TRS clock behavior.


### BLE clock diagnostics and loss policy (2026-12-01)

- Extended the timestamp scheduler with bounded diagnostic counters: accepted events, dropped events, reordered timestamps, late events, maximum observed lateness in samples, and queue high-water mark.
- Added `ble_clock_lost()`, a sample-domain silence detector. It reports whether no event has arrived yet or whether the most recently accepted event is older than the caller-supplied timeout. It does not change ARP mode or switch clocks.
- Added host-test cases for maximum lateness, queue high-water mark, and the 0.5-second silence threshold.
- These counters are diagnostic state only; no formatting, logging, or expensive measurement work is added to an interrupt. A later UI/debug view can snapshot them from a safe context.
- **Clock-loss behavior:** external clock selection must remain external when pulses stop. Do not silently fall back to the internal BPM. The current `arp_ext()` implementation selects the external-clock branch whenever `sys.clk_int` is false; `ARP_EXT_TIMEOUT` is used for tempo-estimate freshness, not for switching to internal BPM. The ARP therefore waits for further external clocks rather than changing tempo source.
- **Source arbitration remains open:** BLE realtime currently has a dedicated timestamped queue, while USB/TRS realtime still enters the legacy MIDI input path. If multiple transports send clock concurrently, both paths can currently affect the same ARP state. Before enabling this in normal firmware, add explicit clock-source ownership and a documented priority/lock rule. A source must not take over mid-song merely because its next pulse arrives first.
- Proposed safe first policy: first valid external F8 acquires clock ownership; keep that owner until it has been silent for the existing 0.5-second timeout; then allow a new source to acquire ownership at a clean clock boundary. A disconnect from a non-owner must not disturb the owner. If the owner disappears, keep external sync selected and hold the ARP clock (no internal fallback) until another source acquires it or the user selects Internal. This policy still needs implementation and mixed-source tests.
- Sample-rate note: the current BLE mapping uses nominal 44.1 kHz and 1 ms local timestamp resolution. Lateness metrics are meaningful within that same nominal sample domain, but do not imply hardware sample accuracy.



### Verification after clock diagnostics (2026-12-01)

- Added scheduler counters and a MIDI-F8-specific silence detector. Start, Continue and Stop do not refresh the clock-pulse timer.
- Added host-test assertions for late-event maximum, queue occupancy and the external-clock silence threshold.
- GitHub Actions currently returns no workflow runs for the latest branch head. The new tests and compile-only build are therefore **not yet verified by CI**.
- PR #7 remains open, draft and unmerged. The work remains on `feature/ble-midi-felucca`; `main` is unchanged.
- No physical FM1 radio, BLE connection or timing test has been performed. This remains experimental code and is not a flash-ready BLE release.



### External MIDI clock source ownership prototype (2026-12-01)

- Added `firmware/src/midi_clock_owner.h`, a small allocation-free policy helper with source IDs USB=1, TRS=2 and BLE=3.
- Policy: the first accepted F8 pulse acquires ownership. The same source can continue refreshing ownership. Other sources are ignored until the owner has been silent for the supplied timeout (the intended ARP timeout is 22,050 samples, approximately 0.5 seconds at nominal 44.1 kHz). After timeout, the next valid source can acquire ownership.
- Releasing a source only clears ownership when that source is the current owner. Disconnecting a non-owner cannot interrupt the active clock. Late/out-of-order pulses are rejected and cannot steal ownership or move the owner timestamp backwards.
- Added `tests/midi_clock_owner_test.c` and wired it into `tests/run_tests.sh`. Cases cover initial acquisition, same-source continuation, rejection of competing clocks, non-owner disconnect, timeout handoff, old-owner disconnect after handoff, owner disconnect and invalid source IDs.
- **This is a tested-by-design policy primitive, not yet wired into `keys.c` or `arp.c`.** The current runtime still has separate BLE timestamped realtime events and legacy USB/TRS realtime handling. Therefore simultaneous-source arbitration is not yet active in firmware.
- Integration must happen in one chronological audio/control context. USB and TRS realtime events need their source and timestamp preserved into the same bounded event stream as BLE; then ownership is applied before calling `arp_midi_rt()`. Do not call the owner helper from the BLE IRQ or TIMER5 producer.
- USB/TRS timestamps currently use `fm1_ms` at enqueue time (1 ms resolution); BLE timestamps are reconstructed from the BLE-MIDI timestamp. A shared event queue needs a consistent sample-domain mapping and ordering rule for equal/late timestamps. Keep non-clock channel messages and note routing unchanged.
- Start/Continue/Stop policy is intentionally not changed by this helper. Only F8 should acquire/refresh clock ownership. Transport events should be accepted only from the current clock owner (or handled under a separately documented transport policy).
- No automatic internal-clock fallback is introduced. If the owner times out and no other source appears, External Sync remains selected and the ARP waits for another external clock source or user intervention.

- Follow-up review: timeout comparison uses signed modular sample age, so a delayed pulse with an earlier timestamp cannot appear as a huge unsigned elapsed interval and steal the clock. Added a regression test for that case.
- Local verification: compiled `tests/midi_clock_owner_test.c` with `cc -std=c99 -Wall -Wextra -Werror` against the new helper and ran all nine assertions successfully. This verifies the isolated ownership helper only; it is not a full repository build or CI result.


### Unified USB/TRS/BLE MIDI clock source arbitration (2026-12-01)

- In the compile-only experiment, USB, TRS and BLE F8/FA/FB/FC events now enter the same bounded timestamped scheduler. USB/TRS events are intercepted at the existing midi_enqueue_at() boundary; BLE events enter through the adapter poll. Channel voice messages continue through the existing MIDI input ring unchanged.
- Scheduler events retain source ID (USB=1, TRS=2, BLE=3) alongside status and sample position. This removes the previous split where USB/TRS clocks used the legacy direct ARP path while BLE used a separate timeline.
- keys_block_() applies midi_clock_owner_accept() in audio context. The first accepted F8 owns the clock; other sources are ignored until the current owner has been silent for 22,050 nominal samples (~0.5 s). Late/out-of-order pulses cannot take ownership. FA/FB/FC are acted on only when they come from the current owner.
- No internal-clock fallback is added. A disconnected BLE owner remains owner until its pulse timeout expires; a new source can then acquire on its next F8. Immediate disconnect release is intentionally not wired because it would require a separately ordered disconnect event in the same timeline.
- This remains behind FELUCCA_BLE_STUB; the ordinary firmware build and USB/TRS behavior are unchanged. The queue is produced in TIMER5 context and consumed in audio context; target-level concurrency, wrap and interrupt-priority validation remains required.
- The scheduler's existing unit tests still need a source-preservation regression and the latest full host/build CI run. No physical FM1 clock comparison has been performed.


### Realtime transport ownership regression coverage (2026-12-01)

- Centralized realtime-event acceptance in `midi_clock_event_accept()`, shared by both internal- and external-clock processing paths. F8 alone acquires or refreshes clock ownership; Start/Continue are allowed before the first clock pulse, and thereafter only from the current owner. Stop is accepted only from an established owner.
- Added host regressions for pre-clock Start/Continue, pre-owner Stop rejection, non-owner transport rejection, owner transport acceptance, and the rule that transport messages do not refresh the F8 timeout.
- This is a deterministic policy test, not a hardware timing test. The next verification still needs the complete host suite, the BLE-stub firmware compile and a review of queue concurrency on the target.


### CI regression and correction (2026-12-01)

- The first CI run for commit `179103d` compiled the BLE stub and normal firmware successfully, but the host test suite failed two block-boundary assertions in `ble_clock_test.c`.
- Root cause was the test fixture, not the scheduler: it enqueued a timestamp at the block start while describing it as the block end. A millisecond timestamp also cannot represent an arbitrary 32-sample boundary at 44.1 kHz.
- Corrected the fixture to enqueue at absolute sample 4032, then assert that it remains queued for block [4000,4032) and is delivered at offset zero in [4032,4064).
- The corrected test is committed as `b6c72e3`. A new Actions result for that exact commit has not yet been observed; do not treat the suite as green until it completes.


## Current authoritative status — 2026-12-01

This section supersedes earlier historical status notes above where they describe the clock routing as still split or unintegrated.

### What is now integrated and verified

- In the experiment build, USB, TRS and BLE MIDI realtime messages (F8 / FA / FB / FC) enter the same bounded timestamped event scheduler. USB and TRS are intercepted at the existing `midi_enqueue_at()` boundary; BLE enters through `ble_app_poll()`. Channel-voice MIDI continues through the existing MIDI input ring.
- `keys_block()` consumes scheduled events in audio context and splits ARP processing at each event's sample offset. The MIDI clock owner helper decides which source may affect the ARP transport.
- `tests/basis_test.c` now compiles the real `keys_block()` path with the experiment macro enabled and a test-only clock-event provider. It verifies an F8 event at sample offset 17, the remaining samples after that event, and rejection of a competing BLE clock while USB owns the clock.
- The previous CI run for commit `ce7526e2ebf629836a3dfd6a81bb9fb6a185dd77` completed successfully (run 46696674146): BLE stub compile, ordinary Felucca firmware build, host tests, browser build, installer site and firmware artifact generation all passed.

### What is still missing for a flashable BLE release

- The Hawk-Chua branch does not contain `ble_hw_wl82.c`, `ble_hw_wl82_central.c`, or the FM1 BLE radio HAL. The stub accepts calls but never advertises, scans, connects or transmits.
- The ordinary firmware build still has BLE disabled. The successful CI firmware artifact is therefore a normal Hawk-Chua/Felucca build, not a BLE firmware image.
- The FOMA reference's WL82 path is not a drop-in driver. It requires the radio HAL and RF initialization tables, BLE event/RX interrupt wrappers for IRQ 45 and 29, interrupt masking/priority setup, a controlled startup sequence, watchdog handling and an audio pause during RF startup.
- The upstream radio HAL itself labels analog-side startup/calibration work as unverified or incomplete on hardware, including the omitted window-D read-back/calibration sequence and unknown RF-trim effects. A successful C build or emulator test cannot validate these analog RF steps.
- Host mode additionally requires the central scanner/initiator driver and the corresponding stack configuration. It is not enabled by the current stub build.

### Next implementation gates

1. Port the WL82 backend and its complete HAL dependency set behind a separate, default-OFF build flag. Keep the stub build as an independent CI target.
2. Add compile-only checks for the real backend and for the central/Host configuration. These checks must never execute hardware register access on a host.
3. Add a user-controlled Off / Device / Host lifecycle. Radio startup must be deferred until explicit enable; scanning and connection management stay out of audio and radio ISR contexts.
4. Check code/RAM usage, IRQ ownership and vector wrappers against Hawk-Chua's linker map and boot guards.
5. Produce a separately named experimental package only after the hardware backend builds. Do not call it flash-ready until advertising, connect/disconnect, MIDI RX/TX, clock timing, audio coexistence and recovery have been tested on a physical FM1.
6. Keep the branch and PR draft isolated; do not merge to `main` without explicit approval.

The latest CI success proves the experiment's MIDI clock integration and the no-radio stack compile. It does not prove BLE radio operation. No flashable BLE release is available yet.

## Current authoritative status — 2026-12-01 (supersedes older status notes)

### Integrated in the current branch

- The Optimist BLE-MIDI stack and clean-room WL82 baseband backend are present, including `firmware/src/ble/ble_hw_wl82.c`, `firmware/hal/fm1_ble.h`, `firmware/hal/fm1_ble_rf.h` and the captured RF table dependency.
- The UI exposes Off / Device / Host. Host mode uses the central scanner and GATT client; CI selects `BLE_CENTRAL=3` (minimal/no-pairing).
- Runtime startup is deferred until explicit user enable. It attaches IRQ 45 / 29 at priority 2, initializes the stack and radio, and pauses/resumes audio during RF startup. BLE remains Off at boot.
- USB, TRS and BLE realtime events use the shared timestamped clock queue in the runtime build. Host tests exercise intra-block F8 scheduling and clock-source ownership.
- Commit `a2c00ca00325c4b924bf0fc268f69babdde230b7` compiled the stub, WL82/Host check, runtime configuration and ordinary firmware. The host test suite then found missing BLE API stubs in `tests/ui_shot.c`; those stubs have been added in the next commit. The full rerun is pending.

### Still required before BLE is flash-ready

- **Physical RF bring-up is not validated.** `fm1_ble_rf.h` explicitly leaves the window-D read-back/calibration loop out and documents unknown RF-die trim effects, BT TX trim values and timing assumptions. Runtime startup currently uses fallback trims. Compilation does not prove reliable radio startup on this FM1 revision.
- No physical test has verified cold boot, Device advertising, Host scanning/connection, disconnect/reconnect, MIDI RX/TX, clock timing, audio continuity or recovery after a failed radio start.
- Host mode is built with `BLE_CENTRAL=3`: it does not pair or encrypt. Peripherals that require pairing/security will not connect.
- Selecting Device or Host invokes the unvalidated RF initialization. Do not enable either mode on the only/valuable FM1 until RF startup has been tested with a known-good recovery path.
- The 1 ms timestamp reconstruction and nominal 44.1 kHz sample anchor do not guarantee sample-accurate BLE clock. Compare long-run tempo/phase against USB and TRS on hardware.

### Next implementation gates

1. Keep the ordinary Felucca image and BLE runtime image as separate artifacts. The runtime package must be labelled experimental and must never replace the normal installer/release package.
2. Complete the host-test rerun and retain separate CI checks for stub, WL82/Host compile and runtime builds.
3. Audit the RF startup path against the exact FM1 hardware revision and resolve or explicitly bound the documented RF calibration gaps before routine use.
4. Validate normal boot with BLE left Off using a known-good Felucca recovery image before attempting radio startup.
5. Test Device mode first, then Host mode, followed by MIDI input/output, disconnect note release, clock arbitration, reconnect and audio-underrun behavior.
6. Keep this branch and PR draft isolated; do not merge to `main` without explicit approval.

A separate runtime `.fwsc` artifact is being added to CI so it can be inspected without replacing the normal firmware package. Even after it is produced, it is an experimental hardware-test image, not a validated BLE release, until the physical FM1 gates above pass.

## Host-role lifecycle correction — 2026-12-01

The Host role now sets the Link Layer's Central scan intent **before** enabling the BLE controller. This matters because the stack's idle policy is: scan when Central scan intent is set; otherwise advertise when enabled. Previously the app enabled BLE first and waited 250 ms before requesting a scan, which could briefly expose the FM-1 as a Peripheral while the UI said Host.

The role transition now:
1. Holds BLE radio IRQs while changing role.
2. Cancels an existing Central attempt/link and requests disconnect from an existing Peripheral link.
3. Disables the Link Layer, stopping an active advertising or scan state.
4. Sets scan intent to Host (true) or Device (false).
5. Re-enables the Link Layer. Host enters scanning directly; Device enters advertising.
6. Releases the IRQ hold.

A failed or lost Central connection retains Host scan intent, so the Link Layer returns to scanning. The app task continues to drain advertising reports and age the bounded device list in main-loop context. An explicit user disconnect clears scan intent and uses the existing delayed rescan request.

This is a code-path correction, not a radio validation result. The WL82 scan/start timing, actual peripheral discovery, CONNECT_IND, GATT discovery/subscription, and MIDI transfer still require the physical FM1 test. The build workflow for the resulting commit is the gate for compilation and regression tests.

### Host reconnect behavior

The Host app now retains the last peer selected in the UI for the current boot session. After a link drops unexpectedly, the Link Layer resumes scanning; the app waits for a fresh advertisement from that same address, then retries the connection with a one-second minimum backoff. It does not automatically connect to an arbitrary nearby MIDI device. An explicit Disconnect clears the remembered peer and disables automatic reconnect; the user can still scan and choose another device. The remembered peer is RAM-only and is not retained across power cycles.

This policy still needs tests against real peripherals, especially address rotation (RPA), devices that stop advertising while disconnected, and devices that require pairing. The current BLE_CENTRAL=3 configuration does not pair or encrypt.
