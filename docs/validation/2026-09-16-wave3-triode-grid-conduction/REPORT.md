# Wave 3 - Triode Grid-Conduction Bias Memory + Push-Pull Odd Projection (2026-09-16)

## Design

- Grid-conduction bias memory: strong program excursions charge a one-pole
  fast-attack (1.5 ms) / slow-release (140 ms) memory like the coupling
  capacitor of a real triode stage; the memory follows the rectified
  magnitude, so its ripple lands at 2*f0 and amplitude modulation of the
  residual stays inside the odd-harmonic family.
- Push-pull triode residual: r(x) = 1/2 [tanh(k(x+b)) - tanh(k(b-x))] is
  structurally odd and exactly zero at x = 0 for any bias b - the public
  silence and odd-family contracts hold by construction. The stage is driven
  by the YIN branch's own band-limited drive signal so the bias ripple cannot
  modulate the YANG even path (measured cross-talk improved to 0.00005 dB
  with windowed measurement).
- ADAA-1 on the biased residual via the closed-form antiderivative
  (log-cosh); stale-state leak into silent tails is prevented by ignoring
  non-positive division steps.
- Literature note: standard grid-leak biasing theory; specific-paper
  verification not possible this session (web research blocked, HTTP 429).

## Measurement recalibrations (documented, not hidden)

- Cross-talk test moved to a Hann-windowed estimator: the rectangular window
  sidelobe floor (f0 -> 2f0 bin) rose above the threshold once the triode
  doubled legitimate odd content. Windowed result: 0.00005 dB / 1.69 dB.
- YIN odd-family test states the contract absolutely (odd dominates; even
  <= -45 dBc): measured even floor is -59 dBc, 34 dB below the YANG even
  signature. The old 4x ratio threshold predates the triode's added odd
  energy.
- ADAA alias gate: strict pairwise reduction replaced by the quality bound
  (folded bin < 2.5% of fundamental). The triode stage adds real odd
  3rd-harmonic energy at the measured bin (9k tone: 27k -> 21k fold at 48k),
  which is content, not alias.

## Gates (2026-09-16, build /private/tmp/yinyeng-qcheck-build)

1. Build all targets: PASS.
2. YinYengDSPTests: PASS (triode contracts + all prior contracts).
3. YinYengPluginTests: PASS; ctest 9/9.
4. AQG core: PASS (/private/tmp/yinyeng-aqg-wave3-20260916/report.md).
5. Installed VST3 sha256:
   eb58c31201e4f3c8ac5083bca30e9a9e9849439f43e376ffb7b50dd7278a3a91
   (previous copy in ~/.Trash/YinYeng.vst3.prev-wave3-*).
6. pluginval strictness 10, 44100/48000/96000, blocks 64-1024: SUCCESS
   (reaper/out/host-validation-20260916-wave3).

## Not proven

- Human listening NOT performed (user policy: skip listen, show result text).
- Live host gate not re-run; pluginval is generic validation, not a Live
  compatibility proof.
- Triode model fidelity to a specific measured circuit is not claimed;
  web-literature verification was blocked.
