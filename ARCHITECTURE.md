# YinYeng architecture

YinYeng is a real-time stereo harmonic processor. The audio-thread core is a
JUCE-independent static library (`YinYengDSP`); the JUCE layer owns hosting,
automation, oversampling, state serialization, and the editor.

```mermaid
flowchart LR
    H[DAW / JUCE host] --> P[PluginProcessor]
    P --> O[StereoOversampler 2x/4x/8x, SR-adaptive]
    O --> I[Input trim + 10 ms parameter smoothing]
    I --> B[Low-band protection: driven minus 200 Hz LP x0.72]
    B --> T[Fast/slow envelope transient control]
    T --> D[Butterworth drive lowpass, fixed 9 kHz]
    D --> E[HarmonicEngine: ADAA tanh drive + ADAA-2 odd/even residuals]
    E --> YIN[YIN: atan odd shaper + push-pull triode]
    E --> YANG[YANG: x^2/x^4 even poly + soft-rect knee + WDF diode cascade]
    YIN --> R[Residual = wet minus input]
    YANG --> R
    R --> F[Flux integrator low band, yin-gated]
    F --> AF[Optional analog finish: HF damping + seeded noise]
    AF --> PL[Plate/output-stage residual lowpass]
    PL --> S[Stereo power-sag attenuation]
    S --> L[Power-linked Auto Gain]
    L --> TP[Output gain; above 0 dB a Jiles-Atherton tape stage + level-tracked HF damping]
    TP --> M[Soft ceiling + wet/dry mix + 0.98 safety]
    M --> H
```

## Module boundaries

- `Source/DSP/HarmonicEngine.*`: per-channel bounded odd/even residual
  generation on a shared ADAA-1 antialiased tanh drive, with ADAA-2 on the
  analytic polynomial residuals, program envelope, level-tracking density,
  stereo drift, and DC blocking. YIN = odd residual (`atan(g*x)/g` odd
  shaper + biased push-pull triode) with describing-function fundamental
  compensation so the macro changes colour, not loudness. YANG = even
  residual (x^2/x^4 polynomial plus a soft-rectified upper knee blended
  65:35 with the WDF circuit cascade; a shared two-pole 6 kHz lowpass tilts
  the hot-knee and circuit residuals to roll off the upper even series),
  normalised by kEvenNormalisation = 0.187 so both macros carry equal authority.
- `Source/DSP/AnalogEvenStage.*`: allocation-free chowdsp_wdf
  single-diode circuit. Evaluates both input polarities and projects the
  transfer onto its even-symmetric component so YANG cannot leak an odd
  term. Its cascade adds a coupling-capacitor pole, a grid-charge
  compressor, a plate-load pole, and a transformer-density squaring.
- `Source/DSP/YinYengDSP.*`: input safety, low-band protection,
  normalised fast/slow transient control, drive Butterworth, the
  yin-gated flux integrator, optional analog finish, output-stage
  residual lowpass, stereo sag, wet/dry, the Jiles-Atherton tape stage
  and level-tracked HF damping above 0 dB output, ceilings, and the level
  matcher.
- `Source/DSP/LevelMatcher.*`: stereo-power-linked auto-gain analysis.
- `Source/DSP/StereoOversampler.h`: allocation-free stereo polyphase
  half-band oversampler (`StereoOversampler<1/2/3>`) with frequency-aware
  Kaiser/Remez stages and 2-lane NEON folded evaluation, preserving exact
  51/47/35 sample latency while sharing scratch across quality paths.
- `Source/PluginProcessor.*`: JUCE host adapter. Holds one QualityPath
  per quality tier, each with its own `StereoOversampler` and
  yinyeng::Processor (independent recursive state) plus shared transient
  scratch and bounded 256-sample internal chunking, latency-equalised to
  the cross-tier max so quality switches crossfade artifact-free.
- `Source/PluginEditor.*`: resizable minimal dark interface; LINK toggle
  routes the yin macro to both paths (DSP untouched).
- `Source/UI/*`: palette, layout, editor drawing, look and feel, preset
  browser and the level meter used by the editor.
- `Source/Presets/*`: factory preset table.

## Oversampling and quality tiers

Quality paths run Eco/Normal/High = nominal 1/2/3 cascaded half-band
stages via `Source/DSP/StereoOversampler.h` (stereo folded half-band FIR
with Kaiser/Remez stage 0/1/2 sets; eco uses the 51-tap stage 0).
QualityPath::prepare drops one stage per host-rate doubling above 48 kHz
(round(log2(SR/48k)), clamped to >=1) so the 2- and 3-stage paths keep an
internal rate near their 48 kHz value at 96/192 kHz; eco (already 1
stage) cannot drop further, so its internal rate doubles with the host.
Reported latency is the cross-tier
maximum, equalised by per-path compensation delays: 51/47/35 samples at
48/96/192 kHz. Switching between tiers runs a 15 ms equal-power
crossfade, primed from a bounded input-history replay on the audio
thread.

Rate-invariant time constants: every voicing constant that models a physical
time or a physical depth is expressed in hertz, milliseconds, or seconds and
converted with the path's actual internal rate, so the three tiers voice the
same at a given host rate. That covers the flux low band (a unity-DC-gain
leaky lowpass with a plain voicing depth) and the YANG thermal bias drift
(7.3 s / 19.1 s periods from elapsed time, not a fixed 48 kHz sample count).

## Real-time contract

prepare() initialises every recursive state before processing. The audio
callback performs no allocation, lock, file/network I/O, or logging
(oversampler scratch is preallocated to the prepared block size).
Non-finite host samples are replaced before entering filters or
envelopes. WDF topology is constructed with static template members;
sample processing only updates scalar wave variables. Parameter IDs and
the yin/yang 0..1 macro contract remain stable; link is a pure
parameter-level reroute that leaves stored values intact.

## Dependency contract

- eon-platform is fetched at pinned tag v0.1.8 (cmake/Platform.cmake,
  EON_PLATFORM_REF) and supplies Dsp/Oversampling.h plus the shared DSP
  primitives under Dsp/.
- chowdsp_wdf is fetched at pinned commit
  43bcd295e8403de913f9966f4fd7ff9d17c9f1a5 and can be disabled with
  YINYENG_ENABLE_WDF=OFF for an offline polynomial-only fallback build.
- chowdsp_wdf is BSD-3-Clause. THIRD_PARTY_NOTICES.md must accompany a
  binary distribution.
- RTNeural is research-only. It is not linked into the product until a
  licensed, reproducible training/reference corpus passes the Phase 5
  gate.

## Evidence boundary

Release source/build/CTest evidence does not imply installation,
pluginval, auval host discovery, Developer ID signing/notarization, or
DAW listening proof. Those are separate release gates.
