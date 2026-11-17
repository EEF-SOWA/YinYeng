# YinYeng blind preference protocol

> Moved from the removed REAPER lab (2026-11-04). The trial, vote and
> scoring contract is what the Ableton pack keeps; the REAPER launch steps
> below are history until the Max for Live adaptation replaces them.

This is a preference test, not an ABX identification test. A passing run is
evidence for a particular setting and source set, not a general quality ranking.
Final confirmation uses aligned WDF-ON JUCE renders.

## Prepare

1. Use four real-source excerpts and each of yin, yang, balanced:
   exactly twelve distinct source/setting pairs. Keep the approved baseline.
2. Render both versions from identical boundaries, sample rate, quality mode
   and public parameters. Verify and correct renderer latency beforehand;
   equal frame counts alone do not establish alignment.
3. Match offline to within 0.05 dB RMS and 0.2 LU, measure again, and put those
   deltas in the private input spec. The builder validates supplied deltas;
   it does not independently measure LUFS or time alignment. Feed mono/stereo
   signed 16/24/32-bit integer PCM WAV. Convert float WAV consistently for
   both sides first and measure again.
4. Keep specs, stems and sessions under ignored reaper/out/. Set
   objective_passed to true only with recorded current-candidate CTest, AQG,
   monotonicity, cross-talk, alias/IMD and peak evidence satisfying the plan.
   Missing objective evidence defaults to false. This is an operator
   attestation, not an automatic replacement for those measurements.
5. Use a separate operator to create the pack. The listener sees only the
   controller window and does not inspect private/key.json, source specs,
   project files, audio analysis or waveforms. File permissions reduce
   accidental disclosure; they cannot hide files from the same owner.
   Random seeds and candidate-side maps never appear in public metadata.

## Listen

- Calibrate and record a comfortable monitoring level with a reference signal
  before the block. Keep interface gain, monitor gain, routing and room position
  fixed. Do not raise volume to chase subtle differences.
- Familiarize for five minutes using separate, unscored examples.
- Work in blocks no longer than twenty minutes; take a break between blocks.
- Open listen.lua in the isolated REAPER profile with an empty project.
  It creates paired hidden tracks and saves listening.rpp. It can resume the
  saved project. Track/item names contain only anonymous trial IDs.
- A/B restarts the same excerpt at zero. Switching stops transport and mutes
  all tracks before enabling one. Do not change any REAPER faders, master gain,
  pan, FX, playback rate, track contents or routing during a run.
- Keys: A/B listen; Space stop; P/N previous/next; Q/W choose A/B; T tie;
  1/2/3 confidence; E one-line note; Esc close. Buttons provide the same actions.
- Confidence: 1 uncertain, 2 moderately clear, 3 clear and repeatable.
  Set confidence and note before voting. Each vote is appended once and locked.
  Closing stops playback. Reopening restores votes without erasing them.
- After every trial has a vote the controller writes a closed marker. Close
  the window before scoring. Labels are never displayed by the controller.

## Score

All twelve expected IDs must occur exactly once. Missing/unknown IDs, duplicate
votes, invalid choices/confidence, changed audio or public metadata reject the
result. The first reveal stores a vote hash; later edits reject rescoring.
This is a local audit trail, not tamper-proof storage.

Accept only at least **8 of 12 candidate preferences**, **at most one
confidence-3 baseline preference**, and passing objective evidence. Ties do not
count as candidate wins. A disposable run can never qualify a candidate.
For an invalid trial, repeat a new complete blinded run and retain the baseline
meanwhile. Do not retune levels after seeing labels.

## Commands

Create a private JSON spec with purpose, objective_passed, and trials.
Each trial contains source, setting, baseline, candidate, rms_delta_db and
loudness_delta_lu. Paths resolve relative to the spec. One trial row:

    {"source":"guitar","setting":"yin","baseline":"stems/reference.wav",
     "candidate":"stems/proposal.wav","rms_delta_db":0.01,"loudness_delta_lu":0.03}

Build, print the launch command, and score after closure:

    python3 quality/reaper_lab.py listening-project reaper/out/spec.json reaper/out/listening/run-001
    python3 quality/reaper_lab.py launch /tmp/yinyeng-reaper-lab-fresh/profile --script reaper/out/listening/run-001/listen.lua
    python3 quality/reaper_lab.py score-preferences reaper/out/listening/run-001

The launch output is shell-quoted for execution. Reuse the cached profile;
do not delete it or rescan the entire plug-in library.
