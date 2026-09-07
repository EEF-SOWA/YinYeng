# REAPER DSP Lab Implementation Plan

> **For Codex:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Build a reproducible REAPER/JSFX experimentation loop that promotes only a blind-listening winner into YinYeng's production C++ DSP.

**Architecture:** Candidate constants are stored as validated JSON and staged into an isolated, project-local REAPER profile. JSFX provides fast WDF-disabled screening; the top settings are then implemented test-first in the real JUCE/WDF processor, rendered into aligned and level-matched stems, and judged through a randomized REAPER session before final host and quality gates.

**Tech Stack:** C++20, JUCE 8.0.14, chowdsp_wdf, CMake/CTest, Python 3 standard library, REAPER 7.79, JSFX/EEL2, Lua ReaScript, ffmpeg, existing AQG and sound-review tooling.

---

## Preconditions and fixed acceptance contract

- Work only in the isolated worktree created for this effort; do not develop on `main`.
- Preserve public parameter IDs and ranges: `yin`, `yang`, `input`, `mix`, `output`, `autoGain`, `quality`, `bypass`.
- Keep source audio and generated WAV/RPP/profile data under ignored `reaper/out/`.
- Treat production commit `0cf58b915168431d622739d25d80198b71f19588` as the sonic baseline. A tie or an invalid listening trial keeps the baseline.
- Do not approximate the WDF diode in JSFX. JSFX screening compares against a WDF-OFF C++ reference; final listening always uses the WDF-ON JUCE processor.
- Objective gates: CTest 9/9, Python tests, AQG core pass, macro cross-talk below 3 dB, monotonic harmonic growth, Normal alias at or below -80 dB, High alias at or below -90 dB, severe 18/19 kHz IMD at or below -29 dB, and peak no higher than 1.24 with Auto Gain off.
- Subjective gate: at least 8 of 12 counted real-source trials prefer the candidate, with no more than one high-confidence regression. Level mismatch must be at most 0.05 dB RMS and 0.2 LU.

### Task 0: Bootstrap the isolated execution build

**Files:**
- Verify only: `.gitignore`
- Verify only: `CMakeLists.txt`

**Step 1: Confirm isolation and baseline identity**

```bash
git branch --show-current
git rev-parse HEAD
git status --short
git check-ignore -q .worktrees
```

Expected: a non-`main` implementation branch based on
`0cf58b915168431d622739d25d80198b71f19588`, no unexplained changes, and exit 0
from `git check-ignore`.

**Step 2: Create an ampersand-free source entry and fresh build directories**

Use a unique `mktemp` parent and record it for this execution session:

```bash
YINYENG_REAPER_TEMP=$(mktemp -d /tmp/yinyeng-reaper-lab.XXXXXX)
ln -s "$PWD" "$YINYENG_REAPER_TEMP/source"
cmake -S "$YINYENG_REAPER_TEMP/source" -B "$YINYENG_REAPER_TEMP/build" -DCMAKE_BUILD_TYPE=Release -DYINYENG_ENABLE_WDF=ON -DYINYENG_BUILD_PLUGIN=ON -DYINYENG_BUILD_TESTS=ON
cmake --build "$YINYENG_REAPER_TEMP/build" -j 8
ctest --test-dir "$YINYENG_REAPER_TEMP/build" --output-on-failure
```

Expected: 9/9 baseline tests pass. Store the resolved build and source paths in
the execution log; later steps substitute them for
`/tmp/yinyeng-reaper-build` and `/tmp/yinyeng-reaper-src`.

**Step 3: Record host/tool identities**

```bash
mdls -name kMDItemVersion -name kMDItemCFBundleIdentifier /Applications/REAPER.app
/usr/bin/sw_vers
git rev-parse HEAD
```

Expected: REAPER `com.cockos.reaper`, version 7.79 on this machine, and the
baseline commit above. Stop if the application or baseline is different until
the execution log explains the difference.

### Task 1: Add the candidate configuration contract

