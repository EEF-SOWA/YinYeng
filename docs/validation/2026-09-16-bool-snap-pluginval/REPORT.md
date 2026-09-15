# YinYeng bool snap fix + pluginval resolution — 2026-09-16 (KST)

## What changed

pluginval 1.0.4 strict-10 flagged a state-restoration failure on the previous
installed build (cd28ee26…): "Auto Gain not restored, Expected ~1, Actual
0.758133". Root cause (confirmed against JUCE 8.0.4 sources, not guessed):

- `AudioParameterBool::setValue` stores the incoming normalised value
  verbatim (no snap to 0/1). pluginval's parameter fuzzer writes fractional
  values such as 0.758133 immediately before restoring state.
- APVTS `replaceState` ends with `flushParameterValuesToValueTree`, which
  re-writes the PARAM children from the live parameter value. The fractional
  remnant therefore survives the restore and is read back by pluginval.

Fix: replaced the two `AudioParameterBool` parameters (autoGain, bypass)
with a local `SnappedAudioParameterBool` deriving directly from
`RangedAudioParameter`. It keeps the host-facing bool contract (2 steps,
`isDiscrete`+`isBoolean`, On/Off text) and snaps every `setValue` write
to 0/1 at the 0.5 boundary. Deriving from `AudioParameterBool` directly is
not possible in JUCE 8 (private `setValue` override and private `value`
member), which is documented in the class comment.

Two regression tests were added to `Tests/PluginTests.cpp`:

- `testBoolDecisionBoundarySurvivesRestoreOverFuzzedValue` — replicates the
  pluginval sequence (fuzz 0.758133 → save state → restore) and requires the
  enabled boundary to survive.
- `testBoolParametersSnapFractionalHostValues` — requires every fractional
  write to land on exactly 0.0 or 1.0.

## Evidence layers (kept separate)

### Build

- Target: `/private/tmp/yinyeng-qcheck-build` (repo path contains `&` which
  breaks the JUCE manifest POST_BUILD step, so an out-of-tree build is used).
- VST3 rebuilt with the fix; new executable SHA-256:
  `cc03f470b7d478449e030caef07efa07461749acb37442586c5dfcabf22c2dc9`
  (ad-hoc signed by the JUCE post-build step).

### Unit / component tests

- `YinYengPluginTests`: PASS (exit 0), including the two new bool-snap tests.
- CTest: 9/9 passed (`ctest --test-dir /private/tmp/yinyeng-qcheck-build`).

### Offline quality gate

- AQG core suite: PASSED. Report:
  `/private/tmp/yinyeng-aqg-report-20260916/report.md` (tool output kept
  outside the repo; no repo artifact changed for this run).

### Host validation (pluginval — headless JUCE host, NOT a DAW load)

- pluginval 1.0.4, strictness 10, seed 9162026, sample rates
  44100/48000/96000, block sizes 64–1024, 90 s per-test timeout.
- Target: installed `~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3` (the exact
  bundle hashed above).
- Outcome: SUCCESS — including "Fuzz parameters…" and state save/restore.
- Evidence: `reaper/out/host-validation-2026-09-16/` (console + report txt,
  gitignored evidence tree).

### Installation

- Previous installed bundle (cd28ee26…) moved to
  `~/.Trash/YinYeng.vst3.prev-20260916-001412` (recoverable until Trash is
  emptied).
- New bundle copied to the same path; installed executable hash matches
  cc03f470….

### REAPER / Ableton Live (real DAW hosts)

- Isolated REAPER profile at /private/tmp/yinyeng-host-20260915 refreshed
  with the new candidate. REAPER's plugin scan cache now lists the candidate
  (reaper-vstplugins_arm64.ini contains a YinYeng.vst3 entry pointing at the
  profile VST path) — scan-level evidence only.
- Attempted scripted render smoke (project open → TrackFX_AddByName →
  render → quit) did not run: in this environment REAPER exits during or
  before Lua execution when launched with -newinst + a script file against
  this disposable profile (observed twice; no smoke-log.txt produced, no
  crash report). Root cause not yet identified.
- Live 12.4.5 was not running during this window; no new Live evidence.
- Therefore: real-DAW load / playback / save-reopen for THIS binary are
  NOT yet verified. Prior 2026-09-15 Live evidence and 2026-09-14 REAPER
  controller smoke apply to older hashes (cd28ee26… / 369f88f6…), not to
  cc03f470….

## Remaining gates before this binary can be called host-verified

1. REAPER manual (or re-tooled scripted) load + render smoke against the
   isolated profile with hash cc03f470….
2. Live 12.4.5 load + save/reopen smoke against the installed path.
3. 12-trial blind listening (operator-only; unchanged).

 DSP code beyond the parameter-class swap did not change in this round
 (git diff limited to PluginProcessor.h/.cpp parameter construction and the
 two new tests), so the previous harmonic-signature AQG results remain
 applicable to the DSP algorithm itself, re-confirmed by this round's AQG run.
