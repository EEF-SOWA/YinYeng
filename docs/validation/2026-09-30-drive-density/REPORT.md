# Drive-density: applying the level-tracking density to the drive amplitude

> Superseded 2026-12-29: the tuning knobs below were removed; the shipped
> defaults are now hardcoded in `Source/DSP/HarmonicEngine.cpp`, so `-DYINYENG_*`
> commands no longer change the build.

Date: 2026-09-30. Source: `dd036f4`. This is the structural lever the
2026-09-30 density-exponent report identified but did not build: the exponent
sweep showed the post-shaper density *weight* is a weak lever on the drive-law
slope, so the mechanism that sets most of the slope has to be the drive
saturator itself. This experiment scales the drive-stage argument with the same
density shape, so the tanh is pushed deeper as the source level rises, and
re-measures the resulting slope. It is an offline source/render result with no
listening, host-load, or installed-binary verdict.

## Conclusion

**The lever works, and on the balanced path it is the first change measured so
far to pass the 610-B reference.** With the depth applied to the YIN drive
only, the balanced slope moves 0.529 (shipped) -> 1.011 (both drives) ->
1.132 (YIN only) -> 1.327 (YIN only, exponent 1.0). The 610-B recomputed on
this metric is 1.086, so 1.132 and 1.327 both exceed it. The shipped binary is
unchanged: the depth defaults to 0 and renders bit-identical output.

The even path is a separate finding. Deepening the even drive collapses its
slope to 0.085, and the cause is the even residual's own saturation, already
characterised in `2026-09-29-even-path-decline/`: the second harmonic of x^2
and x^4 vanishes once the drive tanh approaches a square, which is not the odd
path's antiphase null. Because that collapse is a property of the even residual
rather than of this knob, the experiment defaults to the YIN drive only, which
leaves the even slope at exactly the shipped 0.385 while the odd-side slope is
free to rise.

## The metric

Unchanged from `2026-09-29-drive-law-slope/REPORT.md`, so the numbers are
directly comparable: a 1 kHz sine at -18 dBFS, driven +9..+24 dB at the
*source* level with the Input knob at 0 dB and the output trim at -18 dB so
neither output ceiling can engage, 48 kHz, 512-sample blocks, 1 s settled
(1,000 cycles), OLS of 20*log10(THD) against output RMS in dBFS. Paths are
bal (yin 0.5 / yang 0.5), odd (1.0 / 0.0), even (0.0 / 1.0). Per-level tables
are in `evidence/`; the full grid is `evidence/drive-density-sweep.csv`.

## Results

Slope of THD against output RMS, dB per dB, 11 levels from +9 to +24 dB:

| Build | depth | applied to | exponent | bal | odd | even |
| --- | ---: | --- | ---: | ---: | ---: | ---: |
| shipped | 0 | both | 0.5 | 0.529 | 0.562 | 0.385 |
| both-drives | 1.0 | both | 0.5 | 1.011 | 0.982 | 0.085 |
| yin-only | 1.0 | YIN | 0.5 | **1.132** | 0.982 | 0.385 |
| yin-only exp 1.0 | 1.0 | YIN | 1.0 | **1.327** | 1.111 | 0.694 |

Reference: 610-B recomputed on this metric is **1.086**.

The even column is the only place the two 1.0 rows differ in a way that looks
like the knob, and it is not the knob. A control build at depth 0 with exponent
1.0 measures bal 0.681 / odd 0.649 / even 0.694, so the even 0.694 in the
yin-only exp 1.0 row is produced by the exponent's post-shaper weight, not by
the drive depth. The control's even value is identical to the experiment's.

## Why the even path collapses, and why the default excludes it

The even residual is built from x^2 and x^4, both even powers of the drive
tanh. As the drive rises the tanh approaches a square wave, x^2 and x^4 both
approach a constant, and the residual's AC content vanishes with its second
harmonic. `2026-09-29-even-path-decline/REPORT.md` already separated this
mechanism from the odd path's antiphase null: the even H2 holds a constant
180-degree phase across a sixtyfold drive range while its magnitude peaks and
decays, so there is no null to fix, only a saturating stage whose even content
runs out. The drive-depth knob does not create that failure and cannot repair
it; applied to the even drive it only reaches the collapse sooner, inside the
used range.

