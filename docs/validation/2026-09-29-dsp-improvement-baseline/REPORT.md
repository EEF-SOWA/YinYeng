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

## 96 kHz ordering: a retracted finding, and the corrected result

**Retraction.** An earlier revision of this section reported that the
quality-ordering gate fails at 96 kHz, with Eco/Normal/High collapsing to
within 0.8 dB, and attributed that to `harmonicDriveCutoff()`. The measurement
was wrong and the conclusion is withdrawn. The cause was the analysis window
chosen for 96 kHz. The shipped 48 kHz gate analyses 16,384 - 4,096 = 12,288
samples, which is exactly 2,560 cycles of the 10 kHz drive. The first 96 kHz
pass raised `DURATION_SAMPLES` to 32,768, leaving 28,672 analysed samples =
2,986.67 cycles. A non-integer window leaks the 0 dBFS fundamental into every
folded bin at roughly -65 to -75 dB; that leakage is independent of the
quality mode because the fundamental is, which is exactly the flat
-61.6/-62.1/-62.4 dB result the retracted table showed. The per-bin breakdown
that exposed this is in `evidence/quality-order-96k-bins.txt`: every folded
bin sat at a near-identical level across all three modes, which alias energy
that oversampling is meant to remove cannot do.

The drive-cutoff mechanism proposed for the flat result is therefore
unsupported and should not be carried forward. `harmonicDriveCutoff()` was
not measured and no claim about it stands.

**Corrected measurement.** Re-running the gate's own `measure_quality_order()`
with the window held at 2,560 analysed cycles at both rates
(`evidence/quality-order-96k.py`), shipped blend 0.35:

| Rate | analysed samples | Eco | Normal | High | High - Eco | verdict |
| --- | ---: | ---: | ---: | ---: | ---: | --- |
| 48 kHz | 12,288 | -71.30 | -74.05 | -78.26 | -6.96 | pass |
| 96 kHz | 24,576 | -75.55 | -79.70 | -85.95 | -10.40 | pass |

The ordering holds at 96 kHz and the High-minus-Eco spread is wider than at
48 kHz, which is the expected direction for a higher host rate. Across the
whole blend sweep at 96 kHz the spread is -8.55, -10.22, -10.40, -10.43,
-10.48 and -10.56 dB for blends 0.00 through 1.00, and every blend passes.
At 96 kHz the Eco column is nearly flat across the sweep (-75.57 to -75.45)
while it moves 10.4 dB at 48 kHz, so the blend knob's Eco alias cost that pins
it from below at 48 kHz is a 48 kHz effect; the pin itself is unchanged
because the shipped gate runs at 48 kHz.

**What to keep from this.** Adding a 96 kHz variant to `quality_order.py` is
still reasonable, and the window must stay an integer number of drive cycles at
every rate it runs. The 48 kHz gate already satisfies this by construction;
any new rate should derive its duration from the cycle count rather than from
a fixed sample figure.

Stage-2 full build at blend 0.35 passed CTest 11/11 with all targets built
(`evidence/ctest-b0.35.log`). The 96 kHz check is reproducible with the script
kept at `evidence/quality-order-96k.py`. As with stage 1, this is an offline
source/build/render result: CTest, pluginval/auval, DAW recall and load,
level-matched listening, and installed-binary evidence remain separate gates,
and the candidate here is the unchanged shipped 0.35.
