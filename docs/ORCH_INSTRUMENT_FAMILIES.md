# ORCH instrument families

The ORCH engine now exposes 38 instrument profiles across five families. Instrument selection is per part; voices capture the part's instrument at note start. Every profile supplies a compact harmonic balance, attack/decay/sustain/release response, transient-noise level and approximate playable MIDI range.

## Catalogue

- **Bowed strings:** violin, viola, cello, contrabass.
- **Woodwinds:** piccolo, flute, alto flute, oboe, English horn, E-flat clarinet, clarinet, bass clarinet, bassoon, contrabassoon.
- **Brass:** trumpet, cornet, flugelhorn, French horn, trombone, bass trombone, euphonium, tuba.
- **Plucked / keyboard:** harp, piano, celesta, organ.
- **Tuned / orchestral percussion:** timpani, glockenspiel, xylophone, marimba, vibraphone, tubular bells, triangle, cymbals, snare drum, bass drum, tam-tam, woodblock.

The register table is an approximate orchestration guide, not an absolute physical limit. Tonnetz lanes are constrained to the selected part's instrument range and their ARP articulation capabilities are selected from the instrument family.

## CPU policy

- One shared fixed-point phase renderer and sine table.
- Four partials maximum per voice; upper partials are skipped above their Nyquist limits.
- Profile data is constant and stored in flash.
- Deterministic transient noise is only active for profiles that use it.
- No per-voice heap allocation or floating-point audio-rate work.
- Instrument attack/decay/release values come from profile data, not a per-sample switch.
- Reverb remains shared at section/master level rather than duplicated per voice.

## Acoustic boundary

These are timbral sketches, not sampled performances or complete physical models. The first-pass engine does not yet model bow pressure and position, reed/lip excitation, breath, hammer/pluck contact, membrane modes or plate resonances. Those should be added selectively after CPU and audio measurements.

## Performance roadmap

1. Refine bowed-string excitation and player-level legato, détaché, spiccato and tremolo.
2. Add selective brass lip/air and woodwind reed/breath models.
3. Improve piano/harp/celesta transients and natural decay.
4. Add tuned percussion modes and more convincing unpitched percussion behavior.
5. Add conductor coordination for ensemble timing, phrasing and dynamics without changing the source composition.

No physical FM1 CPU, RAM, polyphony or audio-quality claim is made until the target firmware builds and is measured on hardware.