**Files:**
- Create: `quality/reaper_lab.py`
- Create: `quality/tests/test_reaper_lab.py`
- Create: `reaper/candidates/current-independent-v1.json`
- Modify: `.gitignore`

**Step 1: Write the failing candidate-loader tests**

Add tests that require a complete finite configuration, reject unknown keys,
reject unsafe ranges, require odd/even polynomial weights to sum to one, and
prevent paths from appearing in committed candidate JSON.

```python
class CandidateTests(unittest.TestCase):
    def test_loads_current_candidate(self):
        candidate = reaper_lab.load_candidate(ROOT / "reaper/candidates/current-independent-v1.json")
        self.assertEqual(candidate.identifier, "current-independent-v1")
        self.assertAlmostEqual(candidate.drive_per_macro, 1.25)
        self.assertAlmostEqual(candidate.even_normalisation, 0.187)

    def test_rejects_unknown_or_non_finite_values(self):
        payload = valid_candidate()
        payload["surprise"] = 1
        with self.assertRaisesRegex(ValueError, "unknown candidate field"):
            reaper_lab.parse_candidate(payload)
        payload = valid_candidate()
        payload["drive_per_macro"] = float("nan")
        with self.assertRaisesRegex(ValueError, "finite"):
            reaper_lab.parse_candidate(payload)

    def test_requires_normalised_polynomial_weights(self):
        payload = valid_candidate()
        payload["odd3_weight"] = 0.8
        payload["odd5_weight"] = 0.3
        with self.assertRaisesRegex(ValueError, "odd weights"):
            reaper_lab.parse_candidate(payload)
```

**Step 2: Run the test and confirm RED**

Run:

```bash
PYTHONPATH=quality python3 -m unittest quality.tests.test_reaper_lab -v
```

Expected: import failure because `quality/reaper_lab.py` does not exist.

**Step 3: Implement the strict data model and CLI skeleton**

Create an immutable `Candidate` dataclass and `load_candidate()` /
`parse_candidate()` functions. Validate an exact key set; use
`math.isfinite()` for every number; accept only identifier pattern
`[a-z0-9][a-z0-9-]{2,63}`. Add CLI subcommands `validate`, `stage`, `render`,
`analyse`, and `listening-project`, but make unimplemented subcommands exit 2
with a clear message until their tasks land.

The candidate fields are exactly:

```text
schema_version, id,
lowpass_cutoff_hz, low_band_gain, harmonic_drive_lowpass_hz,
transient_attack_ms, transient_release_ms, attack_attenuation,
engine_attack_ms, engine_release_ms,
drive_per_macro, program_weight_floor, program_weight_scale,
program_envelope_scale, odd3_weight, odd5_weight,
even2_weight, even4_weight, even_normalisation,
circuit_blend, residual_gain
```

**Step 4: Add the exact current baseline**

```json
{
  "schema_version": 1,
  "id": "current-independent-v1",
  "lowpass_cutoff_hz": 200.0,
  "low_band_gain": 0.72,
  "harmonic_drive_lowpass_hz": 15000.0,
  "transient_attack_ms": 3.0,
  "transient_release_ms": 60.0,
  "attack_attenuation": 0.87,
  "engine_attack_ms": 2.0,
  "engine_release_ms": 80.0,
  "drive_per_macro": 1.25,
  "program_weight_floor": 0.35,
  "program_weight_scale": 0.65,
  "program_envelope_scale": 3.0,
  "odd3_weight": 0.75,
  "odd5_weight": 0.25,
  "even2_weight": 0.75,
  "even4_weight": 0.25,
  "even_normalisation": 0.187,
  "circuit_blend": 0.25,
  "residual_gain": 0.6
}
```

**Step 5: Ignore generated/private lab state**

Add:

```gitignore
reaper/out/
reaper/sources.local.json
```

Do not ignore the controlled JSFX, Lua, candidate JSON, protocol, or tests.

**Step 6: Run GREEN and commit**

```bash
PYTHONPATH=quality python3 -m unittest quality.tests.test_reaper_lab -v
git add .gitignore quality/reaper_lab.py quality/tests/test_reaper_lab.py reaper/candidates/current-independent-v1.json
git commit -m "feat(reaper): define DSP candidate contract"
```

