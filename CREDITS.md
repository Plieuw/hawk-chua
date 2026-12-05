# Credits

LIMINAL is a concept and firmware by Plieuwski (github.com/Plieuw). This firmware is built on **[Felucca](https://github.com/hugelton/Felucca)** by Leo Kuroshita
([@kurogedelic](https://github.com/kurogedelic), [Hügelton Instruments](https://hugelton.com)): the HAL (keys, LEDs,
encoders, display, audio, USB, flash, second core), the boot and safety code, the USB-MIDI and USB audio driver, the
TRS MIDI input, the flash store, the M-UPGRADE update entry, the update loader, the package builder, the installers
and the drawing code all come from Felucca. Each part keeps its own licence (see [LICENSE](LICENSE),
[LICENSING.md](LICENSING.md) and [LICENSES/](LICENSES/)).

- [fm1_open](https://github.com/m-vave/fm1_open) by M-VAVE (GPL-3.0 with a linking exception): the LCD's barrier
  before a DMA and its SPI reset after a timeout (`firmware/hal/fm1_lcd_hw.h`), the knobs' acceleration
  the canvas sent only where it changed (`firmware/src/gfx.c` cv_blit), the audio
  copied into the DMA's half only while it is free (`firmware/src/audio.c`), after its board files and screen.c
- Font: [Inter Tight](https://github.com/rsms/inter-tight) by The Inter Project Authors, [SIL OFL 1.1](LICENSES/OFL-InterTight.txt)
- Second core: its start, mailbox and guards from [X0X](https://github.com/charlesvestal/fm1-x0x) by
  [charlesvestal](https://github.com/charlesvestal) with the dual-core findings of [Melodee](https://github.com/keremimo/melodee)
  by [keremimo](https://github.com/keremimo) and the hardening of [Jangada](https://github.com/zednaked/jangada) by
  [zednaked](https://github.com/zednaked) (all GPL-3.0)
- Package format and boot files: [JieLi AC79 SDK](https://gitee.com/Jieli-Tech/fw-AC79_AIoT_SDK)
  ([Apache-2.0](LICENSES/Apache-2.0.txt); three of its files are in every package, none in this tree)
- Felucca's contributors to the parts kept here: [ChanceTheMaker](https://github.com/ChanceTheMaker) (TRS MIDI),
  [gospodindilly-ops](https://github.com/gospodindilly-ops) (the second core), and everyone listed in Felucca's own CREDITS.md
