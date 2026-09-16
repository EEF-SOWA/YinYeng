# Wave 2-b - Transformer Flux Integrator Low Band (2026-09-16)

## Design

Real output transformers integrate the applied voltage (core flux
phi ~ integral(V dt)) and saturate on that integral, so low frequencies see
far more flux density than high ones. Wave 2-b reproduces the mechanism:

- Low band (existing 200 Hz one-pole, gain 0.72) drives a leaky integrator
  with the leak pole at 35 Hz (1/f flux law + winding loss).
- Saturated remainder uses tanh(x) - x: odd-symmetric, 3rd-order-only, so the
  thickening stays in the odd (YIN) harmonic family and vanishes quadratically
  at low level.
- Engagement follows the YIN macro (silent at YIN = 0); depth scaled by
  48000/fs keeps the response sample-rate and oversampling invariant.
- Saturated waveform is DC-blocked (120 ms) before injection: no integration
  drift reaches the output. Digital silence keeps both flux states at exactly
  zero. Dry path bit-unchanged. No new public parameters.

## Gates (all run 2026-09-16, build /private/tmp/yinyeng-qcheck-build)

1. Build YinYengDSPTests / YinYengPluginTests / YinYengQualityRender /
   YinYeng_VST3: PASS (exit 0).
2. YinYengDSPTests: PASS, including new contract
   testFluxLowBandSaturationContract (80 Hz -> 240 Hz third harmonic present,
   below 0.25 of fundamental; digital silence stays bit-silent).
3. YinYengPluginTests: PASS (public contract).
4. ctest: 9/9 passed.
5. AQG core suite: PASS
   (report /private/tmp/yinyeng-aqg-wave2b-20260916/report.md), including
   yinyeng.low_bass_protection (80 Hz residual < 65% of 2 kHz residual).
6. Installed VST3 sha256:
   4f2926f5476a11ed21cf56b37e82ab7b544514b2a4f9a335bca7ae868054f4a9
   (~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3; previous copy moved to
   ~/.Trash/YinYeng.vst3.prev-wave2b-*).
7. pluginval strictness 10, rates 44100/48000/96000, blocks
   64/128/256/512/1024: SUCCESS
   (reaper/out/host-validation-20260916-wave2b).

## Not proven

- Human listening was NOT performed (skipped by explicit user policy:
  "skip listen, show result text"). No sound-character claim beyond the
  measured contracts above is made.
- Ableton Live host gate not re-run this wave; pluginval is a generic host
  validation, not a Live compatibility proof.
