# YinYeng harmonic-drive refinement: before and after

Date: 2026-09-06

The refinement leaves the full-band dry path untouched and applies a gentle
15 kHz one-pole low-pass only to the signal that drives the nonlinear harmonic
branch. The purpose is to reduce harsh high-frequency intermodulation and
folded products without changing the low/mid Yin-Yang identity.

| Objective measurement | Before | Tuned | Change |
|---|---:|---:|---:|
| Worst 18/19 kHz IMD, all modes/characters | -18.93 dB | -29.47 dB | 10.54 dB cleaner |
| Worst HF folded harmonic, Eco | -29.78 dB | -35.02 dB | 5.24 dB cleaner |
| Worst HF folded harmonic, Normal | -70.16 dB | -71.18 dB | 1.02 dB cleaner |
| Worst HF folded harmonic, High | -77.94 dB | -88.25 dB | 10.31 dB cleaner |
| Maximum sweep peak, Auto Gain off | 1.28 | 1.25 | 0.03 lower |

Low/mid character preservation checks:

- 375 Hz medium-level harmonic density changed by about -0.016 dB.
- Transient attack/sustain density remained within the existing regression
  contract.
- The deterministic 18/19 kHz core-DSP difference-tone ratio fell from
  0.03728 to 0.01855.

These are offline measurements, not a substitute for listening or DAW-host
validation. Use the loudness-matched WAV files in `listening/` and
`real-listening/` for the subjective decision.
