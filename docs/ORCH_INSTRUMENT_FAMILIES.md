# ORCH instrument families

The ORCH selector is intentionally limited to a conventional symphony-orchestra palette plus **harpsichord** as a continuo option. The catalogue contains 31 profiles. The four initial parts remain bass, cello, viola and violin; each part may select any listed instrument, while its playable range and envelope baseline follow the selected profile.

## Catalogue

- **Bowed strings (4):** violin, viola, cello, contrabass.
- **Woodwinds (8):** piccolo, flute, oboe, English horn, clarinet, bass clarinet, bassoon, contrabassoon.
- **Brass (5):** trumpet, French horn, trombone, bass trombone, tuba.
- **Plucked / continuo (2):** harp, harpsichord.
- **Orchestral percussion (12):** timpani, glockenspiel, xylophone, marimba, vibraphone, tubular bells, triangle, cymbals, snare drum, bass drum, tam-tam, woodblock.

The catalogue deliberately excludes alternate or specialist colour instruments (alto flute, E-flat clarinet, cornet, flugelhorn, euphonium), general keyboard instruments (piano, celesta, organ), and non-core additions. This keeps the FM1 selector focused and avoids carrying profiles that are outside the chosen orchestral concept. The list is a practical playable palette, not a claim that every symphony uses every instrument in every work.

The register table is an approximate orchestration guide, not an absolute physical limit. Tonnetz lanes are constrained to the selected part's instrument range and their ARP articulation capabilities are selected from the instrument family.

## CPU policy

- One shared fixed-point phase renderer and sine table.
- Four partials maximum per voice; upper partials are skipped above their Nyquist limits.
- Profile data is constant and stored in flash.
- Deterministic transient noise is only active for profiles that use it.
- No per-voice heap allocation or floating-point audio-rate work.
- Instrument attack/decay/release values come from profile data, not a per-sample switch.
- Reverb remains shared at section/master level rather than duplicated per voice.

## Velocity-sensitive tone

The renderer now applies a per-note brightness contour from MIDI velocity in addition to the existing amplitude response. The control-rate calculation uses a family-specific depth: bowed strings and winds are more restrained, while brass, plucked continuo and percussion respond more strongly. The resulting multiplier scales the stored second through fourth partials; it is calculated once at note-on, so it adds no per-sample division or dynamic allocation.

This is an expressive first step, not a substitute for dedicated bow, reed, lip, pluck or resonator models. It is intentionally bounded to the existing partial bank and must be evaluated on the FM1 target before increasing voice count or adding more oscillators.

## Family-specific attack transients

The existing deterministic noise transient now follows the same per-note velocity brightness multiplier as the harmonic partials. Its decay constant is also profiled by family: bowed strings retain a longer low-level excitation trace, woodwinds and brass clear the initial breath/reed/lip transient more quickly, and harp/harpsichord use a short pluck transient. This is a lightweight envelope distinction over the existing noise source, not a separate physical excitation model.

## Acoustic boundary

These are timbral sketches, not sampled performances or complete physical models. The first-pass engine does not yet model bow pressure and position, reed/lip excitation, breath, hammer/pluck contact, membrane modes or plate resonances. Harpsichord uses a dedicated plucked/struck one-shot profile; it is not a piano substitute. Those models should be refined selectively after CPU and audio measurements.

## Performance roadmap

1. Refine bowed-string excitation and player-level legato, détaché, spiccato and tremolo.
2. Add selective brass lip/air and woodwind reed/breath models.
3. Improve harp and harpsichord transients and natural decay.
4. Add tuned percussion modes and more convincing unpitched percussion behavior.
5. Add conductor coordination for ensemble timing, phrasing and dynamics without changing the source composition.

No physical FM1 CPU, RAM, polyphony or audio-quality claim is made until the target firmware builds and is measured on hardware.
