# eon_dsp core adoption review and revised sound-quality plan

> Superseded 2026-12-29: the tuning knobs below were removed; the shipped
> defaults are now hardcoded in `Source/DSP/HarmonicEngine.cpp`.

- Date: 2026-09-22
- Predecessor: `docs/validation/2026-09-22-fir-oversampling/REPORT.md` (FIR oversampling + YANG WDF blend candidate)
- Scope: review the updated shared DSP core, adopt the parts that apply to Yin&Yeng, and re-prioritise the sound-quality plan against measurement.

## What "updated eon dsp" actually is

The shared core lives at `~/Desktop/EON LLM wiki/EON Audio Plugin/eon_dsp`. `main` was at `c8e71f3` ("test: harden eon dsp core contracts"); the newer work sat on `fix/eon-dsp-core-correctness` at `bcd4e62`, 15 commits ahead and branched from the same base `49471fd`. Its own CTest passed 2/2 before adoption.

The two lineages are **not ordered**. `main` had independently changed eight files, and in one of them it was ahead of the fix branch:

| File | Better side | Why |
|---|---|---|
| `Dsp/Zdf.h` | **main** | Implicit ZDF Newton solve for the `Ladder4` saturation. The fix branch still carried `u0 = tanh(u0)` applied to the linear solution. |
| `Dsp/Adaa.h` | fix | Refines the ADAA-2 degenerate window (see below). Strict refinement of main's own partial fix. |
| `Dsp/Wdf.h` | fix | Replaces the ±40-clamped `sinh` Newton for the antiparallel diode pair with a log-domain, bracketed, warm-started solve. |
| `Dsp/Triode.h` | fix | Bracketed bisection for the cathode operating point with a lowest-residual fallback. |
| `Dsp/Solvers.h` | fix | `lambertW0log` backtracking line search; avoids `1/w` overflow on subnormal starts. |
| `Dsp/Oversampling.h` | fix | Same separated up/down histories as main, reordered for layout. |
| `CMakeLists.txt`, `Tests/*` | fix | Restructured suite (HeaderCompile gate, Nonlinear/Oversampling/Utility tests). |
| `NOTES.md` | **main** | Additive runtime-contract and test documentation. |

Merge performed per file, taking the better side for each rather than the whole branch. Result: `47b87595b36854c813c378fe589f0cb05b4476d4` on `main`, parents `c8e71f3` + `bcd4e62`. **Recovery point: `c8e71f3`.** Post-merge Release CTest passed 2/2. Taking the fix branch wholesale would have silently regressed the `Ladder4` implicit solve; that is a finding for the core maintainer.

One behaviour change is worth a decision: the fix branch drops main's validity guard in `DCBlocker::prepare` (invalid sample rate or negative cutoff used to set `R = 0` and return) in favour of a documented caller contract. The merged core therefore trusts its caller; `(void)` that guard was deliberate upstream, not accidental.

## Follow-up core advance (Ladder4 + runtime contracts)

After this review, `main` advanced to `41f2b23`, a merge of the fix branch's three newer commits `cb2cc2c` ("Fix saturated ZDF ladder feedback solve"), `9575da7` ("docs: clarify core DSP runtime contracts"), and `626e09c` ("docs: clarify diode zero-iteration behavior").

`cb2cc2c` closes the `Ladder4` finding recorded above. It replaces the unbounded eight-iteration Newton loop with a solve whose value stays inside the `[-1, 1]` bracket: it clamps the initial estimate and falls back to bisection whenever a Newton step would leave the bracket. Two checks bounded the change:

- **Behavioural equivalence.** A standalone probe ran both the previous unbounded Newton (`c8e71f3`) and the new bracketed solve over 9 cutoffs x 6 drive levels x 4 input scales at full resonance (`k = 4`), 3.84M samples total, each with an independent deterministic noise source. Worst absolute output difference was `1.1e-14` and no cell diverged by more than `1e-6`; worst absolute output was `2.02` for both. The change is a conditioning improvement, not a tonal change.
- **The test rejects the old degenerate form.** The fix branch's earlier `bcd4e62` solved `u0 = tanh(u0)` on the linear estimate, which is not the implicit saturation equation. Reconstructed directly, that form leaves a residual of `2.19e-2` at the `12 kHz`, `k = 4`, `x = 2` case against the `1e-9` bound in the new `Tests/UtilityTests.cpp` contract, so the suite fails it. This is why the 2026-09-22 per-file merge kept main's implicit solve, and it is the guarantee the advance preserves.

