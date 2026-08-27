# YinYeng Commercial-Quality Redesign

## Goal

Rebuild YinYeng as a commercial-quality harmonic presence processor for vocals
and drums. The product must make sources feel more present without relying on a
loudness increase, and must present that processing through a premium,
modernized Yin-Yang interface centered on two macro controls.

## Product principles

- YIN controls the weight and density created by odd harmonics.
- YANG controls the clarity and presence created by even harmonics.
- The default workflow is fast enough to understand without an algorithm menu.
- Level-matched comparison is a first-class feature rather than an afterthought.
- Sound quality, realtime safety, and repeatable measurement take priority over
  preserving compatibility with the current parameter layout.

## Scope

### Included

- A redesigned odd- and even-harmonic DSP core.
- Program-dependent, frequency-dependent, and transient-aware processing.
- Eco, Normal, and High quality modes.
- Automatic perceived-level matching.
- A resizable two-macro interface with input/output metering.
- Input, Mix, Output, Auto Gain, Quality, and Bypass controls.
- Twenty-four curated factory presets and user-preset support.
- VST3, AU, and Standalone builds.
- Automated DSP, plug-in, state, and rendering tests.
- pluginval and auval validation.
- Ableton Live VST3 loading, UI, automation, preset, state-restore, quality-mode,
  Auto Gain, and bypass checks.

### Excluded

- Compatibility with parameter automation or saved state from the current
  version.
- Plug-in installation into system or user plug-in folders.
- Distribution signing, notarization, or installer creation.
- Exposing individual waveshaper algorithms on the main interface.

## Signal architecture

The processing flow is:

1. Sanitize and smooth input parameters.
2. Analyze input level, spectral balance, and transient activity.
3. Apply frequency-dependent pre-emphasis for the harmonic generators.
4. Generate and mix YIN odd harmonics and YANG even harmonics.
5. Apply anti-alias filtering and return from oversampling.
6. Remove DC and protect against non-finite or runaway output.
7. Estimate and apply slow perceived-level compensation when Auto Gain is on.
8. Perform latency-aligned dry/wet mixing and output trimming.
9. Apply a soft, click-free plug-in bypass transition.

The audio callback must remain allocation-free, lock-free, and free of file,
network, and UI work. All parameter paths must reject or normalize non-finite
and out-of-range values.

## YIN odd-harmonic engine

YIN uses a continuous, program-dependent transfer model that blends primarily
third-, fifth-, and seventh-order harmonic contributions. It increases body and
density while reducing its incremental drive at high input levels so that loud
material does not collapse into flat clipping.

The engine applies less excitation to the low bass and shapes the generated
energy toward useful vocal and drum presence regions. Its envelope response is
weighted slightly toward sustain so it can add mass without shaving the initial
attack. The macro moves through a tuned multidimensional curve rather than
scaling a single drive coefficient.

## YANG even-harmonic engine

YANG uses a controlled asymmetric transfer model that produces primarily
second-, fourth-, and sixth-order harmonic contributions. Its asymmetry is
explicitly DC-compensated, and its high-frequency contribution is bounded to
avoid brittle vocal sibilance or harsh cymbals.

The engine responds faster to transient activity than YIN so it can reveal drum
attack and vocal articulation. The macro coordinates asymmetry, drive,
frequency weighting, and wet contribution along a tuned curve.

## Quality modes

- **Eco:** 2x oversampling for low-CPU tracking and large sessions.
- **Normal:** 4x oversampling as the default realtime mode.
- **High:** 8x oversampling for critical work and rendering.

The production oversampler must use a measured high-quality anti-alias filter.
Mode changes must preserve latency alignment and crossfade between prepared
paths so that changes do not click or jump in level. Exact filter design,
transition duration, and reported latency are implementation decisions selected
from measurements.

## Auto Gain and fair comparison

Auto Gain compares smoothed pre- and post-processing energy using a
frequency-weighted level estimate. It ignores isolated peaks, observes a bounded
gain range, and changes slowly enough to avoid audible pumping. A short settling
period and smooth engagement prevent level jumps when the plug-in, preset, or
Auto Gain state changes.

The interface displays the current compensation amount. Bypass comparison must
remain latency aligned and use a soft transition so that the user can judge
harmonic character instead of loudness or timing differences.

## Interface design

The visual language is a modern studio interpretation of Yin and Yang. It uses
precise black-and-white contrast, controlled negative space, fine measurement
lines, contemporary typography, and restrained material depth. Literal brush
strokes and decorative traditional motifs are excluded.

