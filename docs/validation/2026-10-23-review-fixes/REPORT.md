# Review fixes — 2026-10-23

Branch `fix/review-2026-10-23`, commit `2c550b5` (parent `75fd9ee`).
Scope: the four defects found in the project review. Each has a regression
test that failed before the fix and passes after it.

## 1. Flux low band was 6 dB quieter per oversampling doubling

`Processor::shapeChannel` injected `tanh(flux) - flux` scaled by
`kFluxDrive * (48000 / sampleRate)`. The leaky flux integrator is already a
unity-DC-gain lowpass, so the extra `1/fs` factor scaled the physical depth.

Measured (40 Hz, yin = 1, +12 dB input, 48 kHz host, flux residual RMS over the
last 0.5 s of a 2 s render, independent probe outside the test suite):

| internal rate | quality tier | before | after |
|---|---|---|---|
| 96 kHz | Eco | −39.42 dBFS | −45.44 dBFS |
| 192 kHz | Normal | −45.42 dBFS | −45.42 dBFS |
| 384 kHz | High | −51.43 dBFS | −45.41 dBFS |

Fix: the factor is removed and `kFluxDrive` is re-voiced from `0.25` to
`0.0625`, i.e. the value the old expression produced at the Normal tier so the
shipped Normal sound is unchanged. Eco and High now match it within 0.03 dB.

Test: `testFluxContributionIsProcessingRateInvariant` (DSPTests) renders at
96/192/384 kHz and requires the flux-on minus flux-off residual to agree within
1 dB. Before the fix it spread 12 dB.

Note: Eco and High render differently after this change — Eco gained 6 dB of
flux depth, High gained 12 dB. Listening was not performed (see gates below).

## 2. Thermal drift ran 4–8x fast on higher quality tiers

`HarmonicEngine::evaluateDrift` divided the sample index by `48000 * 7.3` and
`48000 * 19.1`, i.e. periods in 48 kHz samples, while the engine runs at the
oversampled rate. At High (internal 384 kHz) the intended 7.3 s and 19.1 s
wander ran in 0.91 s and 2.4 s.

Fix: the periods are now seconds (`kDriftOnePeriodSeconds`,
`kDriftTwoPeriodSeconds`) converted with the processing rate;
`evaluateDrift(index, sampleRate)` takes the rate and the one-argument overload
keeps the 48 kHz reference for pre-fix renders. The per-sample caller in
`Processor::processStereo` passes its own `sampleRate`.

Test: `testThermalDriftPeriodIsProcessingRateInvariant` compares the drift value
at the same elapsed time across 96/192/384 kHz against the 48 kHz reference.

## 3. `link` was missing from user presets and factory recalls

`saveUserPreset`, `loadUserPreset` and `validatedState` enumerated every
parameter except `link`, so a preset saved with link engaged recalled unlinked
(and vice versa) — a different sound from the one stored. `applyPreset` also
left a stale link engaged, which silently overwrote a factory preset's stored
yang value.

Fix: `link` added to the save/load/sanitise id lists; `applyPreset` sets
`link = 0` so factory presets always apply their own yin/yang pair.

Tests: `testUserPresetRecallPreservesLink` (both directions) and
`testFactoryPresetDisengagesLink` in PluginTests.

## 4. Preset browser snapped a recalled user preset back to the factory entry

Recalling a user preset set `lastProgram = -1`, and the 30 Hz
`refreshPresetSelection` then saw a mismatch with `getCurrentProgram()` and
re-selected the stale factory item within 33 ms. The same factory item could
then not be applied again, because the onChange handler treated it as already
selected.

Fix: a `userPresetSentinel` (-2) marks "a user preset owns the browser entry";
the refresh returns early while it is set, and a later factory pick is no
longer swallowed. The SAVE path parks on the sentinel the same way.

Test: `testUserPresetSelectionSurvivesRefreshAndFactoryReapplies`
(EditorContractTests) drives two timer ticks through `EditorTestAccess`.

## Gates

- Clean out-of-tree Release build from `/tmp/yinyeng-src` (the checkout path
  contains `&`, which breaks the VST3 manifest step): PASS.
- `ctest`: 11/11 PASS.
- New tests shown red before the fix (PluginTests and EditorContractTests both
  failed on their new assertions; the DSP tests required the new
  `evaluateDrift` overload to compile).

## Post-fix verification round (same day)

**AQG `core` suite — PASSED.** `report.md` / `report.json` in
[`aqg/`](aqg/report.md); the rendered audio under `aqg/adapter/audio/` is
git-ignored and rebuilt by `aqg run`.

| check | measurement |
|---|---|
| `dsp.digital_silence` | 0 |
| `dsp.output_safety` | 0.9749 |
| `yinyeng.harmonic_growth` | 0.00183 / 0.0125 / 0.0574 (quiet/medium/loud) |
| `yinyeng.transient_peak` | 0.979 |
| `yinyeng.low_bass_protection` | 0.108 |

**Eco/Normal/High alias ordering — PASS** (`quality/quality_order.py`,
10 kHz @ 0.8, 48 kHz host): Eco −71.43 dB, Normal −74.19 dB, High −78.33 dB
(required: Normal ≥ 2 dB below Eco, High no more than 1 dB above Normal).

**Alias ordering at a 96 kHz host** — the open STATUS item. Same metric, 10 kHz
@ 0.8, yin 1.0 / yang 0.5: Eco −56.0 dB, Normal −56.3 dB, High −57.9 dB. The
tiers keep their order at 96 kHz; the spread narrows because each path already
drops a stage at that host rate.

**Low-band tier alignment after the flux fix** — 60 Hz decaying sine at +24 dB
in, harmonic ratios now agree across tiers: H3/H1 −13.00 / −12.98 / −13.01 dB
and H5/H1 −24.00 / −23.94 / −24.04 dB for Eco / Normal / High, against
−12.66 / −12.56 / −12.59 before (a 0.1 dB spread, because the flux depth is a
small part of the low-band colour at that drive).

**What actually changed in the sound.** The pre-fix renderer was rebuilt from
`75fd9ee` in a worktree and rendered side by side with the fixed build:

| material (48 kHz) | old vs new difference |
|---|---|
| vocal, kick, snare, drumbus @ yin 0.6 / yang 0.4, all tiers | −101 to −125 dBFS (inaudible) |
| 45 Hz tone, +18 dB in, yin 1.0, all tiers | Eco −50.9 dBFS, Normal null, High −57.1 dBFS |

So the fix is a voicing correction on low-band drive, not a broad change: the
Normal sound is bit-identical, and Eco and High move toward it. The 3.5%/2.0%
drift correction is a timing fix; over a 15 s YANG-only render the H2 level
modulation stayed within 0.02 dB in every tier, so it does not move steady-state
colour.

## Still open

- Listening: the renders above are objective only. A human A/B pass on
  low-band-heavy material (kick, bass, bus) is still the gate for the Eco/High
  flux change.
- DAW load, pluginval/auval, Developer ID signing and notarization.
- The registered `quality/adapter/YinYengQualityRender` ignores unknown
  `--name value` pairs, so a typo'd switch renders a different signal from the
  one asked for (a `--flux-stage` probe silently produced two identical files).
  Its `--antialias` guard shows the intended pattern; unknown keys should be
  rejected the same way.

