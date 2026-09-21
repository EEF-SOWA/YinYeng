# Yin&Yeng FIR oversampling and WDF-blend candidate review

- Date: 2026-09-22
- Source baseline: `adac97dc8e55bce6642a9be8ac7b5a89ea950b80`
- Candidate commit: `0944ef94e7e69fb648d85639fc445915c8a98986`
- Candidate changes: `QualityPath` changes JUCE oversampling from `filterHalfBandPolyphaseIIR` to `filterHalfBandFIREquiripple`; the YANG WDF circuit blend changes from `0.25` to `0.35`.
- Scope: internal DSP algorithm and a renderer-backed quality-order regression test; no public parameters or state IDs changed.
- Working tree: candidate source and validation report are committed. Pre-existing/unrelated untracked `.continuity/`, `ableton/`, and Ableton lab files were preserved.

## Verification gates

Build root: `/private/tmp/yinyeng-current-baseline.4xJ1TF` (Release/Ninja, WDF enabled).

- Native CTest: 10/10 passed, including the new `YinYengQualityOrdering` renderer gate.
- Python quality tests: 56/56 passed with `PYTHONPATH=quality:quality/tests python3 -m unittest discover -s quality/tests -p 'test_*.py'`.
- Quality-order gate: 10 kHz Yin/Yang/Balanced median folded-harmonic values were Eco `-81.59 dB`, Normal `-98.61 dB`, High `-97.73 dB`. It requires Normal to improve by at least `12 dB` over Eco and High to remain within `1 dB` of Normal.
- AQG: PASSED. Output peak `0.97903842`; YIN odd dominance `10.513407`; YANG even dominance `281.05207`; harmonic growth quiet/medium/loud `0.0017578966 / 0.010571465 / 0.090139712`; transient attack peak ratio `0.99177453`; transient density/sustain `0.80526584`; low-bass `0.13559532`; presence `0.42136489`.
- Strict pluginval: exact VST3 and installed AU both SUCCESS, strictness 10, seed 9132026, sample rates 44100/48000/96000 Hz, block sizes 64/128/256/512/1024. Executable: `/Users/sungha/tools/pluginval/pluginval.app/Contents/MacOS/pluginval`.
- AU validation after installation: `auval -v aufx Yy01 Eons` passed; `AU VALIDATION SUCCEEDED`, including 9 parameters and render tests.
- VST3 signature: `codesign --verify --deep --strict` passed on the current build and installed bundle.

## Sound-quality measurements

The candidate was compared against the baseline using the same render/A-B packs and loudness matching.

- Worst high-frequency folded harmonic with WDF blend `0.35`: Eco `-68.95 dB`, Normal `-91.77 dB`, High `-91.80 dB`.
- High-vs-Eco median folded-harmonic improvement remains `3.51 dB`. The exact current IIR baseline measured Eco `-71.51 dB`, High `-86.71 dB`, improvement `0.00 dB`; FIR therefore fixes the measured quality-ordering problem. The WDF-blend candidate makes Eco's worst case `2.78 dB` hotter than the `0.25` blend, while Normal/High remain effectively unchanged.
- Auto Gain off-sweep peak: `0.99`, versus exact current IIR baseline `1.02`.
- 60 Hz + 7 kHz IMD worst case: FIR with WDF blend `0.35` is `-36.08 dB`, improving `0.46 dB` over the FIR `0.25` candidate (`-35.62 dB`) but remaining `1.15 dB` hotter than the exact current IIR baseline (`-37.23 dB`).
- YANG 18/19 kHz IMD: `-46.38 dB`, a `1.77 dB` improvement over the FIR `0.25` candidate (`-44.61 dB`).
- YANG High median THD is `-35.04 dB` versus `-33.58 dB` with the `0.25` blend: the circuit is cleaner, but its intentional harmonic density is reduced by `1.46 dB`; human A/B remains required before calling that tonal tradeoff better.
- Transient density/sustain: `0.80526584`, unchanged in practical terms versus the exact current IIR baseline; the earlier historical transient-regression interpretation was not reproducible.
- Loudness-matched A/B residual mismatch: `0.000000 dB` for all reviewed packs.
- The split candidate (FIR only at 8x, IIR at 2x/4x) was rejected: its High-vs-Eco improvement was only `2.79 dB` with no meaningful IMD benefit.

