# YinYeng

YinYeng is a JUCE audio effect that blends program-dependent odd and even
harmonic colour through two primary macros. The full-band dry signal remains
intact while protected nonlinear paths add the harmonic residual.

## Current product surface

- Yin odd-harmonic and Yang even-harmonic macros
- Input, parallel mix, output, Auto Gain and bypass controls
- Eco, Normal and High oversampling modes (default High, the highest-CPU tier; saved sessions keep their stored tier)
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

## Code review

All changes go through the tier-based review standard in
[`CODE_REVIEW.md`](CODE_REVIEW.md): severity taxonomy, per-area checklists
(DSP core, plug-in layer, editor, build/CI, quality tooling), required
approvals per tier, and the evidence block every PR must fill in. Owners are
listed in `.github/CODEOWNERS`; the PR template carries the checklists.

Sound-affecting changes additionally answer to the gate ladder in
[`docs/sound-quality/TOP-TIER-SOUND-PROGRAM.md`](docs/sound-quality/TOP-TIER-SOUND-PROGRAM.md),
which defines the measurable conditions for a top-tier quality claim.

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
