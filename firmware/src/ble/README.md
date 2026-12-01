# BLE stack compile-only import

This directory contains the BLE peripheral and BLE-MIDI protocol stack from
[Optimist](https://github.com/w0ts/optimist), as carried by
[FOMA](https://github.com/konsumer/foma) in `platform/ble/`.

The imported source files retain their original SPDX headers:
`GPL-3.0-only OR MPL-2.0`. This Hawk-Chua integration uses the GPL-3.0-only
option, consistent with the firmware's license. The radio-independent stub
backend is included; the WL82 radio driver is deliberately not included.

## Build check

Set `FELUCCA_BLE_STUB=1` when invoking `tools/build.py` to compile the
protocol stack with a backend that never starts advertising, never calls radio
interrupts, and never enables the FM-1 RF hardware. The default is `0`, so
normal firmware builds do not compile or initialize BLE.

This is not a functioning Bluetooth build. It validates C integration and
compiler compatibility only. It does not test BLE advertising, pairing,
connections, MIDI transport, RF calibration, audio coexistence or hardware.

The stack is a unity-build component: `ble_stack.c` includes the stack's
implementation files in a defined order. Do not compile those implementation
files separately as well.

Source provenance: FOMA main branch, retrieved 2026-12-01. The stack's
upstream project is Optimist; retain all source headers and this attribution
when modifying or redistributing these files.