Expected: candidate tests pass.

### Task 2: Build the project-local JSFX screening prototype

**Files:**
- Create: `reaper/Effects/EON/YinYeng_DSP_Lab.jsfx`
- Create: `reaper/Effects/EON/yinyeng_candidate.jsfx-inc.example`
- Modify: `quality/reaper_lab.py`
- Modify: `quality/tests/test_reaper_lab.py`

**Step 1: Write failing staging and JSFX-contract tests**

Test that `stage_candidate()` creates an isolated resource tree, copies the
prototype, writes a generated include containing every coefficient, and never
writes a source-audio path into the staged JSFX.

```python
def test_stage_candidate_writes_reproducible_jsfx_include(self):
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        candidate = reaper_lab.load_candidate(BASELINE)
        manifest = reaper_lab.stage_candidate(candidate, root)
        include = root / "Effects/EON/yinyeng_candidate.jsfx-inc"
        self.assertIn("drive_per_macro = 1.25;", include.read_text())
        self.assertEqual(manifest["candidate_id"], candidate.identifier)
        self.assertEqual(manifest["candidate_sha256"], reaper_lab.sha256(BASELINE))
```

**Step 2: Run RED**

```bash
PYTHONPATH=quality python3 -m unittest quality.tests.test_reaper_lab -v
```

Expected: missing `stage_candidate()`.

**Step 3: Implement the JSFX signal path**

Use `desc:EON YinYeng DSP Lab - NOT FOR SHIPPING` and expose only lab sliders:
Yin, Yang, Input, Mix, Output, and audition bypass. Auto Gain stays off so
loudness matching is external. Implement stereo-independent state for:

1. 200 Hz low-band protection.
2. Fast/slow transient envelopes and attack attenuation.
3. 15 kHz nonlinear-drive low-pass.
4. Harmonic-engine programme envelope.
5. Independent `tanh()` drive for Yin and Yang.
6. `x^3/x^5` odd residual and same-sign `2*x^2/2*x^4` even residual.
7. Independent 41.66 ms DC blockers.
8. Dry residual restoration, mix, and output gain.

The critical sample formula must remain structurally equivalent to:

```eel
x_odd  = tanh(shaped * (1 + drive_per_macro * yin));
x_even = tanh(shaped * (1 + drive_per_macro * yang));
x_odd2 = x_odd * x_odd;
x_even2 = x_even * x_even;
odd3 = x_odd * x_odd2;
odd5 = odd3 * x_odd2;
even2 = 2 * x_even2;
even4 = 2 * x_even2 * x_even2;
odd = yin * program_weight * (odd3_weight * odd3 + odd5_weight * odd5);
even = yang * program_weight * even_normalisation *
       (even2_weight * even2 + even4_weight * even4);
wet = dry + residual_gain * (dc_block(odd) + dc_block(even));
spl = dry * (1 - mix) + wet * mix;
```

Use sample-rate-derived coefficients in `@init`; clear state on transport start
and sample-rate change. Clamp non-finite/absurd input to silence before any
recursive state. Do not implement the WDF branch in JSFX.

**Step 4: Implement deterministic staging**

`stage_candidate()` copies controlled files into `reaper/out/profile/Effects/EON`,
writes `yinyeng_candidate.jsfx-inc`, and writes `stage-manifest.json` containing
REAPER version, candidate/source hashes, and no private paths.

**Step 5: Run tests and commit**

```bash
PYTHONPATH=quality python3 -m unittest quality.tests.test_reaper_lab -v
git add reaper/Effects quality/reaper_lab.py quality/tests/test_reaper_lab.py
git commit -m "feat(reaper): add YinYeng JSFX screening path"
```

### Task 3: Add isolated REAPER launch and render projects

**Files:**
- Create: `reaper/projects/YinYeng-JSFX-Render.RPP.in`
- Create: `reaper/Scripts/EON/create_yinyeng_live_lab.lua`
- Modify: `quality/reaper_lab.py`
- Modify: `quality/tests/test_reaper_lab.py`

