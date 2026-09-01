# YinYeng architecture

YinYeng is a real-time stereo harmonic processor. The audio-thread core is a
JUCE-independent static library (`YinYengDSP`); the JUCE layer owns hosting,
automation, oversampling, state serialization, and the editor.

```mermaid
flowchart LR
    H[DAW / JUCE host] --> P[PluginProcessor]
    P --> O[2x / 4x / 8x FIR oversampling]
    O --> I[Input trim + 10 ms parameter smoothing]
    I --> B[200 Hz low-band protection]
    B --> D[Transient density control]
    D --> YIN[YIN: cubic + quintic odd residual]
    D --> YANG[YANG: polynomial + WDF even residual]
    YIN --> DC[Per-path DC blocking]
    YANG --> DC
    DC --> L[Power-linked Auto Gain]
    L --> M[Equal-power wet/dry + output trim]
    M --> H
```

## Module boundaries

- `Source/DSP/HarmonicEngine.*`: bounded odd/even residual generation,
  program envelope, and DC blocking.
- `Source/DSP/AnalogEvenStage.*`: allocation-free chowdsp_wdf single-diode
  circuit. It evaluates both input polarities and projects the circuit transfer
  onto its even-symmetric component so YANG cannot leak an odd transfer term.
- `Source/DSP/YinYengDSP.*`: input safety, low-band protection, normalised
  fast/slow transient control, smoothing, wet/dry, and level-matcher routing.
- `Source/DSP/LevelMatcher.*`: stereo-power-linked auto-gain analysis.
- `Source/PluginProcessor.*`: JUCE host adapter and 2x/4x/8x FIR half-band
  quality paths with equal latency and bounded quality crossfades.
- `Source/PluginEditor.*`: resizeable Taiji-based interface.

## Real-time contract

`prepare()` initialises every recursive state before processing. The audio
callback performs no allocation, lock, file/network I/O, or logging. Non-finite
host samples are replaced before entering filters or envelopes. WDF topology is
constructed with static template members; sample processing only updates scalar
wave variables. Parameter IDs and the yin/yang 0..1 macro contract remain stable.

## Dependency contract

- chowdsp_wdf is fetched at pinned commit
  `43bcd295e8403de913f9966f4fd7ff9d17c9f1a5` and can be disabled with
  `YINYENG_ENABLE_WDF=OFF` for an offline polynomial-only fallback build.
- The dependency is BSD-3-Clause. `THIRD_PARTY_NOTICES.md` must accompany a
  binary distribution.
- RTNeural is research-only. It is not linked into the product until a licensed,
  reproducible training/reference corpus passes the Phase 5 gate.

## Evidence boundary

Release source/build/CTest evidence does not imply installation, pluginval,
auval host discovery, Developer ID signing/notarization, or DAW listening proof.
Those are separate release gates.
