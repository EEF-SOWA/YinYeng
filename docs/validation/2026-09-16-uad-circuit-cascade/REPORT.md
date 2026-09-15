# UAD-style circuit cascade - 2026-09-16

## Scope

Two measured DSP upgrades targeting the UAD analog-quality gap, applied to
YANG only (YIN untouched):

1. Signal-dependent valve bias + WDF-primary circuit path. A dedicated slow
   follower (20/180 ms, 25 ms glide) biases the WDF single-diode operating
   point with program level; the diode residual is now the primary circuit
   signal (was a 25% blend), and a parabolic rectification term
   h^2 * (1 - 0.5 h^2) adds transformer-style density. Bias coefficients are
   precomputed in prepare(); no per-sample exp().
2. Stereo component-tolerance detune. The right channel YANG circuit runs
   with diode Is x1.045 and compensated source resistance, emulating real
   L/R part spread. Left channel keeps reference values, so mono renders
   stay bit-identical. Applied in prepareToPlay only for stereo layouts.

Deliberately deferred (cost vs. gap): full ZDF nodal circuit sim, analog
noise floor, oversampler phase redesign.

## Contracts preserved

- Digital silence in -> silence out (YANG bias terms all multiply the signal).
- YANG=even: asymmetry probed inside the stage existing even projection.
- Macro authority/normalisation constants unchanged.
- Parameter IDs, quality paths, latency reporting unchanged.

## Evidence (this build only)

- Build: /private/tmp/yinyeng-qcheck-build
- YinYengDSPTests PASS (exit 0), incl. two new tests:
  - testComponentTolerancePreservesEvenSymmetry
  - testStereoToleranceCreatesChannelSpread (matched=0.0 vs detuned=9.15e-4)
- CTest 9/9 PASS (5.13 s)
- AQG core suite PASSED: /private/tmp/yinyeng-aqg-uad-20260916/report.md
  (silence 4.89e-11, nonfinite contained, yang even dominance 328.5,
  harmonic growth monotonic 0.00245 -> 0.0197 -> 0.0545, wet peak 0.9725)
- pluginval 1.0.4 strict-10, seed 91620261, 44.1/48/96 kHz, 64-1024 smp:
  SUCCESS (reaper/out/host-validation-20260916-uad/)
- Installed VST3 SHA-256: 53bed28cbd1bfdebddba335ebf4cf65b027dd745e946b943ea9d87325e932d6d
- Previous install moved to ~/.Trash/YinYeng.vst.prev-uad-20260916-012104

## Not proven here

- Human listening (blind A/B) - not run; sound-quality claim is limited to
  the objective gates above.
- Ableton Live / REAPER host sessions - not run this pass (user deferred
  REAPER; Live revalidation recommended before relying on this build daily).