**Step 1: Write failing command-construction tests**

Inject the REAPER binary runner so unit tests do not launch a GUI. Assert the
exact local binary and isolation flags:

```python
expected_prefix = [
    "/Applications/REAPER.app/Contents/MacOS/REAPER",
    "-newinst", "-nosplash", "-cfgfile", str(profile / "reaper.ini")
]
self.assertEqual(reaper_lab.reaper_command(profile)[:5], expected_prefix)
```

Also test path escaping for spaces and ampersands and reject output/project
paths outside `reaper/out/`.

**Step 2: Run RED, then implement profile staging**

```bash
PYTHONPATH=quality python3 -m unittest quality.tests.test_reaper_lab -v
```

Create `reaper/out/profile/reaper.ini` with monitoring FX disabled, a fixed
48 kHz project rate, deterministic render format (stereo float32 WAV), and the
project-local VST/JSFX paths. Use the installed REAPER 7.79 command contract:

```bash
/Applications/REAPER.app/Contents/MacOS/REAPER -newinst -nosplash -cfgfile /absolute/reaper/out/profile/reaper.ini -renderproject /absolute/project.rpp
```

**Step 3: Create the headless JSFX render template**

The template contains exactly one source item, one JSFX instance, no master or
monitoring FX, a time selection matching the source, and placeholders for the
source, candidate parameters, sample rate, and render target. Materialize a new
RPP per render; never edit/reuse a completed project in place.

**Step 4: Create the interactive live-lab script**

The Lua script reads environment variables, validates them, creates these
tracks, and saves under `reaper/out/projects/`:

```text
01 SOURCE
02 YINYENG VST3 LIVE
03 JSFX SCREEN
04 ANALYSER
```

Only one audition track may be soloed. Add automation lanes for Yin, Yang,
Mix, Bypass, and Quality on the VST3 track. Add markers for silence, steady
tone, transient, and programme excerpts. If the VST3 or JSFX cannot be added,
show one clear REAPER console error and do not save a misleading project.

**Step 5: Smoke-test the real REAPER binary**

Generate a one-second 375 Hz fixture with the existing renderer, materialize a
JSFX render project, and run `-renderproject`. Expected: exit 0, one non-empty
stereo float32 WAV, no modal dialog, no use of the user's default REAPER profile.

**Step 6: Commit**

```bash
git add reaper/projects reaper/Scripts quality/reaper_lab.py quality/tests/test_reaper_lab.py
git commit -m "feat(reaper): add isolated render and live lab"
```

### Task 4: Prove JSFX against the WDF-OFF C++ reference

**Files:**
- Modify: `quality/reaper_lab.py`
- Modify: `quality/tests/test_reaper_lab.py`
- Modify: `CMakeLists.txt`

**Step 1: Write failing alignment/signature tests**

Add deterministic cross-correlation alignment and compare H2, H3, THD, peak,
and residual RMS. Unit-test with a delayed known signal and a known harmonic
mixture.

```python
def test_align_finds_integer_delay(self):
    reference = [0.0] * 64 + make_sine(375.0, 48000, 4096)
    delayed = [0.0] * 17 + reference[:-17]
    aligned = reaper_lab.align(reference, delayed, max_lag=256)
    self.assertEqual(aligned.lag, 17)

def test_signature_gate_accepts_close_harmonics(self):
    result = reaper_lab.compare_signatures(reference_metrics(), candidate_metrics(h2_delta=.2, h3_delta=-.3))
    self.assertTrue(result.passed)
```

**Step 2: Add a named DSP-only renderer configuration**

Keep the existing plugin renderer untouched. Document/configure a Release
build with `YINYENG_BUILD_PLUGIN=OFF` and `YINYENG_ENABLE_WDF=OFF`; this is the
only reference that the JSFX baseline may be called equivalent to.

**Step 3: Render the calibration matrix**