Because the even path's limit is intrinsic, the experiment is defined to not
touch it. `YINYENG_DRIVE_DENSITY_EVEN` defaults to 1, meaning YIN drive only.

## The existing test contract, and why it is not weakened

`testOddDensityKeepsRisingPastTheOldClamp` requires the H2..H7/H1 ratio to
grow by more than 13 dB between +12 and +24 dB input. It passes at depth 0
(measured 14.89 dB) and fails at every depth above 0:

| depth | +12 dB | +24 dB | growth |
| ---: | ---: | ---: | ---: |
| 0 | -24.03 dB | -9.14 dB | 14.89 dB |
| 0.25 | -15.50 dB | -7.77 dB | 7.73 dB |
| 1.0 | -7.59 dB | -7.16 dB | 0.42 dB |
| 1.25 | -6.50 dB | -7.10 dB | -0.60 dB |
| 1.5 | -5.70 dB | -7.12 dB | -1.42 dB |

The test was left unchanged. It pins the post-shaper weight law as a shipped
contract, and the new lever legitimately produces the same growth earlier in
level: it is the same physics arriving by a different route, not a
regression. Weakening the threshold to admit an experimental voicing would
retract a contract the shipped default still satisfies, so the experiment
carries its own gate instead: adopt a non-zero depth only alongside a
re-derived contract, the same way `YINYENG_LEVEL_DENSITY` at depth 2.0 was
excluded for failing `testAdaaReducesHarmonicAliasFold`.

## Cost at the top of the sweep

At +24 dB, the shipped balanced path measures THD 4.645% at -12.38 dBFS
output. At depth 1.0 the THD rises to 13.1% and the output to -11.87 dBFS;
at depth 1.5 it is 14.3% at -11.84 dBFS. The lever buys slope with a
noticeably denser and louder top end, and that is a voicing change, not a
free correction.

## Bit-identity of the default build

The depth defaults to 0, in which case the density gain is exactly 1.0f and
the multiplies are no-ops. A default build renders WAV output whose SHA256
matches the pre-change renderer at +9 and +24 dB:

    eb3d3e2d22117e73c7d7adddea5f133139c0652fb9e7c8d4f8a6f1911d66d9d0  +9 dB
    c1149b6ecd2ed08e407fc360ec5d6758500f2255ce19d7530a7e8d72b4fe96be  +24 dB

CTest passes 6 of 6 at depth 0. At depth 1.0 the DSP test fails on the
contract described above and the other five pass.

## Limits

This is a rendering measurement on the arm64 Release quality adapter. It does
not establish that depth 1.0 is the right sound. Adoption needs the
level-matched blind listening gate the plan already requires, and the THD and
loudness cost above is exactly what that gate has to judge. The 610-B figure is
itself a different device class, so exceeding 1.086 is evidence that the
mechanism is now strong enough, not that the target is musically correct.

## Build knobs

    -DYINYENG_DRIVE_DENSITY=1.0        # depth, 0 = shipped, clamped [0, 1.5]
    -DYINYENG_DRIVE_DENSITY_EVEN=1     # 1 = YIN drive only (default), 0 = both
    -DYINYENG_DENSITY_EXP=1.0          # existing exponent knob, composes

Build command for every row, from the repo root:

    cmake -S . -B <out> -DCMAKE_BUILD_TYPE=Release \
      -DYINYENG_BUILD_PLUGIN=OFF -DYINYENG_ENABLE_WDF=ON \
      -DYINYENG_BUILD_QUALITY_ADAPTER=ON -DYINYENG_BUILD_TESTS=ON \
      -DFETCHCONTENT_SOURCE_DIR_CHOWDSP_WDF=<repo>/build-uad-ref/_deps/chowdsp_wdf-src \
      -DYINYENG_DRIVE_DENSITY=<k> -DYINYENG_DRIVE_DENSITY_EVEN=<e> \
      -DYINYENG_DENSITY_EXP=<p>
    cmake --build <out> --target YinYengQualityRender