Two interlocking large macro controls dominate the interface:

- The dark YIN control communicates odd-harmonic weight and density.
- The light YANG control communicates even-harmonic clarity and presence.

Animated harmonic rings around the macros visualize intensity and balance
without implying a scientific spectrum measurement. Input, Mix, and Output are
smaller secondary controls. Auto Gain, Quality, and Bypass have unambiguous
state buttons. Input/output meters and the Auto Gain compensation reading make
level matching visible.

The top area contains a category-aware preset browser. The layout scales from
the minimum supported editor size without clipping the macros or meters. All
controls support direct value entry, double-click reset, Shift fine adjustment,
keyboard focus, and concise tooltips.

## Parameters and state

The new stable public parameter set is:

- YIN
- YANG
- Input
- Mix
- Output
- Auto Gain
- Quality
- Bypass

Internal DSP coefficients and analyzer state are not host parameters. Plug-in
state stores all public parameters, the selected factory or user preset, and
the data necessary to restore user presets. Rapid automation is smoothed without
zipper noise. State restore must be deterministic across VST3, AU, and
Standalone formats.

## Presets

The factory bank contains twenty-four audibly distinct presets:

- **Vocal:** Presence, Body, Air Without Hype, Intimate, Lead Forward,
  Parallel Glow.
- **Drum:** Punch, Snare Crack, Kick Weight, Drum Bus Glue, Room Energy,
  Parallel Smash.
- **Bus:** Mix Presence, Gentle Density, Clean Excitement, Cohesive Heat.
- **Instrument:** Bass Definition, Guitar Forward, Keys Shine, Synth Weight.
- **Creative:** Odd Ritual, Even Bloom, Black & White, Extreme Parallel.

Every preset stores the complete public parameter state. Preset changes are
smoothed so they do not click or create abrupt gain changes. User presets can be
saved, loaded, and restored with an Ableton Live project.

## Error handling and realtime safety

- Clamp public and internal values at module boundaries.
- Replace non-finite input, state, and parameter values with safe defaults.
- Suppress denormals and remove DC introduced by asymmetric processing.
- Bound intermediate and output signals without using a hard output brickwall
  as a substitute for correct gain staging.
- Preallocate all oversampling, transition, meter, and analysis buffers.
- Degrade safely for unexpected host block sizes and supported mono/stereo bus
  layouts.

## Verification and acceptance criteria

### DSP measurements

- Measure harmonic spectra for YIN and YANG over multiple input levels.
- Confirm that the intended odd/even families dominate their respective paths.
- Compare alias energy across Eco, Normal, and High modes.
- Measure Auto Gain level error on vocal, kick, snare, and drum-bus fixtures.
- Test DC, non-finite input, denormals, silence, impulses, high-frequency stress,
  long runs, mono/stereo, supported sample rates, and varied block sizes.

### Listening evaluation

Level-matched blind A/B checks on vocal, kick, snare, and drum-bus material must
show increased presence without relying on increased loudness. Review must also
check for brittle highs, blurred bass, lost transients, pumping, and preset level
surprises.

### Build and automated validation

- Pass DSP unit tests and plug-in integration/state tests.
- Render and inspect the real JUCE editor, including its minimum and maximum
  supported sizes.
- Build VST3, AU, and Standalone targets.
- Pass pluginval and auval within the available non-install validation route.

Build success, validator success, and UI rendering are separate evidence and
must be reported separately. Installation and signing are explicitly not part
of this delivery.

### Ableton Live validation

- Load the VST3 and inspect the actual rendered UI.
- Exercise automation of YIN, YANG, Mix, Auto Gain, Quality, and Bypass.
- Change presets and quality modes during playback without clicks or level jumps.
- Save, close, reopen, and verify complete state and user-preset restoration.
- Compare bypass and Auto Gain behavior on representative vocal and drum audio.

## Delivery order

1. Add measurement fixtures and failing behavioral tests for the new engine.
2. Implement the odd/even harmonic core and safety boundaries.
3. Implement measured oversampling, mode switching, and latency alignment.
4. Implement Auto Gain and fair bypass comparison.
5. Define and tune the two macro mappings.
6. Replace the public parameter/state model.
7. Build and audition the twenty-four factory presets.
8. Implement the resizable interface and real-render inspection path.
9. Run automated, validator, listening, and Ableton Live verification.

File boundaries, class names, exact coefficients, smoothing constants, UI
dimensions, and preset numeric values are autonomous implementation decisions.
They must be chosen from measurements and real renders while preserving this
design's public behavior and acceptance criteria.