At 48 and 96 kHz, render 375 Hz at amplitudes 0.1, 0.4, and 0.8 for Yin-only,
Yang-only, and balanced. Compare post-warm-up signatures. Require H2/H3 and THD
within 0.75 dB, peak within 0.5 percent, and no non-finite samples. Record any
systematic residual caused by EEL2 precision rather than loosening thresholds
case by case.

**Step 4: Add an opt-in integration command**

```bash
PYTHONPATH=quality python3 quality/reaper_lab.py render --candidate reaper/candidates/current-independent-v1.json --suite calibration --reaper /Applications/REAPER.app/Contents/MacOS/REAPER --output reaper/out/calibration
```

The command must clear/create its run directory, bind hashes into `report.json`,
and return nonzero on any failure. It is local integration evidence, not a
mandatory cross-platform CTest.

**Step 5: Run and commit**

```bash
PYTHONPATH=quality python3 -m unittest discover -s quality/tests -v
PYTHONPATH=quality python3 quality/reaper_lab.py render --candidate reaper/candidates/current-independent-v1.json --suite calibration --reaper /Applications/REAPER.app/Contents/MacOS/REAPER --output reaper/out/calibration
git add CMakeLists.txt quality/reaper_lab.py quality/tests/test_reaper_lab.py
git commit -m "test(reaper): verify JSFX harmonic reference"
```

### Task 5: Add programme rendering and verified loudness matching

**Files:**
- Modify: `quality/reaper_lab.py`
- Modify: `quality/sound_review.py`
- Modify: `quality/tests/test_reaper_lab.py`
- Modify: `quality/tests/test_sound_review.py`
- Create: `reaper/sources.local.json.example`

**Step 1: Refactor existing matching helpers under tests**

Move no math until characterization tests cover the current multichannel RMS
matching and shared peak-safety scale. Expose reusable functions from
`sound_review.py`; preserve all existing 11 test results.

**Step 2: Add a local source registry contract**

The example contains labels and bounds, not private absolute paths:

```json
{
  "personal-mix": {"path": "REPLACE_LOCALLY", "start_seconds": 45, "duration_seconds": 12},
  "vocal-guide": {"path": "REPLACE_LOCALLY", "start_seconds": 35, "duration_seconds": 12},
  "drum-loop": {"path": "REPLACE_LOCALLY", "start_seconds": 0, "duration_seconds": 10},
  "vocal-loop": {"path": "REPLACE_LOCALLY", "start_seconds": 0, "duration_seconds": 8}
}
```

At runtime, hash each source and record only label, basename, excerpt bounds,
and SHA-256 in reports.

**Step 3: Implement baseline/candidate stem creation**

Use `YinYengQualityRender` for both real C++ builds. Trim identical warm-up,
align integer latency, RMS-match within 0.05 dB, verify integrated loudness
within 0.2 LU using ffmpeg's EBU R128 measurement, then apply one shared scale
to keep all stems below 0.95 sample peak. A failed match must remove/invalidates
the trial stems.

**Step 4: Add programme and fixture tests**

Test stereo/antiphase matching, latency alignment, source-path redaction,
stale-output rejection, and deterministic shared scaling. Run:

```bash
PYTHONPATH=quality python3 -m unittest discover -s quality/tests -v
```

**Step 5: Commit**

```bash
git add quality/reaper_lab.py quality/sound_review.py quality/tests reaper/sources.local.json.example
git commit -m "feat(reaper): build verified listening stems"
```

### Task 6: Add randomized REAPER preference testing

**Files:**
- Create: `reaper/Scripts/EON/yinyeng_blind_ab.lua`
- Create: `reaper/LISTENING_PROTOCOL.md`
- Modify: `quality/reaper_lab.py`
- Modify: `quality/tests/test_reaper_lab.py`

**Step 1: Write failing randomization and result-parser tests**

Use an injected seed in tests only. The public session metadata must contain
trial IDs but must not reveal which file is A or B. The private mapping lives
under ignored `reaper/out/` and is revealed only after the trial set closes.

