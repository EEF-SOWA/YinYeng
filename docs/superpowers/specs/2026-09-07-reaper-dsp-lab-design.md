# YinYeng REAPER DSP Lab Design

Date: 2026-09-07

## Understanding summary

- Build a reproducible REAPER lab for improving YinYeng's audible DSP quality.
- Use JSFX for fast, reversible exploration of transfer functions and dynamics.
- Make final listening decisions from the real JUCE VST3 path, including WDF
  colour and the selected oversampling mode.
- Compare candidates against the current independent-macro DSP with
  level-matched, randomized listening trials on synthetic and real programme
  material.
- Keep the public Yin, Yang, Input, Mix, Output, Auto Gain, Quality, and Bypass
  contract unchanged.
- Keep Music-folder source audio, rendered WAV files, and local REAPER state out
  of Git; retain hashes, measurements, and listening decisions as evidence.
- Treat automated DSP checks, REAPER host operation, and human listening as
  separate gates that must all pass before a candidate is promoted.

## Assumptions and non-functional requirements

- The primary development host is this Apple-Silicon Mac with REAPER 7.79.
- The shipped plug-in remains Universal 2 VST3/AU/Standalone and does not depend
  on REAPER, JSFX, ReaScript, Python, or a local Music library.
- Listening covers 44.1, 48, and 96 kHz where useful; live validation covers
  32, 64, 128, 512, and 1024-sample buffers where the audio device permits.
- Product DSP remains allocation-free, lock-free, finite-value-safe, and free
  of file or network I/O in the audio callback.
- Candidate renders are matched within 0.05 dB RMS and checked within 0.2 LU
  integrated loudness before a preference result is counted.
- Normal-mode CPU may not regress by more than 10 percent relative to the
  current build on the same machine and session. High may not regress by more
  than 15 percent. No repeatable underrun is acceptable.
- One developer-listener owns the first decision. A second listener is useful
  before release but is not required to finish this development cycle.
- No network access is required. Local source paths and REAPER preferences are
  privacy-sensitive local configuration.

## Explicit non-goals

- Shipping or supporting the JSFX prototype as a product.
- Adding public parameters, changing preset identity, or redesigning the UI.
- Adding a limiter merely to improve a peak metric.
- Starting the frequency-split, triode, or neural-model roadmap before this
  listening gate resolves the current engine.
- Claiming commercial readiness from an offline render or a REAPER launch.

## Considered approaches

### A. JSFX screening, real VST3 confirmation, C++ promotion — selected

JSFX exposes internal coefficients and lets the listener discover useful
regions quickly. Only the strongest one or two settings are then implemented
in C++ and rendered through `YinYengAudioProcessor`. REAPER plays randomized,
level-matched stems for the final preference decision. This has the fastest
creative loop without confusing a JSFX approximation with the shipped sound.

### B. REAPER host validation of the current VST3 only

This closes the missing DAW evidence gate but does not provide a fast way to
develop new algorithms. It is retained as the final validation step, not used
as the whole workflow.

### C. Ship JSFX and JUCE implementations together

This gives REAPER users a second format but creates two public products and two
DSP implementations to maintain. It increases drift risk and does not improve
the VST3/AU sound, so it is rejected for this cycle.

## Architecture

```text
candidate JSON
     |
     v
project-local JSFX + isolated REAPER profile
     |
     +--> fast live screening and coefficient capture
     |
     v
top candidate -> test-first C++ implementation -> YinYengQualityRender
                                             |
current baseline renderer -------------------+
                                             v
                         aligned and loudness-matched stems
                                             |
                                             v
                           randomized REAPER preference session
                                             |
                       +---------------------+-------------------+
                       |                                         |
                    reject                         objective gates + live VST3
                                                                 |
                                                                 v
                                                        promote and document
```

The project-controlled surface consists of candidate JSON files, one JSFX
prototype, one Lua session builder/listening controller, and a Python staging
and analysis CLI. Generated profiles, projects, WAV files, randomization keys,
and private source paths live under ignored `reaper/out/`.

