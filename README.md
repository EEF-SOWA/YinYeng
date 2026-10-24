# YinYeng

YinYeng is a JUCE audio effect that blends program-dependent odd and even
harmonic colour through two primary macros. The full-band dry signal remains
intact while protected nonlinear paths add the harmonic residual.

## Current product surface

- Yin odd-harmonic and Yang even-harmonic macros
- Input, parallel mix, output, Auto Gain and bypass controls
- Eco, Normal and High oversampling depth: the same engine at 1, 2 or 3 half-band stages (Eco about half the CPU of Normal, High about twice; all three report the same latency and none of them changes the character of the sound). See [`docs/plans/2026-10-24-eco-tier-decision.md`](docs/plans/2026-10-24-eco-tier-decision.md)
- 24 factory presets plus state-backed user presets
- JADE, CELADON, VERMILION, MOONLIGHT and TRIGRAM editor skins
- VST3, Audio Unit and Standalone macOS targets

## Build and test

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The project defaults to a Universal 2 macOS build when no architecture is
specified. WDF-based Yang circuit colour is enabled by default.

The VST3 manifest step fails when the checkout path contains a shell
metacharacter such as `&` (CMake emits the bundle path unquoted). Build
release artefacts through a clean path, e.g.
`ln -s <repo> /tmp/yinyeng-src && cmake -S /tmp/yinyeng-src -B /tmp/yinyeng-rel`.

## Evidence

- [`TEST_REPORT.md`](TEST_REPORT.md): dated engineering verification notes
- [`docs/sound-quality-review/2026-09-06-tuned/REPORT.md`](docs/sound-quality-review/2026-09-06-tuned/REPORT.md): latest objective sound review
- [`docs/sound-quality-review/2026-09-06-tuned/BEFORE-AFTER.md`](docs/sound-quality-review/2026-09-06-tuned/BEFORE-AFTER.md): high-frequency refinement comparison
- [`docs/ui-skins/2026-09-06/`](docs/ui-skins/2026-09-06/): current editor render set

Automated DSP, build and render evidence does not by itself prove DAW loading,
subjective listening quality, Developer ID signing or notarization. Those gates
must be recorded separately before a release claim.

## Third-party software

See [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md).
