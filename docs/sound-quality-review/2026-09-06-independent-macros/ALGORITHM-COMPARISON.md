# Independent macro DSP comparison

This pass separates the nonlinear drive feeding the Yin and Yang paths and
replaces the self-cancelling Yang polynomial with same-sign even powers.

## Control behaviour

| Measurement | Previous tuned DSP | Independent-macro DSP |
|---|---:|---:|
| YANG movement changing YIN's H3 balance | 10.35 dB | 0.03 dB |
| YIN movement changing YANG's H2 balance | 6.31 dB | 1.37 dB |
| Own-harmonic response from 10% to 100% | YANG could dip | Monotonic for Yin and Yang at 0.1, 0.4, and 0.8 input amplitude |

The remaining 1.37 dB movement is measured at the summed output and includes
fundamental-level interaction; it is below the 3 dB independence limit.

## Objective audio comparison

| Measurement | Previous tuned DSP | Independent-macro DSP |
|---|---:|---:|
| Worst Normal high-frequency folded harmonic | -71.18 dB | -85.46 dB |
| Worst High high-frequency folded harmonic | -88.25 dB | -96.35 dB |
| Maximum sweep peak, Auto Gain off | 1.25 | 1.22 |
| YANG median THD | -35.22 dB | -30.80 dB |
| Balanced median THD | -35.40 dB | -38.29 dB |
| YANG worst two-tone IMD, High | -39.85 dB | -31.68 dB |
| Balanced worst two-tone IMD, High | -31.03 dB | -34.70 dB |

The stronger Yang THD is intentional even-harmonic character, not aliasing:
its High-mode folded-harmonic result improved to -96.58 dB. The balanced mode
became cleaner in both median THD and worst-case IMD. Human audition should
decide whether the clearer Yang colour is the desired product voice.

## Verification

- Native CTest: 9/9 passed.
- Sound-review Python tests: 11/11 passed.
- Audio Quality Gate tool tests: 12/12 passed.
- AQG core suite: passed.
- Real-source loudness-matched A/B renders: personal mix, vocal guide, drum
  loop, and vocal loop included.

This evidence covers offline processor-path behaviour. It does not substitute
for DAW loading, automation testing, or a monitored listening decision.
