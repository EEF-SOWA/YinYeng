# DSP improvement baseline and stage isolation

Date: 2026-09-29. Source starting point: `342d69c` (clean worktree before
this change). This report records the first implementation gate of the DSP
improvement plan; it is an offline source/build/render result, not a listening
or installed-host result.

## Build and behavior-preserving cleanup

- Out-of-tree arm64 Release, WDF enabled, plug-in enabled:
  `/private/tmp/yinyeng-dsp-plan-20260929`.
- The local JUCE source was `/Users/sungha/JUCE`. The pinned chowdsp_wdf
  source was reused from `build-uad-ref/_deps/chowdsp_wdf-src`; vendored
  eon_dsp revision was `41f2b23c51ca7525d4dea734471fe266c17a855b`.
- CMake voicing defaults include `CIRCUIT_BLEND=0.35`,
  `LEVEL_DENSITY=1.5`, `FUND_COMP=1.0`, `ODD_TOPOLOGY=0`.
- `HarmonicEngine.cpp`'s no-definition fallback for `LEVEL_DENSITY` was
  `1.0`, unlike the CMake default `1.5`. It now matches `1.5`. Standard
  CMake builds already define the knob and retain their signal behavior.
- CMake now rejects out-of-range circuit blend, level density, fundamental
  compensation, and non-binary odd topology at configure time. Probes with
  `-DYINYENG_LEVEL_DENSITY=2` and `1.6` failed as intended; the normal
  configuration and a scientific-notation blend value (`3.5e-1`) succeeded.
  The preprocessor confirmed the no-definition fallback is `1.5f`.
- Full build and CTest: **11/11 passed** after the edit. A 96 kHz plug-in
  renderer output was byte-identical before and after the edit (`cmp`).

Artifact SHA-256 after the edit:

| Artifact | SHA-256 |
| --- | --- |
| Plug-in path renderer | `8b78acdd68c5e7962da70b3099aee40d5f1032685fd69eb1654ab7d8d0cfd863` |
| Built VST3 inner executable | `a68806c6d3318712f4b91dc63b5bc8fbbbd76a6f51058a4b532ae01d35bc4d30` |
| Built AU inner executable | `6985bc528868d9d744e54d3e5fbe25c231c8c283742ee6b5a41f9de33cbecfa4` |

## Stage isolation

The existing `quality/shaper_probe.py` ran at 48 kHz with the DSP-only
renderer, Auto Gain off. It compares matched builds differing only in WDF
enablement. The direct renderers' SHA-256 values were
`67202d5cc23ba1275e8a4c76fa75ed0a8550a69eae4e211192fa0ecdfd5bdddc`
(WDF on) and
`ce3197c875c7713e738dc984712c09bf51b6012139244996751a0c78623b4003`
(WDF off). Values are median dB over the probe's existing macro cases.

| DSP path | 10 kHz alias | 19 kHz alias | YANG THD | IMD |
| --- | ---: | ---: | ---: | ---: |
| WDF on | -62.54 | -95.38 | -32.17 | -40.16 |
| WDF off | -65.93 | -105.18 | -31.68 | -39.64 |

With WDF disabled, folded energy fell by 3.39 dB at 10 kHz and 9.80 dB at
19 kHz, while THD and IMD changed too. This establishes a tradeoff in this
probe, not a reason to remove WDF from the product. The command was:

```sh
python3 quality/shaper_probe.py \
  --renderer /private/tmp/yinyeng-dsp-direct-20260929/YinYengQualityRender --label wdf-on \
  --renderer /private/tmp/yinyeng-dsp-nowdf-20260929/YinYengQualityRender --label wdf-off \
  --quality 0
```

The DSP-only renderer's `--antialias` switch compared the same WDF-on build
with antiderivative antialiasing on/off. Input: 48 kHz, 512-sample blocks,
10 kHz sine at amplitude 0.8, Auto Gain off. Each case rendered 48,000
samples; the existing `analyse_alias()` measured the final 24,000 samples.
This protocol differs from the median probe above, so the two tables should
not be compared directly.

| Macro case | ADAA on alias | ADAA off alias |
| --- | ---: | ---: |
| YIN only | -52.20 dB | -29.20 dB |
| YANG only | -66.31 dB | -38.82 dB |
| Balanced (YIN 0.7, YANG 0.5) | -59.52 dB | -33.09 dB |

ADAA therefore has a large measured contribution to alias control in this
specific probe. Keep it enabled while investigating the remaining WDF-path
folding.

## Host-rate policy and next gate

`harmonicDriveCutoff()` intentionally keeps the internal oversampled path at
12 kHz, even when a higher host rate could support a wider band. The existing
`docs/sound-quality-review/2026-09-15-host-rate-air/REPORT.md` records why:
widening the band can cost alias rejection and quality ordering. The code was
not changed here. DSP-only and plug-in renders traverse different filters and
latencies, so a direct difference is not evidence that this policy is wrong.

The next sonic candidate should sweep the existing WDF blend build knob
around 0.35, retaining matched H2-H9, IMD, bass, transient, and alias
measurements at 48 and 96 kHz on the plug-in path. A candidate only advances
after level-matched listening; CTest, pluginval/auval, DAW recall, and
installed-binary evidence remain separate gates.

## Stage 2: WDF circuit blend sweep at the shipped voicing

The next gate named above was a sweep of the blend knob around the shipped
0.35. The earlier sweep in
`docs/2026-09-22-eon-dsp-core-adoption/REPORT.md` was taken at
`LEVEL_DENSITY=1.0`; the shipped default is now `1.5`, so the interaction had
not been measured and the pin had to be re-established rather than assumed.