```python
def test_public_session_does_not_reveal_mapping(self):
    session = reaper_lab.make_blind_session(trials(), seed=7)
    self.assertNotIn("candidate", session.public_json.read_text())
    self.assertIn("candidate", session.private_key.read_text())

def test_acceptance_requires_eight_of_twelve_and_no_regression(self):
    result = reaper_lab.score_preferences(valid_votes(candidate_wins=8, regressions=1))
    self.assertTrue(result.accepted)
```

**Step 2: Implement the session builder**

Build one project containing paired A/B tracks per trial. The Lua controller
provides actions for A, B, next, previous, choose A, choose B, tie, confidence,
and one-line note. It must prevent A and B from sounding simultaneously and
append each completed vote to `reaper/out/listening/<run>/votes.tsv`.

**Step 3: Write the listening protocol**

Specify calibrated monitoring level, a five-minute familiarization pass,
maximum 20-minute blocks, breaks between blocks, no visible waveform/name
clues, no level changes during a trial, and the 12-trial acceptance rule. Cover
Yin-only, Yang-only, and balanced settings across the four real sources.

**Step 4: Validate the project in REAPER**

Launch the isolated profile interactively, confirm button/key actions, close
and reopen to prove state persistence, complete a disposable four-trial run,
then verify the parser rejects duplicate or incomplete votes.

**Step 5: Commit**

```bash
git add reaper/Scripts/EON/yinyeng_blind_ab.lua reaper/LISTENING_PROTOCOL.md quality/reaper_lab.py quality/tests/test_reaper_lab.py
git commit -m "feat(reaper): add blind DSP preference session"
```

### Task 7: Run two bounded candidate rounds

**Files:**
- Create: `reaper/candidates/<candidate-id>.json` for at most three candidates per round
- Create: `docs/sound-quality-review/<date>-reaper-screen/CANDIDATE-LEDGER.md`

**Step 1: Snapshot the production baseline**

Record commit and renderer SHA-256, REAPER version, macOS version, source hashes,
device/sample-rate settings, objective metrics, and REAPER FX CPU observations.
Never overwrite this run.

**Step 2: Define round-one candidates**

Change one perceptual family per candidate:

- `smooth-density`: high-order odd/even weights and macro drive only.
- `dynamic-breath`: programme-weight floor/slope and envelope timing only.
- `top-end-drive`: harmonic-drive cutoff and transient attenuation only.

Keep `circuit_blend`, public parameters, level matching, and output trim fixed.
Validate JSON before opening REAPER.

**Step 3: Objective-screen every JSFX candidate**

Reject non-monotonic behaviour, >3 dB macro cross-talk, non-finite output,
peak overflow, or a folded-harmonic result worse than the fixed limits. Do a
short sighted REAPER pass and retain at most two candidates.

**Step 4: Promote retained settings one at a time into temporary C++ commits**

Use Task 8's test-first procedure. Render WDF-ON/High and WDF-ON/Normal stems
through the real plug-in processor. Revert/reject the candidate commit if it
misses any objective gate; do not compensate after seeing blind labels.

**Step 5: Run the 12-trial blind confirmation**

Score only valid matched trials. Reveal labels after all votes are locked.
Record preference count, confidence distribution, comments, objective metrics,
and outcome. If no candidate qualifies, run one more round informed by the
ledger; stop after round two and keep the baseline if no winner exists.

**Step 6: Commit the evidence ledger**

```bash
git add reaper/candidates docs/sound-quality-review/*-reaper-screen/CANDIDATE-LEDGER.md
git commit -m "docs(audio): record REAPER candidate decision"
```

### Task 8: Promote the listening winner into production C++

**Files:**
- Create: `Source/DSP/HarmonicTuning.h`
- Modify: `Source/DSP/HarmonicEngine.cpp:8-119`
- Modify: `Source/DSP/YinYengDSP.cpp:21-204`
- Modify: `Tests/DSPTests.cpp:402-755`
- Modify: `Tests/PluginTests.cpp:620-705`
- Modify: `Tests/PresetRenderTests.cpp`

**Step 1: Write behavioural tests from the winning evidence**

Add only perceptually meaningful contracts: the winner's harmonic-density
window, transient preservation, macro independence, and alias/IMD ceilings.
Do not write tests that merely assert coefficient values.

