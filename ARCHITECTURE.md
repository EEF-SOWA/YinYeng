# Yin & Yeng architecture

Yin & Yeng is a real-time stereo harmonic processor. The implementation keeps
the audio-thread core independent of JUCE (`YinYengDSP`) and uses a thin JUCE
adapter for plug-in hosting, automation, and state serialization.

```mermaid
flowchart LR
    H[DAW / JUCE host] --> P[PluginProcessor]
    P --> I[Input trim + parameter smoothing]
    I --> OS[2x/4x interpolation oversampling]
    OS --> R{Band router}
    R --> Y[Yin: polynomial harmonic enhancer]
    R --> G[Yang: dual-stage creative distortion]
    Y --> T[Tape model: bias, saturation, memory]
    G --> T
    T --> W[Dry/wet + output trim]
    W --> H
```

## Module boundaries

- `Source/DSP/YinYengDSP.*`: allocation-free DSP state and processing. It
  contains the Yin waveshaper, Yang algorithm selector, optional three-band
  router, tape memory filter, oversampling, smoothing, and safety clamps.
- `Source/PluginProcessor.*`: JUCE `AudioProcessor` adapter. The
  `AudioProcessorValueTreeState` is the single source of truth for automation,
  presets, and host state restoration.
- `Source/PluginEditor.*`: intentionally small UI shell; controls can be added
  without coupling them to the DSP implementation.
- `Tests/DSPTests.cpp`: host-independent smoke and safety tests run by CTest.

## Processing contract

`Processor::prepare()` must be called before `processStereo()`. The latter is
real-time safe: it performs no allocation, I/O, or locking. Parameters are
clamped at the boundary and smoothed over 10 ms. Output is finite and limited
to ±4.0 to prevent runaway values during development.

The current implementation follows the planned delivery order: Yin MVP,
Yang dual-stage algorithms, oversampling/output protection, multiband routing,
and tape memory. Oversampling currently uses linear sub-sample interpolation
followed by a bounded 7-tap anti-alias FIR; each multiband lane now owns an
independent tape memory/filter state. Production follow-up is a fully polyphase
half-band bank and offline golden-file/aliasing measurements before release.
