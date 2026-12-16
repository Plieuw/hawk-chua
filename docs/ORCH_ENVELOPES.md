# ORCH instrument envelopes

Status: first implementation in `orch_engine.c`; UI and MIDI preset mapping remain to be wired.

## Design intent

ORCH envelopes are not one generic synth ADSR copied across every instrument. The instrument profile supplies the natural baseline; a part-level envelope may override it. Every note snapshots its part envelope at note-on, so changing a part's instrument or envelope does not reshape notes that are already sounding.

The amplitude path is:

`velocity → instrument envelope → CC2 excitation → CC11 expression → part/master gain`

- **Velocity** is the note's initial musical dynamic.
- **Envelope** describes the instrument's time behaviour.
- **CC2** changes bow/breath/strike excitation, according to the instrument family.
- **CC11** is independent musical expression after excitation.
- The conductor may shape CC11-like phrase expression but may not alter note pitch, source order or Tonnetz harmony.

## Envelope modes

### Sustained instruments: A-H-D-S-R

Bowed strings, winds, brass and organ use an attack, optional peak hold, decay to sustain, sustain while gated, and release after note-off.

- Strings have slower attacks and longer releases; the contrabass is slower than the violin.
- Winds and brass have quicker, more defined attacks; French horn and low reeds retain softer/slower profiles.
- Organ has near-immediate attack and full sustain.
- Note-off always starts release from the current envelope level, including during attack or decay.

### Plucked and struck instruments: one-shot A-D

Harp, piano, celesta, mallets and orchestral percussion use a one-shot attack/decay contour. The decay continues even while the key remains held; the note naturally ends at the end of its decay. An earlier note-off can damp the note using its profile release. This avoids an artificial infinite sustain on a piano or bell.

The public structure still exposes all five time/level controls. A one-shot profile uses zero sustain and ignores the held-gate sustain stage.

## Runtime implementation

- Nominal sample rate: 44.1 kHz.
- Times are expressed in milliseconds at the control/API boundary and converted to frames once when a note starts.
- Envelope level uses Q16 fractional precision over a Q15 audio gain range.
- Attack, decay and release are fixed-point linear ramps. Optional hold is a frame countdown.
- Per-sample work is bounded additions, comparisons and countdowns; no floating point, division, allocation, locks or table lookup.
- Division for ramp increments occurs only when a note starts or is released, never in the sample loop.
- The profile and per-part envelope are copied into the voice at note-on. Existing notes retain their captured envelope.
- Times are clamped to 0–20,000 ms; zero means an immediate stage. Sustain is clamped to 0–32767 Q15.
- The shared pool now has 16 fixed voice slots, budgeted as four voices per each of the four parts. Envelope state remains embedded in each voice; no per-note allocation or per-part DSP instance is created. This is a software budget, not a measured hardware polyphony guarantee.

## Initial profile starting points

Times are A/H/D/R in milliseconds; S is a Q15 level. These are compact additive-engine starting points, not acoustic measurements or finished physical models.

| Family | Example A/H/D/S/R | Behaviour |
|---|---:|---|
| Violin | 38 / 12 / 170 / 25000 / 320 | Bowed swell, short peak, sustained body |
| Viola | 42 / 12 / 190 / 24800 / 350 | Slightly slower and darker |
| Cello | 55 / 14 / 220 / 24500 / 410 | Longer low-register swell |
| Contrabass | 70 / 16 / 250 / 24000 / 470 | Slowest string response |
| Flute | 24 / 0 / 130 / 27000 / 180 | Soft breath onset |
| Oboe | 14 / 0 / 110 / 26500 / 170 | More immediate reed onset |
| French horn | 38 / 12 / 190 / 25500 / 280 | Rounded brass onset |
| Trumpet | 18 / 8 / 130 / 26000 / 190 | Clear brass articulation |
| Harp | 2 / 0 / 1900 / 0 / 700 | One-shot pluck decay |
| Piano | 3 / 0 / 2600 / 0 / 260 | One-shot struck decay |
| Celesta | 2 / 0 / 1800 / 0 / 380 | Bright one-shot decay |
| Organ | 5 / 0 / 15 / 32767 / 65 | Near-gated sustained tone |
| Glockenspiel | 2 / 0 / 1500 / 0 / 800 | Bell-like one-shot decay |
| Timpani | 3 / 0 / 1800 / 0 / 900 | Rounded one-shot drum decay |

## Part-level API and future controls

`orch_set_part_envelope(part, &envelope)` installs a part override. `orch_reset_part_envelope(part)` returns to the selected instrument's profile. Changing the instrument updates the envelope baseline only when no user override is active.

The engine exposes `orch_set_part_envelope_cc(part, A, H, D, S, R, one_shot)` and `orch_get_part_envelope` for preset readback. The 0–127 time controls use a monotonic cubic perceptual mapping: A/D/R span 0–20 s and H spans 0–2 s; S maps linearly to Q15. All conversion and division occurs at the control/API boundary, never in the audio callback. The planned FM1 Envelope page uses four primary controls (A, D, S, R) and a secondary/advanced Hold control. The UI presents musical time labels, not raw sample counts.

Articulation presets may later scale attack/release or select one-shot behaviour for a note, but they must not rewrite source note identity, velocity patterns, Tonnetz path or clock. Staccato/spiccato should primarily shorten event gate/duration; legato should use a smooth transition without creating a second note generator.

## Validation

Host regression coverage now checks:
- attack level rises over successive blocks;
- note-off releases from the current level and completes within the configured duration;
- invalid part indices are rejected;
- piano one-shot decay ends without note-off;
- existing CC2/CC11 independence, event ownership and voice allocation remain tested.

Target CPU load, audible quality, and exact timing at the FM1's measured I2S clock still require hardware validation.