**Step 2: Run RED against the current production DSP**

```bash
cmake --build /tmp/yinyeng-reaper-build --config Release -j 8
/tmp/yinyeng-reaper-build/YinYengDSPTests
```

Expected: at least one new winner-specific behaviour fails; all earlier tests
still pass. Save the exact failing output in the candidate ledger.

**Step 3: Centralize internal tuning constants**

Create `constexpr HarmonicTuning kProductionTuning` in a header used by the two
DSP implementation files. Keep it internal: no public/plugin parameter, state,
preset, or UI change. Preserve all finite guards and state initialization.

**Step 4: Implement the minimal winning change**

Port only coefficient/formula changes proven in REAPER. Retain WDF projection,
independent macro drive, DC blocking, dry-path reconstruction, oversampling,
and parameter smoothing unless the accepted candidate explicitly tested a
change to one of them.

**Step 5: Run GREEN in WDF ON and OFF builds**

```bash
cmake --build /tmp/yinyeng-reaper-build --config Release -j 8
ctest --test-dir /tmp/yinyeng-reaper-build --output-on-failure
cmake -S /tmp/yinyeng-reaper-src -B /tmp/yinyeng-reaper-wdf-off -DCMAKE_BUILD_TYPE=Release -DYINYENG_ENABLE_WDF=OFF
cmake --build /tmp/yinyeng-reaper-wdf-off -j 8
ctest --test-dir /tmp/yinyeng-reaper-wdf-off --output-on-failure
```

**Step 6: Commit**

```bash
git add Source/DSP Tests
git commit -m "feat(dsp): promote REAPER-approved harmonic tuning"
```

If no candidate won, skip Tasks 8's code change and instead record a decision
to retain `current-independent-v1`.

### Task 9: Validate the final VST3 live in REAPER

**Files:**
- Modify: `TEST_REPORT.md`
- Modify: `docs/harmonic-engine-v2/PROGRESS.md`
- Create: `docs/sound-quality-review/<date>-reaper-approved/REAPER-VALIDATION.md`

**Step 1: Build and hash the final artifacts**

Use an ampersand-free source symlink and a fresh Release build. Record the
commit and SHA-256 of the VST3 executable and bundle manifest. Preserve the
currently installed YinYeng bundle. For validation use an isolated development
scan path and disposable project; do not overwrite the daily-use installation.
Final installation belongs to the personal plan's packaging step, with a backup.

**Step 2: Verify host loading and output parity**

In the isolated REAPER profile, rescan the scoped development path, insert YinYeng, load the
same source and fixed parameters, and render. Compare with
`YinYengQualityRender` after latency alignment; require correlation >= 0.99999
and relative residual RMS <= -80 dB.

**Step 3: Exercise DAW behaviour**

At 44.1, 48, and 96 kHz and the available requested buffer sizes, verify:

- Yin/Yang continuous automation and simultaneous opposing sweeps.
- Input, Mix, and Output automation.
- Bypass and Eco/Normal/High changes during playback.
- Save, close, reopen, and exact state/preset recall.
- Mono and stereo tracks, transport stop/start, seek, and loop boundaries.
- No repeatable click, dropout, stale latency, silence burst, or non-finite peak.

**Step 4: Measure relative CPU**

Use the same project, source, sample rate, buffer, and track count for baseline
and final builds. Capture at least 60 seconds after warm-up and record median,
p95, and maximum when available. Reject >10 percent Normal or >15 percent High
relative regression or any repeatable underrun.

**Step 5: Run platform validators without overstating them**

Run `auval` and pluginval when present and record tool versions and exact bundle
hashes. A missing validator is recorded as unavailable, not passed.

**Step 6: Commit host evidence**

```bash
git add TEST_REPORT.md docs/harmonic-engine-v2/PROGRESS.md docs/sound-quality-review/*-reaper-approved/REAPER-VALIDATION.md
git commit -m "docs(audio): record final REAPER validation"
```

### Task 9b: Validate the same final VST3 in Ableton Live

