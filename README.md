# LIMINAL

**An experimental instrument firmware for the M-VAVE FM-1**, by **plieuwski**. LIMINAL turns the keyboard into a
*Morphic Keyboard*: one key press can drive pitch, timbre, motion, rhythm and space at once
(the concept: [docs/LIMINAL_Morphic_Keyboard_Werkdocument.pdf](docs/LIMINAL_Morphic_Keyboard_Werkdocument.pdf)).

**This is the bare basis.** It is [Felucca](https://github.com/hugelton/Felucca)'s platform (by Leo Kuroshita /
Hügelton Instruments, via HAWK CHUA, where it runs on hardware) with everything of an instrument taken out, and three
things put in:

- **Both cores on.** The AC79's second core is started at power-on and renders every other sounding voice; the output
  is bit for bit what one core makes (`tests/liminal_test.c`). If core 1 ever misreads or stops answering (some FM-1s,
  fm1-x0x#10), core 0 takes its voices back and the screen says CORE 2 OFF; the next power-on tries again.
- **One file for both flash chips.** The FM-1 ships with one of two SPI flash chips (JEDEC 85 60 14 or B3 60 14);
  the same `.fwsc` finds whichever is fitted (`firmware/hal/fm1_flash.h`) for its settings and updates.
- **A shared event layer** (`firmware/src/events.c`): every note from the keys, USB MIDI and TRS MIDI goes through one
  event structure with the key's DNA (the zones it drives). Today only PITCH is live and plays a plain 8-voice sine
  synth (`firmware/src/synth.c`), the fallback mapping of the design document; the other four zones get their
  handlers there.

## What it does now

| | |
| --- | --- |
| Keys | 27 keys play, at the octave OCT- / OCT+ set; out on USB MIDI channel 1 |
| MIDI in | USB and TRS: note on / off (any channel), CC 120 / 123 all off |
| Sound | 8 sine voices, ~5 ms attack, ~0.1 s release, velocity; MASTER pot |
| Screen | LIMINAL, the five zones (the live ones lit), last note, octave, voices, CORE 2, CPU |
| SAVE | keeps the octave (flash) |
| OCT- + OCT+ 5 s | update mode (UBOOT); the installers also reach it over USB |
| PLAY green | lit while the second core works |

## Build, test, install

See [BUILDING.md](BUILDING.md): `./build.sh` makes `build/liminal.fwsc`, `tests/run_tests.sh` runs the host tests,
`python3 tools/fm1_install.py build/liminal.fwsc` installs. GitHub Actions builds every push; the `.fwsc` is the run's
artifact.

**Before installing, read [CLAUDE.md](CLAUDE.md).** Nothing here has run on an FM-1 yet. Try it on one unit, with an
[FM-1 Transporter](https://github.com/kurogedelic/FM-1-transporter) at hand in case it does not start.

## Layout

The whole firmware is one compilation unit, [`firmware/src/felucca.c`](firmware/src/felucca.c), which includes the
others in order. Platform, Felucca's as HAWK CHUA runs it, unchanged except for the names on its screens and the package
identity: `firmware/hal/`, `firmware/loader/`, `lcd.c`, `gfx.c`, `usb.c`, `midi_uart.c`, `storage*.c`, `ota*.c`,
`panel.c`, `libc.c`. Trimmed to the bare app (the boot order and the safety nets as they were): `main.c`, `audio.c`.
LIMINAL's own: `sys.h`, `synth.c`, `events.c`, `keys.c`, `ui.c`.

## Licence

GPL-3.0-only, like Felucca; see [LICENSING.md](LICENSING.md) and [CREDITS.md](CREDITS.md).
