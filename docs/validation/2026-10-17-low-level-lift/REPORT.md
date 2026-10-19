# Low-level drive lift (Inflator-style upward shaping)

2026-10-17, revalidated 2026-10-20. Adds build knob `YINYENG_LOW_LEVEL_LIFT` (default 0, shipped
bit-identical). Referenced behaviour: Sonnox Oxford Inflator's positive
Curve — quiet program is pushed deeper into the saturator so low-level
detail gains harmonic density while the hot-level response is untouched.

## Mechanism

`HarmonicEngine::process` gains `lowLiftGain = 1 + k·(1 − densityFloor)`,
multiplied into all three drive arguments (`tOdd`, `tEven`, `tCircuit`).
It is exactly 1.0 once the program envelope reaches the reference band
(envelope ≥ 1/3), so it only acts on quiet material. Residual grows as
drive³, so the lift raises harmonic density faster than the dry signal —
the complementary term to `YINYENG_DRIVE_DENSITY`, which only acts above
the density clamp.

## Measurement (1 kHz sine, path=bal, mode=source, out −18 dBFS)

THD% vs input level, see evidence/lift0-bal.txt and lift025-bal.txt:

| input dBFS | lift=0 | lift=0.25 | lift=0.4 | lift=1.0 |
|-----------|--------|-----------|----------|----------|
| −30 | 0.050 | 0.066 | 0.082 | 0.171 |
| −24 | 0.105 | 0.157 | 0.191 | 0.366 |
| −18 | 0.259 | 0.359 | 0.427 | 0.756 |
| −12 | 0.696 | 0.847 | 0.945 | 1.388 |
| −9  | 1.180 | 1.285 | 1.349 | 1.621 |

THD ratio lift≈1.4–1.6× at −24/−18, converging to ~1.1× at −9: the quiet
end is denser and the hot end is nearly unchanged, as intended. The −36
row is at the numeric noise floor (~0.05% THD) and is not meaningful.

## Contract binding

`testStereoSplitLevelsKeepHarmonicDensityLinked` requires
linked − self-tracked > 2.0 dB. The lift raises the self-tracked (quiet)
density directly, eating that margin:

| k | linked − own (dB) | CTest |
|---|-------------------|-------|
| 0 | 4.50 | pass (baseline) |
| 0.25 | 2.58 | 6/6 pass |
| 0.4 | 1.53 | stereo-link FAIL |
| 1.0 | −2.06 (own > linked) | stereo-link FAIL |

Largest contract-clean depth measured: **0.25**. The knob stays at 0 in
the shipped build; sweep candidates 0.1–0.25 before any ship decision.

## Listening preview

`reaper/out/inflator-lift025` (ignored) holds a 12-pair anonymous preview:
four preserved dry excerpts (broke / pain / perky / sero) × yin / yang /
balanced, baseline versus lift 0.25. Every pair is aligned at lag 0,
matched to <0.001 dB RMS and ≤0.02 LU, and peak-scaled below 0.89. The
public files carry only trial IDs; the A/B map is in `private/key.json`.

The session is `disposable` and `objective_passed=false`; it is for the
listener's first preference pass, not a promotion. A qualifying decision
still needs the protocol's 12 valid votes, at least 8 candidate wins, and
at most one confidence-3 baseline win. No votes have been recorded.

Both plugin-ON renderers (default and lift 0.25) pass CTest 6/6. The
preview ZIP is `reaper/out/YinYeng-inflator-lift025-preview.zip`.

## Reproduce

```
cmake -S /tmp/yinyeng-src -B <dir> -DYINYENG_BUILD_PLUGIN=OFF -DYINYENG_LOW_LEVEL_LIFT=<k>
ctest --test-dir <dir>
/usr/bin/python3 docs/validation/2026-09-30-drive-density/evidence/drive_density_probe.py \
  --renderer <dir>/YinYengQualityRender --path bal --mode source \
  --levels=-36,-30,-24,-18,-12,-9 --amp-db 0 --output-db -18
```