Six plug-in-enabled Release builds were configured from the same source with
only `-DYINYENG_CIRCUIT_BLEND` varying; every other voicing value matched the
shipped cache (`FUND_COMP=1.0`, `ODD_TOPOLOGY=0`, `COMP_SCALE=0.95`,
`COMP_TAPER=1.1`, `TRIODE_TRIM=0.55`, WDF on). Local JUCE was `/Users/sungha/JUCE`
and the pinned `chowdsp_wdf` source was reused from
`build-uad-ref/_deps/chowdsp_wdf-src`; vendored eon_dsp stayed at
`41f2b23c51ca7525d4dea734471fe266c17a855b`.

| Blend | renderer SHA-256 (prefix) |
| --- | --- |
| 0.00 | `ae948866045ea352` |
| 0.20 | `e3a14e13f0e68df3` |
| 0.35 | `befb55a18ef462d7` |
| 0.50 | `12ab32b88a5d6cc5` |
| 0.70 | `48c24e59bb7c6bd9` |
| 1.00 | `25ee4cd6c6fa8448` |

A measurement trap is worth recording, because it invalidated a first pass.
An initial sweep configured `-DYINYENG_BUILD_PLUGIN=OFF` produced a DSP-only
`YinYengQualityRender`, in which `quality` is accepted but the
`YINYENG_RENDER_PLUGIN=0` branch runs `yinyeng::Processor` directly and never
builds the Eco/Normal/High oversampling paths. All three quality modes then
rendered identically, and `quality_order.py` failed every blend with
"Normal alias median -64.05 dB did not improve over Eco -64.05 dB". That is an
absent-oversampler artefact, not a regression. The quality-ordering gate is
only meaningful on a plug-in-enabled renderer; the plugin-off median table in
the stage-isolation section above is still valid because it compares WDF
on/off, not quality modes.

On the corrected plug-in builds at 48 kHz, `quality_order.py` gives:

| Blend | Eco | Normal | High | ordering gate |
| --- | ---: | ---: | ---: | --- |
| 0.00 | -74.55 | -74.06 | -78.28 | fail: Normal 0.49 dB better than Eco, needs 2.00 |
| 0.20 | -73.40 | -74.06 | -78.27 | fail: Normal 0.66 dB better than Eco, needs 2.00 |
| 0.35 | -71.30 | -74.05 | -78.26 | pass |
| 0.50 | -69.42 | -74.05 | -78.26 | pass |
| 0.70 | -66.59 | -74.04 | -78.25 | pass |
| 1.00 | -64.14 | -74.02 | -78.23 | pass |

The pin from below reproduces at the new density: 0.20 is the last failing
value and 0.35 is the lowest passing one, so the shipped value stands. Raising
the blend keeps buying alias on Eco (7.2 dB from 0.35 to 1.00) and keeps
losing YANG in-band density, and the `quality/shaper_probe.py` medians at 48 kHz
move monotonically with it (alias10 -78.28 to -78.23 dB, yang_thd -28.14 to
-41.46 dB, imd -29.61 to -34.65 dB over 0.00 to 1.00). As in the 2026-09-22
sweep, the knob is a density-versus-Eco-alias trade rather than an
intermodulation lever, and the ordering gate still pins it at 0.35.

## New finding: the ordering gate does not hold at 96 kHz

The stage-2 sweep exposed a gap the 48 kHz gate cannot see. Re-running the
gate's own measurement code at 96 kHz (same cases, `DURATION_SAMPLES` raised to
32,768) on the shipped blend 0.35 build:

| Rate | Eco | Normal | High | verdict |
| --- | ---: | ---: | ---: | --- |
| 48 kHz | -71.30 | -74.05 | -78.26 | pass |
| 96 kHz | -61.65 | -62.12 | -62.43 | fail: Normal 0.47 dB better than Eco, needs 2.00 |

The same check across the whole sweep at 96 kHz gives a High-minus-Eco spread
of -0.79, -0.78, -0.78, -0.78, -0.77 and -0.77 dB for blends 0.00 through 1.00
against -3.73, -4.87, -6.96, -8.84, -11.65 and -14.09 dB at 48 kHz. The 96 kHz
spread neither grows with the blend nor ever reaches the 2 dB the gate asks
for, so this is a property of the shipped signal path at high host rates rather
than of the blend setting.

The likely cause is `harmonicDriveCutoff()` in `Source/DSP/YinYengDSP.cpp`,
which deliberately holds the internal harmonic band at 12 kHz rather than
widening it for a higher host rate so that the quality paths do not spend extra
bandwidth on alias-prone content. At 96 kHz that would leave so much room above
the drive band that the 2x/4x oversampling has little alias-prone energy left
to suppress, collapsing the quality modes toward each other. That mechanism is
consistent with the flat measurement but is not independently proven here;
confirming it would mean varying the cutoff and re-measuring.

This is a pre-existing, structural characteristic, not a regression from the
stage-1 or stage-2 edits: the cutoff policy and the gate's 48 kHz-only
`SAMPLE_RATE` both predate this work, and nothing in this session's diff touches
`harmonicDriveCutoff` or the quality-path oversampling. The practical
consequence is that the current ordering guarantee is a 48 kHz guarantee. It
should not be described as holding at 96 kHz, and a host-rate ordering test
would be a reasonable addition to the gate. No code change is proposed here:
raising the internal band at 96 kHz is exactly the trade the existing comment
warns against, and it is a CPU-versus-alias product decision rather than a
cleanup.

Stage-2 full build at blend 0.35 passed CTest 11/11 with all targets built
(`evidence/ctest-b0.35.log`). The 96 kHz check is reproducible with the script
kept at `evidence/quality-order-96k.py`. As with stage 1, this is an offline
source/build/render result: CTest, pluginval/auval, DAW recall and load,
level-matched listening, and installed-binary evidence remain separate gates,
and the candidate here is the unchanged shipped 0.35.
