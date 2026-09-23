# UAD reference suitability check

Date: 2026-09-22  
Project checkout: Yin&Yeng, HEAD `99aa2fd`  
Purpose: decide whether the installed UAD plug-ins are suitable reference devices for Yin&Yeng sound development.

## Installed products

The following VST3 bundles and matching AU components were present under
`/Library/Audio/Plug-Ins`:

| Product | VST3 version | VST3 inner executable SHA-256 | Reference role |
|---|---:|---|---|
| UA 610-A | 1.0.15 / build 1241 | `fc7a31e77fe296a1128f11b095e2b2993eddaa16c5d7be4216f52f9e961fc500` | primary tube preamp / transformer colour |
| UA 610-B | 1.0.15 / build 1248 | `fdfef1c38dbf9d21ba6c01c28bf86ae599e51af5d70f7677282f50eb15b9c591` | primary modern 610 preamp colour |
| Pultec EQP-1A | 1.2.16 / build 1279 | `e47e4125777bdc3fc4cb4dcc2299ddf52b7dfa85e230b528c05bb4b1d0ffdf23` | EQ curve, insertion colour, broad tonal balance |
| Teletronix LA-2A Tube Compressor | 1.0.8 / build 787 | `520b6d9451aee68546a5cf48a3885b8ac291fb4e46313b256b24d3ad2ccaecfa` | optical compression, slow recovery, tube output colour |
| UA 1176 Classic FET | 1.0.3 / build 305 | `3554ae3ebe602a83afcc7e66d8a1691f5b1e611fb221edaa35af22b208730f03` | transient compression and aggressive FET colour |

Yin&Yeng VST3 used for the comparison was the installed user copy, inner
executable SHA-256 `6b9a6ee3c4610b4288badc7422e07a43a432d8129753d5b7f1bed5843aee4bdf`.

## Renderer smoke and baseline measurement

All six VST3 bundles opened and rendered a 48 kHz, stereo, 512-sample-block,
1-second, 1 kHz sine at -18 dBFS through `soundcraft`. The shared renderer
SHA-256 was `232a1a0ca093c9ed13365fe1db0de91003d9d6a2774fe32254e338a6eb9f8a`.
These are default-state measurements; no UAD parameter map was assumed.

| Product | Tone transfer | THD | Result |
|---|---:|---:|---|
| 610-A | -0.008 dB | 0.0719% | finite render |
| 610-B | -0.049 dB | 0.1138% | finite render |
| Pultec EQP-1A | +1.128 dB | 0.0016% | finite render |
| LA-2A Tube Compressor | +5.591 dB | 0.2181% | finite render |
| UA 1176 Classic FET | -2.343 dB | 0.0506% | finite render |
| Yin&Yeng (Yin/Yang 0.8 test state) | +1.889 dB | 0.4813% | finite render |

The Pultec result agrees with UA's manual, which documents approximately
1.13 dB inherent EQP-1A insertion boost. This validates the measurement path;
it does not establish perceptual similarity. The LA-2A and 1176 results also
show why default-state output level must be matched before a listening test.

## Decision

The installed set is appropriate and sufficient for the first Yin&Yeng
reference round:

1. Use 610-A and 610-B as the primary reference pair for input-dependent tube,
   transformer, operating-point and harmonic-density behaviour.
2. Use EQP-1A with EQ controls flat for pass-through colour, then separately
   for low-frequency boost/cut interaction and high-frequency shelf shape.
3. Use LA-2A with compression minimized to isolate amplifier colour, then use
   controlled gain reduction to compare program-dependent recovery.
4. Keep 1176 as a transient/dynamic reference. Its fast time constants,
   compression-dependent distortion and All-Button mode are not a direct
   substitute for Yin&Yeng saturation.

The current measurements are a reference-path baseline, not a claim that
Yin&Yeng matches UAD. The next required experiment is a parameterized drive
sweep for each product using documented or manually recorded settings,
followed by level-matched blind listening on vocal, bass, drum and full-mix
excerpts.

## Additional installed Brainworx candidates

The machine also contains Brainworx/Plugin Alliance bundles including
`bx_saturator V2`, `bx_console SSL 4000 G`, `bx_townhouse Buss Compressor`,
`bx_clipper`, and `bx_masterdesk Pro`. They are suitable for a second reference
layer covering console nonlinearities, bus compression and clipping, but were
not included in this UAD-only baseline.