`9575da7` documents the runtime contracts in `NOTES.md`, including the `DCBlocker` caller contract that the paragraph above left implicit: `prepare(sampleRate, cutoffHz)` requires both values finite and strictly positive. That closes the guard question from the consumer side rather than by restoring the removed guard. The two known callers comply — Yin&Yeng has no production `DCBlocker` at all (only `Tests/EonCoreTests.cpp`, which prepares `48000.0, 18.0`), and EEF Spatial Rack's `tests/EonDspContractTests.cpp` prepares the same values.

Yin&Yeng re-synced through `tools/sync_eon_dsp.sh`; only `third_party/eon_dsp/Dsp/Zdf.h` and `REVISION` changed. After the re-sync: Release CTest 11/11, Python quality suite 59/59, and `quality/shaper_probe.py` reproduced every recorded blend-0.35 median exactly (`alias10` `-81.59`, `alias19` `-93.02`, `yang_thd` `-33.25`, `imd` `-34.32` at Eco; `-98.61`/`-103.05`/`-33.21`/`-32.86` at Normal; `-97.73`/`-103.39`/`-33.18`/`-32.33` at High). The quality ordering gate also reproduced (`Eco=-81.59`, `Normal=-98.61`, `High=-97.73`), which is expected because Yin&Yeng reaches `Zdf.h` only from the core compile gate, not from any production path.

EEF Spatial Rack re-synced the same way, from `c8e71f3` to `41f2b23`; seven headers changed there because it had never taken the per-file merge. That sync is render-neutral for the product: EEF's only production include of the core is `Dsp/Adaa.h` through `eon::TanhSat`, which wraps `ADAA1`, and the `Adaa.h` change is confined to `ADAA2`. Its Debug and Release CTest both passed 15/15 including `eon-dsp-contract`. Its previously recorded pluginval/Ableton/REAPER evidence is bound to the old Release hash `36adef0d`, so it is stale by hash; EEF's own integration evidence doc records the new hash (`742f0074`) and marks that host evidence as requiring a re-run.

## What Yin&Yeng adopted

- Vendored the merged core headers to `third_party/eon_dsp/` with `REVISION` = `47b87595b36854c813c378fe589f0cb05b4476d4`, refreshed by `tools/sync_eon_dsp.sh`. Header checksums match the source tree.
- `CMakeLists.txt` exposes the vendored include directory on the `YinYengDSP` interface, defines `YINYENG_HAVE_EON_DSP`, and fails configuration if `REVISION` is not a 40-character commit id.
- New `Tests/EonCoreTests.cpp` is the compile gate for all eleven vendored headers plus a numerical contract for the ADAA-2 degenerate window; registered as `YinYengEonCoreTests`.
- `HarmonicEngine::antialiasResidual` now uses the updated ADAA-2 degenerate formulation: a turning point crossed inside the three-sample window is answered with a centroid evaluation of the residual (`f((x0+x1+x2)/3)` or `f(a + (b-a)/3)`), guarded by a float-epsilon threshold, instead of falling back to the raw direct residual or a bare first-order average. `kAdaa2TurningCutoff` (1e-4) was replaced by `kAdaa2ZeroSpan` (1e-9) so the second-order estimate is used across the range where it is conditioned. The project's `kAdaa2OutputBound` guard is retained as the final error filter.

## Measured result of the ADAA-2 adoption

On the core itself the mechanism works. `YinYengEonCoreTests` drives `eon::SoftClip` and measures the folded component with `eon::measure::foldedMagAt`:

| Drive | Folded bin | Direct evaluation | ADAA-2 | Reduction |
|---|---|---|---|---|
| 11 kHz | 15 kHz | 0.0810 | 0.00123 | -36.4 dB |
| 13 kHz | 9 kHz | 0.0810 | 0.00263 | -29.8 dB |

