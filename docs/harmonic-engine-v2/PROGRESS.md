# Harmonic Engine V2 Progress

## Status: Phase 4 - Gated by Listening Review

## Quick Reference

- Research: `docs/harmonic-engine-v2/RESEARCH.md`
- Implementation: `docs/harmonic-engine-v2/IMPLEMENTATION.md`
- Roadmap: `docs/ALGORITHM_ROADMAP.md`

## Phase Progress

### Phase 1: Measurement Contract

**Status:** Completed

#### Tasks Completed

- 2026-09-02 Release DSP-only baseline configured in
  `/tmp/yinyeng-harmonic-v2.GmiZ49/build`.
- Existing CTest baseline passed 4/4.
- Existing 220 Hz harmonic profile reproduced.
- Added level-dependent harmonic density regression coverage.
- Fixed a medium-level fundamental cancellation caused by the driven raw
  Chebyshev linear terms.
- Reduced maximum two-macro drive from 7x to 3.5x so density now rises
  monotonically: 0.0274 -> 0.1310 -> 0.3326.
- Replaced the zero-valued first-sample transient assertion with real attack
  window peak and residual-density measurements.
- Phase 1 Release DSP CTest passed 4/4.

#### Decisions Made

- Public yin/yang parameters and 24 factory presets remain unchanged.
- Phase 2 uses chowdsp_wdf static templates pinned to
  `43bcd295e8403de913f9966f4fd7ff9d17c9f1a5`.
- RTNeural is gated behind training data/reference validation and is not a
  Phase 1/2 runtime dependency.

#### Blockers

- None for Phase 1.

### Phase 2: WDF YANG Prototype

**Status:** Completed

#### Tasks Completed

- Pinned chowdsp_wdf and added an OFF fallback build option.
- Implemented static single-diode `AnalogEvenStage` with no callback allocation.
- Rejected the first raw asymmetric transfer because it leaked odd harmonics.
- Projected the circuit residual onto `(f(x) + f(-x)) / 2`, restoring the
  YANG=even contract.
- WDF ON and OFF DSP builds both pass 4/4.
- Full Universal-2 VST3/AU/Standalone build and CTest pass 8/8.

#### Decisions Made

- Circuit colour is a 25% component of the existing YANG polynomial residual.
- `THIRD_PARTY_NOTICES.md` is required in future binary packages.

### Phase 3: Transient Dynamic Harmonics

**Status:** Completed

#### Tasks Completed

- Replaced absolute attack delta with a level-normalised fast/slow envelope ratio.
- Set bounded maximum attack attenuation to 87% for the harmonic input only;
  the dry attack remains intact.
- Added 48/192 kHz attack/sustain timing invariance coverage.
- Measured transient residual density: attack 0.0371, sustain 0.0430.

### Phase 4: Frequency-Dependent Harmonic Split

**Status:** Gated

#### Blockers

- WDF and dynamic-harmonic changes need real DAW A/B listening before adding a
  crossover that would further change phase and timbre.

### Phase 5: Triode Reference and Neural Gate

**Status:** Not Started

## Session Log

### 2026-09-02

- Confirmed current main at `fda28c0` before implementation.
- Verified current source and DSP test baseline.
- Verified upstream repository/license/API information for chowdsp_wdf and RTNeural.
- Created research, implementation and progress documents.
- Completed Phase 1 measurement contract and transfer-function tuning.
- Completed Phase 2 WDF YANG prototype and Phase 3 transient dynamics.
- Full Release CTest passed 8/8 in `/tmp/yinyeng-full-v2.xFg8fk/build`.
- Alias probe at 14 kHz / 0.8 amplitude measured Eco 1.024e-2,
  Normal 2.016e-5, High 9.708e-6.
- Identical 96-preset core render workload: WDF ON 1.64 s real / 1.61 s user,
  WDF OFF 1.22 s real / 1.19 s user (single-run measurement, about 35% core
  workload overhead; not a DAW CPU benchmark).

## Files Changed

- `docs/ALGORITHM_ROADMAP.md` (untracked from previous planning turn)
- `docs/harmonic-engine-v2/RESEARCH.md`
- `docs/harmonic-engine-v2/IMPLEMENTATION.md`
- `docs/harmonic-engine-v2/PROGRESS.md`
- `Source/DSP/HarmonicEngine.cpp`
- `Tests/DSPTests.cpp`
- `Source/DSP/AnalogEvenStage.h`
- `Source/DSP/AnalogEvenStage.cpp`
- `Source/DSP/YinYengDSP.cpp`
- `Tests/PluginTests.cpp`
- `CMakeLists.txt`
- `ARCHITECTURE.md`
- `THIRD_PARTY_NOTICES.md`

## Architectural Decisions

- Product audio callback stays allocation-free and lock-free.
- External DSP dependencies are pinned by commit hash.
- A physical/neural model is not accepted on architecture alone; it must beat
  the WDF/current engine on measured error, CPU, and listening evidence.

## Lessons Learned

- Existing tests establish macro identity well but need stronger level-growth
  and transient-density regression contracts before the transfer function changes.
