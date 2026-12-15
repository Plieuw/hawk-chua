# ORCH instrument families

The ORCH engine uses one shared fixed-point voice renderer and compact per-instrument spectral profiles. Instrument selection is per part; voices capture the part's instrument when their note starts.

## Implemented profile identifiers

- Strings: violin, viola, cello, contrabass
- Woodwinds: piccolo, flute, oboe, clarinet, bass clarinet, bassoon, contrabassoon
- Brass: trumpet, French horn, trombone, bass trombone, euphonium, tuba
- Plucked/keyboard: harp, piano, celesta
- Percussion: timpani

These are first-pass harmonic identities, not finished acoustic instrument models or sampled performances. The next stages add instrument-specific excitation, envelopes, register/formant behavior and articulation.

## CPU policy

- Share phase lookup and interpolation tables.
- Add only harmonics that remain below Nyquist.
- Keep instrument choice and expression in control/event time, not expensive per-sample model setup.
- Prefer shared section processing and shared room reverb over per-voice reverbs.
- Profile each family at the maximum planned polyphony on the actual FM1.

## Performance roadmap

1. String bow/excitation model with legato, détaché, spiccato and tremolo.
2. Brass lip/air excitation with breath envelope, tonguing and bounded attack variation.
3. Woodwind reed/air models with register-dependent spectral balance.
4. Plucked and percussion transient models with natural decay.
5. Intelligent conductor layer for ensemble timing, phrase shape and coordinated dynamics. It must not create, delete, transpose or rewrite source notes.

The current implementation is a CPU-conscious timbral prototype. It is not yet a complete orchestral library, and its sound/voice budget still needs host and physical-device profiling.