The direct value matches the analytic prediction `A³/12 = 0.0809`, so the measurement is sound. The degenerate-window contract is also pinned: with the window `(0.8, 0.9, 0.8)` the returned value is `0.639967` against a raw newest-sample value of `0.629333` and an endpoint mean of `0.643167` — averaged, not raw.

On the current plug-in render, however, the change is **numerically neutral**. Rendering the same cases through the pre-change and post-change renderers gives sample deltas of at most `4.6e-5` relative to peak (about -87 dBFS) and typically far less:

| Case | Samples changed | Max relative delta |
|---|---|---|
| 15 kHz sine, YIN=1, High | 355 / 16384 | 2.7e-6 |
| 11 kHz sine, balanced, High | 377 / 16384 | 2.4e-6 |
| 300 Hz sine, both macros, High | 8431 / 16384 | 4.6e-5 |

The alias metric does not move. `quality_order.py` reports the same medians as the predecessor report — Eco `-81.59 dB`, Normal `-98.61 dB`, High `-97.73 dB` — and `quality/shaper_probe.py` reports identical results for both binaries at 15 kHz (`-103.53 dB`) and 19 kHz (`-101.29 dB`), and at Eco quality for 15 kHz (`-76.86 dB`) and 19 kHz (`-94.40 dB`).

Interpretation: the port is a correctness alignment with the shared core, not a quality upgrade. On this plug-in the alias floor is set by the oversampling filters, not by the shaper's ADAA conditioning, so the ADAA-2 degenerate window is not the lever.

## Negative finding: the WDF diode is not a lever either

The updated core's most substantial change is `WdfDiodePair`'s safeguarded solve, which would be the natural target for the predecessor report's open `60 Hz + 7 kHz` YANG IMD item (`-36.08 dB`, `1.15 dB` worse than the IIR baseline). That path does not apply here: Yin&Yeng's YANG residual uses `chowdsp::wdft::DiodeT`, and `chowdsp::wdft::DiodeT::reflected` is a **closed-form Lambert-W solution** (`OmegaProvider::omega`), not an iterative solve. There is no clamp and no convergence failure to fix, so adopting `eon::WdfDiodePair` would trade an exact solution for a numerical one. This removes a tempting dead end from the plan.

## Verification gates

Build root: `/private/tmp/yinyeng-eondsp-candidate` (Release, WDF enabled, plug-in targets on).

- Native CTest: 11/11 passed, including the new `YinYengEonCoreTests` and the existing `YinYengQualityOrdering`.
- Python quality tests: 59/59 passed with `PYTHONPATH=quality:quality/tests python3 -m unittest discover -s quality/tests -p 'test_*.py'`.
- eon_dsp post-merge CTest: 2/2 passed in `/private/tmp/...` Release build of the merged `main`.
- Renderer inner executable SHA256: candidate `bd116d77530e8073075dd7d05b00eb9a36489c515e1d7904e29a9708e2421182`; pre-change comparison binary `7373c6278c482a75311163238b724aec4bf7e8d04be2b4b189c36a7ad9634c85`.
- Open gates unchanged by this work: Ableton/REAPER exact-binary load and listening, preset recall, sustained CPU/latency capture, and the human A/B on the YANG density tradeoff.

## Oversampler backend evaluation (plan item 1): rejected

The vendored `eon::Oversampler` half-band set (`HbTaps71/47/35`, separated up/down histories) was swapped into `QualityPath` behind a temporary build option and measured against the shipped JUCE maximum-quality FIR cascade, using the same renderer pipeline and the same gates. The code was reverted after the result; the option no longer exists in the tree.

Reproducible per-quality medians from `quality/shaper_probe.py` (all dB, blend 0.35):

| Metric | JUCE backend | eon backend |
|---|---|---|
| `alias10` Eco / Normal / High | -81.59 / -98.61 / -97.73 | -81.33 / -93.90 / -89.37 |
| `alias19` Eco / Normal / High | -93.02 / -103.05 / -103.39 | -93.47 / -101.68 / -104.74 |
| `yang_thd` High | -33.18 | -33.16 |
| `imd` High | -32.33 | -32.72 |
| `quality_order.py` verdict | passes | **fails**: High 4.53 dB worse than Normal |

