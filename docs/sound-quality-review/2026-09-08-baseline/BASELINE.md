# YinYeng sonic baseline — 2026-09-08

Historical measurements from personal-plan steps 1 and 2. These steps were
partially executed, not completed. See the corrections below.

## Provenance

| Item | Value |
|---|---|
| DSP source commit | 0cf58b915168431d622739d25d80198b71f19588 (feat: isolate yin and yang harmonic drive) |
| Worktree HEAD | d3e598b2e3b1d787fdb91cefa096ddb38badc28c (docs/audio: add blind DSP preference tooling) |
| Worktree | .worktrees/reaper-dsp-lab, branch codex/reaper-dsp-lab |
| DSP source delta vs 0cf58b9 | none (Source/ and Tests/DSPTests.cpp identical) |
| Renderer binary (historical; overwritten during candidate build) | build/YinYengQualityRender |
| Renderer SHA-256 | 12ffc824e5858f711dec0c8becfd4af68ea9d26bf4c2a5eb2da3dcd7588bf880 |
| Installed daily VST3 SHA-256 | 51a019a5ee2c20279a99cccfef532959f94c66c951ed7317b760aab3ebfd7d5c |
| Backup of installed VST3 | Distribution/baseline-2026-09-08/YinYeng.vst3 (hash verified) |

## Preserved renders

docs/sound-quality-review/2026-09-08-baseline/ holds the full pack:

- loudness-matched synthetic fixtures (vocal/kick/snare/drumbus) x
  yin/yang/balanced + dry reference;
- stereo excerpts from four Music-folder sources x yin/yang/balanced + dry
  (real-listening/, excerpt bounds and source SHA-256 in
  real-listening-match.csv);
- tone sweep (8 frequencies x 3 amplitudes x 3 qualities x 3 characters),
  IMD pairs, REPORT.md with measured tables, manifest.json.

Source files (label -> basename -> sha256):

- broke -> BROKE O Lee.wav -> 9d74da3a9610f95a811f2f9fdd22fdeaed095c228afb73f5cf0c2d7b99a4447f
- perky -> PERKY 시도3.wav -> ab6defb9de1776b393c9fa2a69a012f14a96eee2be755ec3fcbcfb365a140c1f
- pain -> Pain_im healing but still bleeding 48 24 (1).wav -> 075a2fdfcfc3fe6818cdb4ffd686b4a4dacd743785c0a538798a0421b005591d
- sero -> SERO_REBOUND_113 Db.wav -> 71cfc9158527680c9b5492b0fa487cedd05b4164b2a06ea2a8a90fbcaa8ba4aa

WAVs stay local by .gitignore; the CSV/MD evidence is committable.

## Objective gate results

Historical AQG core result: FAILED overall; individual DSP rules passed.
The retained aqg-report/report.md was run before all test targets were built.
A later CTest run passed 8/9, with VST3 manifest creation failing on the
ampersand-containing build path. Neither result establishes a complete pass.
The local JUCE dependency was 8.0.4 (not the fallback FetchContent tag 8.0.14).
The installed VST3 backup has no established source relationship to 0cf58b9.

Key levels (REPORT.md): Normal/High worst folded harmonic -85.46/-96.35 dB,
IMD 18/19 kHz -29.47 to -34.70 dB by character, Auto-Gain-off sweep peak 1.22.

## Supplemental measurements (SUPPLEMENT.json)

1. Macro interaction (375 Hz, 0.3, High): both-macro harmonic levels match the
   better single macro within +/-0.04 dB for H2-H5 at this one measured point.
2. DC response: a 0.5 DC input passes to the wet output at -6.03 dBFS
   (wet DC 0.4993, peak 0.5449). This does not establish a defect: the processor
   preserves full-band dry input and independently DC-blocks generated odd/even
   residuals in HarmonicEngine.cpp. The old mean included startup transients.
3. Offline throughput at High quality, 10 s render: 15.2x real time
   (0.659 s including launch and file I/O). This does not establish real-time
   host CPU headroom, dropout behavior or callback timing.

## Candidate A rejected; measurement interpretation corrected

- A global 5 Hz DC blocker changed Mix=0 and zero-macro output. The original
  correlated-bypass unity test detected that regression.
- Subsequent attempts to replace that test with short, non-integer-period
  sine RMS comparisons were invalid. Restore the original test unchanged.
- The rejected implementation and test edits are retained as
  rejected-dc-candidate.patch for traceability, not applied production code.
- Next bounded experiment: reduce only harmonic-path low-pass cutoff from
  15 kHz to 12 kHz and measure the high-frequency alias/IMD tradeoff.
- Four selected recordings are whole-track excerpts; they have not been
  established as separate vocal/drum/instrument/mix stems.

Measurement method notes: Goertzel per harmonic, post-warm-up windows,
renderer CLI identical to sound_review.py usage. These are offline renderer
results; DAW host behavior is still unverified and gated by plan step 5.