The user also requires Ableton Live. This supplements Task 9; REAPER and its
blind-listening acceptance remain required. Both host gates are currently
unverified until actual execution evidence exists.

Discover the installed Live version and architecture at execution time. Use a
disposable Live Set and a scoped development scan path for the identical hashed
VST3 tested in REAPER. Do not overwrite daily-use installed bundles or user Sets
as part of this verification. Record a blocked scan/access step if necessary.

Repeat Task 9's load, parameter automation, playback bypass/quality changes,
latency, presets and save/close/restart/restore checks at 44.1/48/96 kHz and the
requested available buffers. Record UI layout and absence/presence of clicks,
dropouts and invalid output. Where host render comparison is performed, retain
the same alignment and residual criteria; unsupported measurements remain
unavailable, not passed.

Measure baseline-relative CPU within Live using identical conditions and the
Task 9 warm-up, observation period and regression limits. Report REAPER and Live
separately: raw CPU meter percentages are not interchangeable. Do not infer
percentiles from a screenshot if the host does not expose sampled observations.

Create LIVE-VALIDATION.md beside REAPER-VALIDATION.md. Include host version,
plugin executable/manifest hashes, source, settings, project, results and pending
checks. Keep both reports pending while the Mac is locked or actual runs are
unfinished. REAPER blind votes do not substitute for Live host compatibility.

### Task 10: Run final gates and package the listening evidence

**Files:**
- Modify: `docs/sound-quality-review/<date>-reaper-approved/REPORT.md`
- Create locally only: `docs/sound-quality-review/yinyeng-reaper-approved-<date>.zip`

**Step 1: Run every automated gate from the final commit**

```bash
ctest --test-dir /tmp/yinyeng-reaper-build --output-on-failure
PYTHONPATH=quality python3 -m unittest discover -s quality/tests -v
PYTHONPATH=tools/audio-quality-gate/src python3 -m unittest discover -s tools/audio-quality-gate/tests -v
PYTHONPATH=tools/audio-quality-gate/src python3 -m aqg run --config quality/aqg.toml --suite core --build-dir /tmp/yinyeng-reaper-build --report-dir /tmp/yinyeng-aqg-reaper-final
```

Expected: all native/Python tests pass and AQG prints `AQG PASSED`.

**Step 2: Regenerate the final sound-review pack**

Run `quality/sound_review.py` with the final renderer, new output directory,
fresh AQG report, and the four local source specs. Verify source hashes,
matching residuals, alias/IMD thresholds, and manifest hashes.

**Step 3: Bind subjective and host evidence**

Add candidate ID, baseline/final commit hashes, VST3 hashes, REAPER and Live
versions, project/profile hashes, blind vote summary, per-host CPU comparisons, and explicit
evidence boundaries to `REPORT.md`. Do not commit randomization keys or WAVs.

**Step 4: Create and verify the local archive**

```bash
zip -qr docs/sound-quality-review/yinyeng-reaper-approved-<date>.zip docs/sound-quality-review/<date>-reaper-approved
unzip -t docs/sound-quality-review/yinyeng-reaper-approved-<date>.zip
shasum -a 256 docs/sound-quality-review/yinyeng-reaper-approved-<date>.zip
```

Expected: no archive errors and one recorded SHA-256.

**Step 5: Final commit and branch completion**

```bash
git add docs/sound-quality-review/<date>-reaper-approved
git commit -m "docs(audio): publish REAPER-approved DSP evidence"
git status --short
```

Expected: empty tracked worktree status. Review the full branch, push it to the
private remote, and integrate only after confirming the report identifies
automated, host, and human-listening evidence separately.

## Expected final deliverables

- Reproducible project-local JSFX and isolated REAPER lab launcher.
- Strict candidate registry and two-round decision ledger.
- Randomized, level-verified listening project and locked vote record.
- Either a test-backed C++ tuning winner or an explicit evidence-backed decision
  to retain the current DSP.
- Final CTest/AQG, live REAPER, automation/state, CPU, and listening evidence.
- Integrity-checked local A/B ZIP with no private source audio committed to Git.