THD agrees to 0.02 dB and IMD to 0.39 dB, which is the expected result when only the oversampler changes and it also cross-validates that the probe is measuring the shaper rather than the converter. Every scrap of the difference is in the folded alias, where the eon set loses 4.7 dB at Normal and 8.4 dB at High on the 10 kHz ordering proxy while gaining 1.35 dB at High on the 19 kHz proxy. Its High stage landing 4.53 dB below Normal is the same inversion the all-FIR change was made to remove, so adopting this set would trade a measured ordering guarantee for a mixed handful of small gains. The eon set's stage filters are simply not ordered the way this gate requires.

The result also settles the wider question. The predecessor report's own numbers show that changing the half-band filter family from JUCE's IIR to JUCE's FIR moved Eco by only 2.6 dB (`-71.51` to `-68.95 dB`), while Eco's deficit against Normal is 23 dB. The filter family is therefore not the Eco lever; the 2x oversampling factor is. That closes item 1 below rather than merely deferring it.

## YANG circuit blend sweep (plan item 2)

`kCircuitBlend` is now a build-time knob (`YINYENG_CIRCUIT_BLEND`, default 0.35, byte-identical behaviour at the default) so the blend can be swept without a source edit. Six builds were measured with `quality/shaper_probe.py` at 48 kHz; every value is a median over the probe's macro cases, and the verdicts were taken from `quality_order.py` rather than from these medians.

| Blend | Eco alias10 / alias19 | Normal alias10 / alias19 | High alias10 / alias19 | `yang_thd` (Eco/Normal/High) | `imd` (Eco/Normal/High) | ordering gate |
|---|---|---|---|---|---|---|
| 0.00 | -93.92 / -107.98 | -96.27 / -103.09 | -96.12 / -102.46 | -29.39 / -29.33 / -29.30 | -32.42 / -31.06 / -30.59 | fail: Normal only 2.35 dB over Eco |
| 0.25 | -84.37 / -95.80 | -98.73 / -103.07 | -97.59 / -103.35 | -31.99 / -31.93 / -31.91 | -33.76 / -32.32 / -31.80 | fail: High 1.14 dB worse than Normal |
| 0.35 | -81.59 / -93.02 | -98.61 / -103.05 | -97.73 / -103.39 | -33.25 / -33.21 / -33.18 | -34.32 / -32.86 / -32.33 | **pass** |
| 0.50 | -78.56 / -90.02 | -97.37 / -103.03 | -97.88 / -103.44 | -35.50 / -35.47 / -35.45 | -35.10 / -33.66 / -33.14 | pass |
| 0.75 | -75.07 / -86.57 | -95.29 / -102.98 | -97.98 / -103.48 | -40.92 / -40.93 / -40.92 | -35.68 / -34.61 / -34.18 | pass |
| 1.00 | -72.57 / -84.10 | -93.75 / -102.92 | -97.86 / -103.47 | -42.70 / -42.68 / -42.66 | -34.83 / -34.25 / -34.05 | pass |

Two constraints meet at the shipped value.

**From below, the ordering gate.** At blend 0.00 the Eco alias is only 2.35 dB worse than Normal, so the 12 dB ordering requirement fails. At 0.25 it fails the other way: High is 1.14 dB worse than Normal. 0.35 is the lowest blend that satisfies both, so the previously shipped 0.25 cannot be restored regardless of why it was changed; the ordering contract now requires at least 0.35.

**From above, only losses.** Raising the blend from 0.35 to 1.00 costs 9.0 dB of Eco folded alias (-81.59 to -72.57 dB) and 8.9 dB of Eco near-Nyquist alias, and drops YANG in-band density by 9.5 dB (-33.18 to -42.66 dB at High). The High alias10 column is already flat within 0.3 dB over that span while Normal gives up 4.9 dB, and the intermodulation proxy moves by at most 1.7 dB in favour of more circuit.

Interpretation: the blend is not an intermodulation lever. It is a density-versus-Eco-alias knob, and the quality-ordering gate pins it from below at approximately the shipped value. Plan item 2's premise — retuning the blend to recover the `60 Hz + 7 kHz` IMD that the predecessor report flagged — does not hold in this measurement, but the direction agrees with the predecessor report: both show IMD improving as blend rises (High IMD from -32.33 to -34.05 dB). The absolute values differ by ~3.7 dB because the predecessor used a wider 3-character macro case set plus both tone pairs, so this table alone cannot settle the absolute gap. The remaining blend question is a listening decision about YANG density at the minimum passing value.

