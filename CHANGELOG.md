# Changelog

## 2.0.0 (2026-12-19, first release)

Rack 2 plugins number their versions 2.x.y, so the first release is 2.0.0.


- FDAM: an analog-style percussion voice with a 16-step sequencer.
- Two oscillators, each with four models: Classic (sine to narrow pulse),
  Phase distortion, Wavefold, Wavetable (8 built-in frames or WAV tables from
  your folders, Serum's format included).
- Six VCO 1 to VCO 2 interactions: linear FM, phase modulation, ring
  modulation, crossfold, audio-rate shape modulation, feedback FM; hard sync.
- Mixer with noise or external input, 4-pole ladder filter (LP/HP), three
  decay envelopes scaled by velocity, VCA with fast or slow attack.
- ABUSE stage: fold, rectify, decimate, bitcrush, comb, slew; before or after
  the filter.
- Anti-aliasing by oversampling (off, normal, high).
- Sequencer: 16 steps, length, four directions, four address modes, per-step
  gate, probability and ratchets, four parameter-lock lanes.
- Scopes: each oscillator's waveform and the most recent hit at OUT.
- Seven factory presets.

Left out on purpose: a stack of two sequencers in one module. One FDAM is one
voice with one sequence; for two, patch two FDAMs (manual, section 8). At about 2 % of a
core each, that costs little.
