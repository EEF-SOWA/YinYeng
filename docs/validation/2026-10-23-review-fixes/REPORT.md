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
- Not covered here: DAW load, pluginval/auval, listening quality, Developer ID
  signing and notarization. The two DSP changes alter Eco and High output, so
  a listening pass and a fresh `quality/` run are required before a release
  claim.