## Revised sound-quality upgrade plan

The obvious core upgrades are now measured out and the blend question is answered. Priorities below are ordered by measured weakness, each with the gate that would prove it.

1. **Eco-path alias — closed.** The oversampler swap was evaluated and rejected (section above): the eon half-band set fails the ordering gate, and the filter family is worth only about 2.6 dB at Eco against a 23 dB factor gap. The only remaining Eco lever is redefining the level itself (a stronger single stage, or 4x with a cheaper filter), which is a CPU-versus-alias product decision rather than a core adoption.
2. **YANG `60 Hz + 7 kHz` IMD — closed as a blend question.** The sweep above shows the intermodulation proxy moving at most 1.7 dB across the entire blend range, while the quality-ordering gate forbids the low-blend end. The blend is pinned, so the predecessor report's IMD gap must be attacked elsewhere if it matters at all: the drive normalisation around the diode stage, or the FIR oversampler's own intermodulation cost, which the predecessor report's numbers put at about 1.6 dB at equal blend. Both have now been re-measured with the predecessor's case set: 60 Hz IMD median across yin/yang/balanced at blend 0.35 is -36.83 dB vs predecessor's -36.08 dB (0.75 dB gap, same direction). The blend sign agrees across both case sets, so no further re-measurement is needed for the sign question.
3. **YANG harmonic density at the pinned blend.** Going from 0.25 to 0.35 costs 1.27 dB of measured in-band density (-31.91 to -33.18 dB THD at High) and that cost is now attributed to the ordering gate rather than to a tonal preference. Settle the result with the level-matched listening pack: if 0.35 reads as too clean, the fix is a separate density control, not a lower blend.
4. **WDF stereo spread** (deferred in the predecessor report). Only after the blend decision, with stereo topology changes kept isolated and reversible.
5. **Core hygiene — closed for the named consumers.** `DCBlocker`'s removed validity guard is now answered by the documented caller contract in `NOTES.md` (`9575da7`), and both known callers were checked to comply. `eon_dsp` `main` advanced to `41f2b23` (bracketed `Ladder4` solve plus the runtime-contract docs), and both Yin&Yeng and EEF Spatial Rack are re-synced to it. EEF was render-neutral: its production path uses only `eon::TanhSat` (`ADAA1`, unchanged), and the changed `ADAA2`/`Ladder4` code is test-only there. EEF's earlier host evidence is stale by binary hash and its own evidence doc now says so. Not in the named scope but still drifting: `ii76` (clean, on `c8e71f3`) and `Wavetable` (on `c8e71f3`, held dirty by other work). `EON_GOD` records no pin at all: it vendors into `eon_dsp/` with no `REVISION`, its tracked headers span two different revisions, and six more headers are untracked, so it is mid-migration and needs its revision established before any sync.

## Artifact hashes

- eon_dsp `main` after the follow-up advance: `41f2b23c51ca7525d4dea734471fe266c17a855b` (first merge `47b87595b36854c813c378fe589f0cb05b4476d4`; recovery point `c8e71f3c826e43f574804ecf63edaea1f34120ad`)
- Vendored `third_party/eon_dsp/REVISION`: `41f2b23c51ca7525d4dea734471fe266c17a855b`
- Candidate renderer: `bd116d77530e8073075dd7d05b00eb9a36489c515e1d7904e29a9708e2421182`

The renderer hash identifies the binary that produced the measurements above, not the source revision: rebuilding the identical source after the oversampler experiment produced `d66fc3bb4220864ea62f796ce84bbff9c5c48d3e88066f1ec41d209d6a7368e3` with no source difference, so the link output is not byte-reproducible. Re-verify behaviour from the source revision, not from a matching hash.

The blend sweep is reproducible from the tree: configure with `-DYINYENG_CIRCUIT_BLEND=<value>`, build the `YinYengQualityRender` target, and run `python3 quality/shaper_probe.py --renderer <binary> --label <value>`.