Interpretation: all-stage FIR plus a 35% WDF blend is a credible quality candidate. It retains the improved High-quality alias order and reduces the main YANG IMD measurements, but it is not a blanket sound-quality win: Eco aliasing and YANG density changed, so subjective listening remains open.

## Ableton Live host gate

- The current VST3 and AU were installed after validation. The existing Live session was not force-restarted; instead, the Browser was filtered to VST3 and a second YinYeng device was loaded on the `03 audio` track. The Live process then showed the exact current VST3 path in `lsof`. The pre-existing first device still points to the recoverable old AU backup and is not used as the candidate evidence.
- Installed VST3 inner executable SHA256: `6b9a6ee3c4610b4288badc7422e07a43a432d8129753d5b7f1bed5843aee4bdf`.
- Installed AU inner executable SHA256: `e931d48cb2e799c9cc933d88f7dff3fc964f4f01fd6146b5189921cebecc06e9`.
- Exact VST3 load evidence: `/Users/sungha/Library/Audio/Plug-Ins/VST3/YinYeng.vst3/Contents/MacOS/YinYeng` appeared in the running Live process after the VST3-only browser load.
- Audio device: Audient iD14 via CoreAudio.
- Host sample rate: 48,000 Hz.
- Host buffer: 256 samples.
- Reported latency: input 8.58 ms, output 8.35 ms, overall 16.9 ms.
- Observed Live CPU meter with the current candidate loaded: 5% before/while playback and 6% immediately after stopping; this is a point observation, not a sustained benchmark.
- Live version: 12.4.5 (2026-08-19 build `225ce5e356`).
- Signal playback: `A-dry.wav` was inserted into the `03 audio` Session slot and launched. Track and Main peak both reached `-6.15 dB` while the candidate VST3 was active.
- Quality switching: the candidate device switched `Normal → High → Normal → Eco → High` during playback; signal remained present at `-6.15 dB`.
- Open gate: preset recall, a sustained CPU/latency capture, and level-matched human listening across drums, kick/snare, and vocal material remain open. This host test proves exact VST3 load, signal flow, and live quality switching; it does not prove subjective listening quality.

## Algorithm improvement plan

Superseded in part by `docs/validation/2026-09-22-eon-dsp-core-adoption/REPORT.md`, which adopts the updated shared eon_dsp core, measures the ADAA-2 alignment as neutral on this renderer, rules out the WDF diode solve as an upgrade path, and re-orders the priorities below around the weakest measured numbers. Keep this list as the FIR/blend record.

1. Keep the all-stage FIR plus 35% WDF-blend candidate as the current uncommitted algorithm candidate. The quality-order regression test now guards its alias hierarchy.
2. Reload the exact installed VST3 in Ableton at 48 kHz/256 samples, exercise Quality switching and preset recall, and record CPU/latency with the new hashes.
3. Perform level-matched human A/B across drums, kick/snare, and vocal material. Focus on the reduced YANG density and the Eco alias tradeoff before calling the blend change release-ready.
4. If listening rejects the 35% blend, keep FIR and tune WDF state time constants or topology separately; do not hide the tradeoff by optimizing alias alone.
5. Investigate WDF stereo spread only after the blend decision is made, keeping stereo topology changes isolated and reversible.

## Artifact hashes

- Renderer: `7373c6278c482a75311163238b724aec4bf7e8d04be2b4b189c36a7ad9634c85`
- Current VST3 inner executable: `6b9a6ee3c4610b4288badc7422e07a43a432d8129753d5b7f1bed5843aee4bdf`
- Current AU inner executable: `e931d48cb2e799c9cc933d88f7dff3fc964f4f01fd6146b5189921cebecc06e9`

The immediately preceding installed bundles were moved recoverably to `/private/tmp/yinyeng-current-baseline.4xJ1TF/installed-before-wdf-blend35-20260922/` (earlier candidate backups are retained beside it); the original listening material was not modified.