Official product descriptions used for role selection:

- UA [610 Tube Preamp & EQ Collection manual](https://help.uaudio.com/hc/en-us/articles/17475989779860-UA-610-Tube-Preamp-EQ-Collection-Manual)
- UA [Pultec Passive EQ Collection manual](https://help.uaudio.com/hc/en-us/articles/7183176266260-Pultec-Passive-EQ-Collection-Manual)
- UA [LA-2A Tube Compressor manual](https://help.uaudio.com/hc/en-us/articles/19378009641748-LA-2A-Tube-Compressor-Manual)
- UA [1176 Classic FET Compressor manual](https://help.uaudio.com/hc/en-us/articles/34530260482324-1176-Classic-FET-Compressor-Manual)
+
## Parameterized drive sweep

Date: 2026-09-22. Purpose: turn the default-state smoke test above into a
comparison that actually exercises each device's input-dependent colour.

### Parameter addressing

soundcraft sets parameters by VST3 index. UAD exposes its parameters with IDs
"48", "49", ... in index order, confirmed for all five products by declaring a
deliberately wrong `parameter_ids` entry and reading the hosted IDs back from
the host's refusal message. Host index is therefore the UAD parameter ID minus
48. The ID-to-control names come from
`<bundle>/Contents/Resources/manifest.json`, which UA ships inside the bundle.
Both facts are recorded in `quality/reference/README.md`.

### What was rendered

36 scenarios across the five devices at 48 kHz, stereo, 512-sample blocks, a
-18 dBFS 1 kHz sine, 1 second, all rendered by the same host
(`232a1a0c...`) in one session, plus two follow-up Yin&Yeng sweeps (a finer
input sweep and a yin x yang macro grid). Manifests live in
`quality/reference/manifests/`.

Measured harmonics come from `quality/reference_harmonics.py`, which takes the
coherent H1-H9 DFT of the settled part of each render after trimming the window
to a whole number of fundamental cycles.

### THD at matched output level

A device's colour is only comparable at the same output level. Interpolating
each device's drive sweep onto a common output level gives:

| Device | THD @ -20 dBFS out | THD @ -15 dBFS out | THD @ -10 dBFS out |
| --- | ---: | ---: | ---: |
| 610-A (Input Hi, Level) | 0.083% | 0.126% | 0.960% |
| 610-B (Gain) | 0.130% | 0.247% | not reached |
| LA-2A (Peak Reduction off, Gain) | 0.066% | 0.113% | 0.196% |
| 1176 (Input, 4:1) | 0.060% | 0.178% | not reached |
| Yin&Yeng (balanced, input) | not reached | not reached | 1.045% |

Yin&Yeng's measured colour at a matched output level is therefore in the same
range as a driven 610-A and well above an LA-2A with compression off. The
quantity of harmonic colour is not the gap.

### Yin&Yeng input sweep (yin 0.5, yang 0.5)

| Input | Output RMS | H1 | H2 | H3 | THD | THD slope |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| +9.0 dB | -10.26 dBFS | -7.25 | -47.57 | -58.13 | 1.005% | |
| +10.5 dB | -8.55 dBFS | -5.54 | -43.82 | -52.86 | 1.293% | 1.28 dB/dB |
| +12.0 dB | -7.00 dBFS | -3.99 | -41.07 | -48.80 | 1.515% | 0.89 dB/dB |
| +13.5 dB | -5.46 dBFS | -2.45 | -38.56 | -45.23 | 1.729% | 0.74 dB/dB |
| +15.0 dB | -3.94 dBFS | -0.93 | -37.00 | -46.54 | 1.739% | 0.03 dB/dB |
| +16.5 dB | -2.81 dBFS | +0.19 | -37.87 | -30.02 | 4.160% | **6.69 dB/dB** |
| +18.0 dB | -2.14 dBFS | +0.83 | -37.75 | -19.82 | 9.961% | **11.28 dB/dB** |
| +19.5 dB | -1.71 dBFS | +1.20 | -36.72 | -15.13 | 15.596% | 9.09 dB/dB |
| +21.0 dB | -1.41 dBFS | +1.43 | -35.89 | -12.53 | 20.473% | 7.80 dB/dB |
| +22.5 dB | -1.18 dBFS | +1.58 | -35.55 | -10.94 | 24.559% | 6.94 dB/dB |
| +24.0 dB | -1.00 dBFS | +1.68 | -35.67 | -9.91 | 27.993% | 6.44 dB/dB |

H1, H2 and H3 are dBFS. The slope column is the growth of THD in dB per dB of
output level.

Two behaviours stand out. H2 stops growing above about +15 dB input and sits
near -37 dBFS for the rest of the range, while H3 climbs 38 dB over the sweep.
The result is a knee: across 1.5 dB of input between +15 and +16.5 dB, THD
growth moves from 0.03 dB/dB to 6.69 dB/dB, and H3 alone jumps 16.5 dB. Above
the knee the device is effectively odd-harmonic only, even at a balanced macro
setting.

### Yin&Yeng macro grid at +12 dB input

Absolute harmonic levels separate cleanly by macro. H2 depends only on yang and
H3 only on yin, which confirms the two shapers drive independent harmonic
families. The fundamental does not: H1 rises with yin, from -5.13 dBFS at yin
0.25 to -1.26 dBFS at yin 1.0, a 3.87 dB change at constant input and constant
output trim. YANG leaves H1 alone.

| yin | H1 (dBFS) | H3 (dBFS) | H2 at yang 0.5 (dBFS) |
| ---: | ---: | ---: | ---: |
| 0.25 | -5.13 | -58.88 | -41.07 |
| 0.50 | -3.99 | -48.80 | -41.07 |
| 0.75 | -2.67 | -42.24 | -41.07 |
| 1.00 | -1.26 | -38.22 | -41.42 |

### Root cause of the knee: the output soft ceiling

The knee is not the harmonic engine becoming more aggressive. It is
`softCeiling` in `Source/DSP/YinYengDSP.cpp` engaging. That function is
transparent at or below 0.8, C1-continuous at the knee, and asymptotically
limited to 0.98. The `input` parameter applies to the dry path, so the dry
amplitude reaches 0.8 at

    0.8 / 10^(-18/20) = 6.354x  ->  +16.06 dB input

Measured: THD growth is still 0.03 dB/dB at +15 dB and jumps to 6.69 dB/dB at
+16.5 dB. Predicted asymptote 0.98 is -0.175 dBFS; the measured worst-case peak
is -0.16 dBFS. Both numbers match, so this attribution is quantitative rather
than a hypothesis.

The ceiling is symmetric (`sign * compressed` on |value|), which is why the
observed distortion is odd-only: H3 rises 38 dB across the sweep while H2 stays
within about 1 dB. Two consequences follow.

- The input control doubles as an output-level control, so above roughly +16 dB
  input the safety ceiling becomes the dominant nonlinearity. The intended
  harmonic character is buried under ceiling clipping at exactly the settings a
  user would reach for to get more colour.
- The ceiling is applied to the wet branch before the mix and before
  `outputGain`, so it does not bound the final output at all when `mix` < 1 or
  `output` > 0 dB. It is a wet-path limiter, not an output safety stage.

#### Independent low-frequency check

A separate agent repeated the sweep at 100 Hz and 500 Hz against the same
installed pre-fix binary, without seeing this analysis first. Both frequencies
put the knee in the same `+15.0` to `+16.5 dB` input bracket, and the high-drive
peak converges to `-0.1769 dBFS` at 100 Hz and `-0.1752 dBFS` at 500 Hz, against
the `0.98` asymptote's theoretical `-0.17548 dBFS`. A knee that does not move
with frequency is what an amplitude-triggered output ceiling predicts; a
frequency-dependent circuit stage would not behave that way.

Evidence: `docs/validation/2026-09-22-uad-reference/evidence/lowfreq-findings.md`
and `.../evidence/harmonics-lowfreq.csv`, SHA-256
`4a4429f956bc42b0f40d5b6541308226b7c2e2ea535fc0458b5219d0462477d5`. The 1 kHz
`+24 dB` peak measured `-0.1600 dBFS`, 0.016 dB away from the low-frequency
values, so the peaks are not identical to the last decimal across frequencies.

### Findings for the sound-quality plan

1. Harmonic quantity is not the gap. Below the ceiling, at a matched -10 dBFS
   output, Yin&Yeng measures 1.045% THD against a driven 610-A's 0.960% and an
   LA-2A with compression off at 0.196%.
2. Gain staging is the real defect. Input drive and output level are the same
   control, and the safety ceiling is the dominant nonlinearity above about
   +16 dB input. A 610-style device separates Input from Output; the 610-B
   sweep confirms the two are independent there. Fixing this is the highest
   value change and does not require a new DSP model.
3. The apparent "even path clamps early" behaviour is a ceiling artifact, not
   evidence about the YANG engine: the symmetric ceiling is odd-only, so H2
   necessarily flattens while H3 climbs once it dominates.
4. The yin macro is not level-neutral. With input fixed, H1 rises from
   -5.13 dBFS at yin 0.25 to -1.26 dBFS at yin 1.0, a 3.87 dB change. The odd
   residual `0.75 x^3 + 0.25 x^5` evaluated on a sine contains a fundamental
   term, so this is expected from the formulation rather than a state bug. It
   couples "odd-harmonic character" to loudness and makes matched-level A/B
   harder.
5. Yin&Yeng's bypass is clean (H2 -282 dB, THD 0.000%) and no configuration in
   this sweep exceeded 0 dBFS output (worst peak -0.16 dBFS).

### Limits of this measurement

Steady-state 1 kHz sine only: no transients, no low-frequency transformer
behaviour, no two-tone intermodulation, and no listening. The ceiling
attribution rests on two matching numbers and on reading the shipped source; it
has not been confirmed by a build that moves the knee. The engine's own
behaviour below the ceiling is only sampled at four points (+9, +10.5, +12,
+13.5 dB input) because the ceiling limits the reachable range. The
matched-output THD figures are interpolated between measured points. Aliases
folding onto harmonic bins were not separately excluded.

### Evidence

- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-all.csv`
  (67 rows: drive sweeps, knee sweep, macro grid), SHA-256
  `2e9dc8af70a515cea548a4fc638343562268b357783a4e0f62deb70d9024eabd`.
- Rendered by host `232a1a0ca093c9ed13365fe1e9db0de91003d9d6a2774fe32254e338a6eb9f8a`
  at 48 kHz, 512-sample blocks, stereo.
- Run directories (soundcraft runs root, git-ignored):
  `uaudio-610-a-20260922-141755-59cd97fc`,
  `uaudio-610-b-20260922-141759-a67dc3de`,
  `uaudio-teletronix-la-2a-tc-20260922-141804-76ebe9a3`,
  `uaudio-ua-1176-20260922-141807-d62f1759`,
  `yinyeng-20260922-141821-e382772b`,
  `yinyeng-20260922-141914-95868b8d`,
  `yinyeng-20260922-141933-59d1339b`.

### Gain-staging fix: the soft ceiling moved to the output stage

Implemented 2026-09-22 on top of `99aa2fd`. One functional change in
`Source/DSP/YinYengDSP.cpp`: `softCeiling` was applied to the pre-mix wet
branch, before the mix and before `outputGain`. It is now applied to the final
output, after both.

    - compensatedWet = softCeiling(wet * compensation)
    - output = mixed * outputGain
    + compensatedWet = wet * compensation
    + output = softCeiling(mixed * outputGain)

At `mix` = 1 and `output` = 0 dB the two forms are the same expression, so the
nominal path is unchanged by construction. That was confirmed by measurement:
every point below the knee is identical to three decimals between the installed
binary and the fix.

#### A/B against the unchanged installed binary

Same manifest, same contract, rendered against the installed pre-fix bundle
(`6b9a6ee3...`), against a control build of `HEAD` (arm64 Release, same source
with no ceiling change, inner executable SHA-256
`7a5b0d4c4d20ae5a34f81baf95cc4a7216a2e0873bbf87c626b80da5bd4f6f61`), and
against the fix build.

The control matters: it rules out the possibility that the installed binary
differs from the current source for unrelated reasons. Over all twelve cases the
control and the installed binary agree to within `1.1e-5 dB` on RMS, THD, H2,
H3 and peak, so the comparison isolates the ceiling move. The largest
difference the fix itself makes is `36.0 dB` in H3 at `trim_in21`.

`yin` = `yang` = 0.5,
Auto Gain off, Quality Normal, 48 kHz, 512-sample blocks, -18 dBFS 1 kHz sine.
"Drive then trim" is `output` = -12 dB; the second block is `mix` = 0.5.

| Scenario | Before: out / THD / H3 / peak | After: out / THD / H3 / peak |
| --- | --- | --- |
| +9 dB, trim -12 dB | -22.26 / 1.005% / -50.9 / -19.16 | identical |
| +12 dB, trim -12 dB | -19.00 / 1.515% / -44.8 / -15.84 | identical |
| +15 dB, trim -12 dB | -15.94 / 1.739% / -45.6 / -12.86 | -15.91 / 1.911% / -41.5 / -12.72 |
| +18 dB, trim -12 dB | -14.14 / **9.961%** / -20.6 / -12.19 | -12.85 / **2.003%** / -43.2 / -9.69 |
| +21 dB, trim -12 dB | -13.41 / **20.473%** / -14.0 / -12.17 | -9.95 / **1.841%** / -50.0 / -6.91 |
| +24 dB, trim -12 dB | -13.00 / **27.993%** / -11.6 / -12.16 | -7.25 / **2.252%** / -35.3 / -4.35 |
| +9 dB, mix 0.5 | -11.09 / 0.553% / -56.1 / -8.04 | identical |
| +12 dB, mix 0.5 | -7.95 / 0.845% / -49.9 / -4.86 | identical |
| +15 dB, mix 0.5 | -4.92 / 0.972% / -50.7 / -1.87 | -4.90 / 1.070% / -46.5 / -1.79 |
| +18 dB, mix 0.5 | -2.57 / 5.219% / -26.3 / -0.10 | -2.53 / 6.084% / -25.4 / -0.24 |
| +21 dB, mix 0.5 | -0.72 / 9.312% / -20.8 / **+1.55** | -1.59 / 17.438% / -15.3 / -0.17 |
| +24 dB, mix 0.5 | +1.14 / 10.586% / -20.0 / **+3.44** | -1.11 / 25.918% / -12.1 / -0.17 |

Levels are dBFS. H3 is relative to H1.

#### What the fix changes

Driving hard and trimming now works. At a fixed -12 dB output trim, raising
input from +18 to +24 dB previously held the output near -13 dBFS with THD
climbing to 28% - the ceiling was the sound. After the fix the output rises
with the drive, which is what a gain stage is supposed to do, and the THD at
the same settings is 1.8 to 2.3%. The ceiling clipping is gone from the driven
settings; what remains is the engine.

The fix also closes an output-safety hole. With `mix` < 1 the dry signal was
added after the ceiling and left unbounded, so the pre-fix build could output
above full scale: +1.55 dBFS at `mix` 0.5 / +21 dB input and +3.44 dBFS at
+24 dB. The post-fix build bounds the actual output at -0.17 dBFS in both
cases.

At `mix` < 1 and hot levels the output ceiling still engages, and post-fix THD
is higher there (25.9% versus 10.6% at +24 dB) because the ceiling now limits
the dry and wet sum as one signal instead of leaving the dry untouched. That is
the intended behaviour of an output safety stage; it is recorded here so the
change is not mistaken for a free improvement at every setting.

#### Validation

- Out-of-tree arm64 Release build at `/private/tmp/yinyeng-ceiling-fix`, Ninja,
  WDF enabled, YANG circuit blend 0.35.
- CTest: 11/11 passed, including `YinYengDSPTests` (which holds
  `testWetPathPeakIsBoundedWithoutAutoGain`, 0.85 <= peak <= 0.99) and
  `YinYengPresetRenderTests`.
- Build-tree VST3 inner executable SHA-256
  `07953a222a1ef5d7217a5f5e1003816a72d2cf57fa49dce3554221f3e47aa8ac`.
- The measurement used the build-tree bundle directly. The installed bundle was
  not replaced, so the installed binary is still `6b9a6ee3...` and pluginval,
  auval, DAW loading, recall and listening are all still open for this change.

#### Newly exposed follow-up

Removing the ceiling exposed the engine's own drive law, and it stopped
responding to level far earlier than a 610-A's: from +18 to +24 dB input at a
-12 dB trim the measured THD moves only 2.003% to 2.252%.

The first explanation offered here - that the odd residual's drive tanh was
already saturated - was wrong. The real cause is the `programWeight` clamp, and
the "Level-tracking harmonic density" section below records the measurement that
identified it, the fix, and the non-monotonic regions that remain.

#### Fix evidence

- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-ceiling-3way.csv`
  (installed / control / fix, twelve cases), SHA-256
  `00b2e3822c12369e2720199fb1a5060adca3376012d242fec8040dad39689c35`.
- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-ceiling-ab.csv`
  (before/after pairs for the drive-then-trim and mix 0.5 sweeps), SHA-256
  `d09619b80633f0d34c319135426112002bbec1654aebf4bd247a0c1f584f6355`.
- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-postfix-knee.csv`
  (the fix build over the full knee sweep), SHA-256
  `7ef41896832ca749b952619be29ac75c313d387bd5093b53a87b528dfd76911d`.
- Post-fix run directories: `yinyeng-20260922-142813-bf3dd70d` (knee sweep),
  `yinyeng-20260922-142836-d04e3ff9` (pre-fix A/B), `yinyeng-20260922-142840-62dbf449`
  (post-fix A/B).

### Level-tracking harmonic density

Implemented 2026-09-22 on top of the gain-staging fix. One change in
`Source/DSP/HarmonicEngine.cpp`, exposed as a build knob in `CMakeLists.txt`.

#### Why the engine stopped responding to drive

`programWeight`, the term that scales both residuals, was

    programWeight = 0.35 + 0.65 * min(envelope * 3, 1)

That clamp saturates once the program envelope reaches `1/3`. An analytic
estimate of `+13.5 dB` of input gain for the nominal -18 dBFS reference tone is
too late: the follower tracks closer to the peak than to the rectified mean, and
the byte-identical comparison below shows the clamp already binding at +12 dB.
Past that point the residual stopped growing while the dry signal kept rising,
so relative density flattened. Measured on the pre-change engine with the output
ceiling trimmed out of the way (output -12 dB, mix 1, balanced macros), THD ran

    1.01%  1.29%  1.52%  1.73%  1.91%  2.01%  2.00%  1.90%  1.84%  1.96%  2.25%

across +9 to +24 dB input: a plateau, not a response. The even path did the
opposite and lost density at the top, and a 610-B measured ~1.17 dB of THD per
dB of level over its own sweep.

#### What changed

    #ifndef YINYENG_LEVEL_DENSITY
    #define YINYENG_LEVEL_DENSITY 0.0f
    #endif
    constexpr float kLevelDensity = static_cast<float>(YINYENG_LEVEL_DENSITY);
    const auto densityOverdrive = std::max(state.envelope * 3.0f - 1.0f, 0.0f);
    const auto programWeight = 0.35f
        + 0.65f * (densityFloor + kLevelDensity * std::sqrt(densityOverdrive));

`densityFloor` is the original clamped term, so at depth 0 the expression is the
previous one exactly. The new term is zero until the old clamp saturates and
then grows on a square-root law. `static_cast<float>` is deliberate: the build
passes a plain CMake value, and `0f` would lex as a malformed octal constant
while a `0.0f` literal would promote the product to double.

Shipped default: `-DYINYENG_LEVEL_DENSITY=1.0`.

#### Measured depth sweep

Balanced macros, mix 1, output -12 dB trim, 48 kHz, 512-sample blocks, 1 kHz
sine. THD in percent:

| Input | 0.0 (old) | 1.0 | 2.0 | 3.0 |
| ---: | ---: | ---: | ---: | ---: |
| +9.0 dB | 1.01 | 1.01 | 1.01 | 1.01 |
| +10.5 dB | 1.29 | 1.29 | 1.29 | 1.29 |
| +12.0 dB | 1.52 | 1.82 | 2.10 | 2.35 |
| +15.0 dB | 1.91 | 2.62 | 3.20 | 3.68 |
| +18.0 dB | 2.00 | 3.01 | 3.77 | 4.36 |
| +21.0 dB | 1.84 | 3.03 | 3.87 | 4.49 |
| +24.0 dB | 2.25 | 4.12 | 5.43 | 7.58 |

Depth 0 and depth 1 produce **byte-identical output WAVs** at +9 and +10.5 dB
input, and diverge only from +12 dB upward, which is where the old clamp
saturated. Quiet and nominal-level behaviour is therefore untouched rather than
merely close.

#### Chosen default and the contract boundary

1.0 is the shipped default. It gives about 0.81 dB of THD per dB of input
against the old 0.46, keeps the balanced path clear of the output ceiling across
the whole sweep, and captures most of the available improvement.

The limit is a test, not a taste call. Depth 1.5 passes all eleven CTest
targets; depth 2.0 fails `YinYengDSPTests` with "ADAA collapsed the YIN
fundamental" in `testAdaaReducesHarmonicAliasFold`, which requires the ADAA
fundamental to stay above half the non-ADAA fundamental at 9 kHz. Depth 2.0 is
also where the balanced path starts touching the output ceiling at +24 dB input.
So the usable range is roughly 0 to 1.5 and 1.0 was chosen inside it.

#### Final candidate

- Source: ceiling move plus density default 1.0.
- Fresh arm64 Release configure, Ninja, WDF enabled, blend 0.35.
- CTest 11/11 passed.
- Build-tree VST3 inner executable SHA-256
  `5726a9914f2d1d752b16f51300670195ea12b997f731e1bd30a6214caffab76d`.
- Engine curve with every peak below the ceiling knee (output -18 dB trim):
  balanced THD `1.01% -> 1.82% -> 2.62% -> 3.01% -> 3.03% -> 4.12%`, odd-only
  reaching `8.95%`, even-only peaking at `10.26%` near +18 dB and easing to
  `7.00%`.
- The installed bundle was not replaced, so pluginval, auval, DAW loading,
  recall and listening remain open for both this change and the ceiling move.

#### Evidence

- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-density-depth-sweep.csv`
  (depths 0/1/2/3), SHA-256
  `fe6e146242101cd9ab4876e0226b318ce6eae18dea8ba08d5548f40b1daeecb5`.
- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-final-engine-curve.csv`
  (final candidate, ceiling-free), SHA-256
  `b11a7b0d45afa4f0a34dbe04dd286f86604eec7e994868591000d4f785f16641`.
- Depth-sweep run directories: `yinyeng-20260922-144555-0c77b2de` (0.0),
  `yinyeng-20260922-144636-95bf6c5b` (1.0), `yinyeng-20260922-144718-277da9e1`
  (2.0), `yinyeng-20260922-144759-4bab3235` (3.0). Final curve:
  `yinyeng-20260922-145850-03ae3cec`.

### Non-monotone odd-harmonic region: root cause

The odd-only and even-only sweeps showed harmonic density that fell as input rose
before recovering. That was carried into the plan as an unexplained
non-monotonicity. It is now explained, and the cause is not plugin state, not
ADAA, and not the triode stage.

#### Evidence chain

1. **Frequency.** The H3-versus-level curve is the same at 1 kHz and 2 kHz to
   within 0.3 dB at every point (for example `h3_rel` -40.4/-40.3, -35.2/-35.1,
   -35.3/-35.3, -40.4/-40.3, -45.8/-43.6, -32.2/-32.1 dBFS). A mechanism driven
   by per-sample slope or sample step would move with frequency; a static
   composition would not.
2. **ADAA.** Rendering with antialiasing off changes H3 by up to 3.9 dB but the
   dip and its recovery stay at the same input levels. ADAA is not the cause.
3. **Triode stage.** With the triode residual trimmed to zero
   (`-DYINYENG_TRIODE_TRIM=0`) the dip remains and is deeper; at trim 1.0 it
   disappears. The triode term fills the dip rather than causing it.
4. **Isolation.** Subtracting a `yin=0` render from the `yin=1` render of the
   same configuration yields the residual itself. The residual's own H3 falls
   5.4 dB from +15 to +18 dB input while its H5 rises monotonically, so the
   anomaly lives inside the residual.
5. **Static arithmetic.** The composite `0.75 tanh(2a)^3 + 0.25 tanh(2a)^5`
   evaluated with no state machinery at all reproduces the dip including its
   position. Its `h3/h1` reaches a minimum of -46.6 dB at +19.0 dB input, and
   the **phase of the third harmonic flips from 180 to 0 degrees at that
   minimum** - a textbook null from two antiphase third-harmonic contributions.
   With a linear drive, `0.75(2a)^3 + 0.25(2a)^5`, the ratio is monotone
   (-9.4 dB to -7.0 dB) and no null exists.

#### Conclusion

The null is destructive interference between the third harmonic produced by the
drive-stage `tanh` and the third harmonic produced by the shaper polynomial. It
is inherent to the tanh-into-odd-polynomial topology, not a defect in any state,
state machine, or antialiasing stage.

#### Levers, from the static model

Deepest `h3/h1` over the 6 to 30 dB input range:

| Variant | Deepest h3/h1 | At input |
| --- | ---: | ---: |
| current: drive 2, `0.75x^3 + 0.25x^5` | -46.6 dB | +19.00 dB |
| drive 1.4 | -55.1 dB | +22.25 dB |
| drive 1.0 | -45.9 dB | +25.25 dB |
| drive 2, cubic only | -62.8 dB | +18.50 dB |
| drive 2, `0.9x^3 + 0.1x^5` | -70.8 dB | +18.75 dB |
| no drive tanh | -9.5 dB | monotone |

Lowering the drive depth moves the null upward without removing it; at drive 1.0
it sits at +25 dB input, outside normal program levels. Rebalancing the
polynomial toward the cubic makes it deeper. Removing the null outright needs a
different arrangement - saturate after the polynomial, or replace
tanh-then-polynomial with a single smooth shaper - so this is a topology
decision, not a parameter.

#### Harness guard

`YinYengQualityRender` now refuses `--antialias` when it is linked against the
plugin, because that path drives the processor through the APVTS and has no
parameter for it. The field was silently dropped before, which produced two
renders identical to the last digit and initially read as a null result rather
than a discarded switch. DSP-only fields need a build configured with
`-DYINYENG_BUILD_PLUGIN=OFF`.

#### Evidence

- `docs/validation/2026-09-22-uad-reference/evidence/harmonics-odd-frequency.csv`
  (odd-only, 500/1000/2000 Hz, +9 to +24 dB), SHA-256
  `e93f12d150a96f3b5a483223109f964a3ac146574a10ed3d87ea7ab572c2aad7`.
- Run directory `yinyeng-20260922-151420-242b551e`, host `232a1a0c...`, DUT
  binary `6b9a6ee3...`, 48 kHz, 512-sample blocks.

### Continuation checkpoint: stereo linkage and exact-host gate

The follow-up implementation adds a shared stereo program magnitude to the two
harmonic engines. Each sample uses the previous sample's maximum shaped drive
magnitude, so a left/right level split cannot make the harmonic density diverge
between channels. The setter rejects non-finite or negative values and falls
back to standalone per-channel tracking. The shipped density depth remains
`YINYENG_LEVEL_DENSITY=1.0`; the final output ceiling remains after mix and
output trim.

#### Exact build and automated gates

- Fresh arm64 Release rebuild in `/private/tmp/yinyeng-final`, WDF enabled,
  `YINYENG_CIRCUIT_BLEND=0.35`, `YINYENG_LEVEL_DENSITY=1.0`,
  `YINYENG_TRIODE_TRIM=0.55`.
- CTest: 11/11 passed, 13.35 seconds.
- Build-tree VST3 inner executable SHA-256:
  `30cc74361a4452dd5ff540dd4141c0291d45cd7afda10b2f5464badd921f2c8d`.
- Build-tree AU inner executable SHA-256:
  `f92c35df9c103b79f515767147b7350f42db2446036d292584c1348713c02561`.
- pluginval 1.0.4 strictness 10: VST3 and AU both `SUCCESS`.
- `auval -v aufx Yy01 Eons`: `AU VALIDATION SUCCEEDED` for the same AU
  executable hash above. The installed AU was restored after the check.

#### REAPER 7.79 host render

The candidate was temporarily placed at the standard user VST3 path so REAPER
could resolve the normal product name; the previous installed bundle was kept
in a disposable backup and restored immediately after the render. REAPER's
active profile reported 48 kHz and a 512-sample CoreAudio block. The exact
candidate hash during the host run was the VST3 hash above.

Evidence: `reaper/out/host-validation-2026-09-22-current2/`.

- `status.txt`: `status=done`, with the host's immediate analog-finish
  parameter readback reported as stale (`finish_param=false`).
- `vst3-smoke-default.wav` and `vst3-smoke-finish.wav`: distinct 6.000 s,
  48 kHz, stereo, 24-bit PCM renders.
- MD5: default `7823735c4698aba86ef9796e3dc8a003`; finish
  `47eb314f6666666f68b65af6933c4d16`.
- The render diff is the authoritative toggle evidence: H5 changed by -0.78
  dB, H7 by -1.24 dB, and the 4–10 kHz band by -0.85 dB while peak and RMS
  stayed level-matched. This proves VST3 insertion, processing, rendering, and
  a distinct analog-finish result; it does not claim parameter readback or
  human listening.

The daily-use installed VST3 was restored to SHA-256
`6b9a6ee3c4610b4288badc7422e07a43a432d8129753d5b7f1bed5843aee4bdf`, and the
running Ableton Live process still maps that restored inode. Ableton Live load,
automation, save/reopen, and level-matched listening therefore remain separate
open gates for the `30cc…` candidate.
