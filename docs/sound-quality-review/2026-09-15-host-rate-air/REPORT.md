# Host-rate harmonic bandwidth review

Date: 2026-09-15

## Change

The generated-harmonic drive filter now uses a 12 kHz floor and an 18 kHz
ceiling. The cutoff can widen with a real host sample rate above 48 kHz, but
the DSP receives that host rate separately from its processing rate. Internal
2x/4x quality oversampling therefore keeps the established 12 kHz cutoff and
does not trade alias rejection for extra bandwidth.

No public parameter IDs, preset indices, allocation, lock, or latency
contracts were changed.

## Objective evidence

- Fresh out-of-tree Release arm64 VST3 build, signed after JUCE manifest
  generation: inner binary SHA-256
  `c8a801f280d2b1446a51f608936411809682fe8c607f6eab5130d4dee6d911ca`.
- CTest: **9/9 passed**, including DSP, plug-in contract, editor contract,
  UIShot, fixture, and VST3 manifest tests.
- `pluginval` 1.0.4 strictness 10: **SUCCESS** on the same VST3 artifact.
- The new DSP regression test passed: at a real 96 kHz processing rate the
  generated harmonic path retains more high-frequency residual than at 48 kHz;
  the assertion is level-matched and excludes the warm-up region.
- Offline sound review on the actual plug-in processor path reported worst
  folded-harmonic estimates of **-63.96 dB (Eco), -89.57 dB (Normal), and
  -97.33 dB (High)** for the hot synthetic sweep. The severe 18/19 kHz IMD
  case measured **-34.70 dB** in Eco and **-35.15 dB** in High.

These are deterministic source/build/render gates. They do not substitute for
REAPER or Ableton Live loading, long-run CPU/dropout observation, or a human
blind listening decision.

## Installation cleanup

The user plugin roots now contain one YinYeng artifact only:

`~/Library/Audio/Plug-Ins/VST3/YinYeng.vst3`

The previous duplicate VST3 bundle, AU component, installer ZIPs, backup
bundles, and Ableton AudioUnit cache were moved to the macOS Trash. The user
VST folder contained no YinYeng `.vst` bundle. Repository `Distribution/`
artifacts were retained as historical verification evidence.