## Candidate model

The baseline candidate records every tunable constant currently split between
`HarmonicEngine.cpp` and `YinYengDSP.cpp`: macro drive, odd/even high-order
weights, even normalization, circuit blend, programme-weight floor and slope,
envelope timing, transient attenuation, low-band protection, harmonic-drive
low-pass, and residual gain. Candidate files change only one perceptual family
per round so a win has an interpretable cause.

JSFX screening intentionally uses the WDF-disabled reference path. The current
single-diode WDF implementation is not silently approximated. Once JSFX finds a
promising polynomial/dynamic setting, the setting is implemented in the real
C++ engine with WDF enabled, re-measured, and only then admitted to blind
listening.

## Listening protocol

There are two stages. A short sighted screening pass rejects obvious losses and
selects at most two candidates. The confirmation pass uses randomized A/B
labels, identical excerpts, sample alignment, shared peak-safety scaling, and
verified level matching. The listener records preference, confidence, and a
short reason before labels are revealed.

The confirmation set contains the existing personal mix, vocal guide, drum
loop, and vocal loop, plus synthetic vocal, kick, snare, and drum-bus fixtures.
It emphasizes Yin-only, Yang-only, and balanced settings. A candidate advances
only if it wins at least 8 of 12 counted real-source trials, has no more than one
high-confidence programme regression, and passes every objective safety gate.
A tie keeps the current DSP.

## Objective acceptance gates

- CTest remains 9/9 or better; all Python quality-tool tests pass.
- AQG core passes from a fresh report directory and clean candidate commit.
- Yin/Yang cross-family movement remains below 3 dB.
- Own-harmonic sweeps stay monotonic at 0.1, 0.4, and 0.8 input amplitude.
- Normal worst folded harmonic remains at or below -80 dB; High remains at or
  below -90 dB on the existing sweep.
- The severe 18/19 kHz IMD case does not regress above -29 dB.
- Output peak with Auto Gain disabled does not exceed the current 1.22 baseline
  by more than 0.02; peak reduction alone is not a reason to add limiting.
- REAPER and offline-renderer outputs correlate after latency alignment, with
  relative residual RMS below -80 dB for fixed parameters.
- Parameter automation, bypass, quality switching, state restore, and preset
  recall produce no repeatable click, dropout, stale latency, or state loss.

## Failure handling

- A malformed or incomplete candidate file fails before REAPER launches.
- A missing source is reported by label; source paths are never substituted.
- A stale render directory is cleared before use and cannot satisfy a run.
- A REAPER crash, missing output, non-finite sample, channel mismatch, or sample
  count mismatch invalidates the trial.
- An unverified level match invalidates the listening vote.
- A candidate that sounds better but fails safety, alias, automation, or CPU
  gates is recorded as rejected rather than silently weakened after the vote.

## Decision log

| Decision | Alternatives | Reason |
|---|---|---|
| Use REAPER as a laboratory, not a runtime dependency | Host-only testing; ship JSFX | Preserves portable VST3/AU while adding a fast listening loop |
| Use JSFX only for coarse screening | Treat JSFX as final sound | Current WDF and JUCE oversampling must be present in the final judgment |
| Compare rendered stems for blind preference | Compare two visible live plug-ins | Prevents label bias, latency mismatch, and accidental double playback |
| Keep current DSP on a tie | Change whenever a candidate differs | Avoids novelty bias and unnecessary regression risk |
| Limit exploration to two rounds of at most three candidates | Open-ended tweaking | Controls fatigue and preserves causal interpretation |
| Store evidence, not copyrighted/private audio | Commit the full session media | Keeps the repository small and protects local Music sources |

## Completion boundary

Completion requires an accepted or explicitly rejected candidate, a REAPER
listening log, live VST3 host evidence, CTest/AQG results bound to the tested
commit, and a local A/B archive. If no candidate wins, the successful outcome
is a documented decision to retain the current independent-macro DSP.
