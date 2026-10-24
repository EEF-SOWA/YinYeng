# T7 Auto Gain measurement (v2)

- Renderer: `/tmp/yinyeng-16x-build/YinYengQualityRender`
- SHA256: `9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d`
- Product path: High (quality 2), 48000 Hz, 512-sample blocks
- Macros: YIN 0.7, YANG 0.9, Mix 1.0
- Formal T7: 60 Hz sustain, 100 ms RMS, t=2-12 s, threshold 0.3 dB

## Formal T7 60 Hz contract

| Input | AG | Range dB | Max deviation dB | Result |
|---|---:|---:|---:|---|
| hot (0.8) | on | 1.744e-06 | 1.642e-06 | PASS |
| hot (0.8) | off | 1.728e-06 | 1.635e-06 | reference |
| mid (0.3) | on | 1.329e-06 | 1.199e-06 | PASS |
| mid (0.3) | off | 1.324e-06 | 1.193e-06 | reference |

Dual-mono two-channel bus: PASS.

## Extended diagnostics (not a T7 pass claim)

| Stimulus | Correction median dB | Correction range dB | Max 500 ms change dB | Envelope excess dB | Note |
|---|---:|---:|---:|---:|---|
| 1 kHz 0.8 | -0.964179 | 0.000047 | 0.000021 | n/a | sustained midrange |
| 1 kHz 0.3 | -0.282750 | 0.002415 | 0.001735 | n/a | sustained midrange |
| pink noise | -0.270743 | 0.043682 | 0.027337 | -0.023249 | broadband |
| vocal static | -0.537905 | 0.134855 | 0.028213 | -0.031508 | slow thermal drift included |
| vocal phrase/pause | -0.471190 | 0.642535 | 0.345588 | n/a | resume change -0.193100 dB |
| drum bus | -0.035869 | 0.004962 | 0.001708 | +0.000208 | gain trajectory, not output envelope |

## 1 kHz level-step diagnostic

- Down-step correction change: 0.621162 dB.
- Up-step correction change: -0.038661 dB.
- Max 500 ms correction change: 0.828810 dB.
- Up-step 1% plateau: 0.700 s; 0.1% plateau: 1.900 s.

## Limits

The PASS is the formal 60 Hz numeric contract only. The extended cases are deterministic synthetic probes; they do not establish immunity on real vocal, music, or drum program material, nor do they replace a blind listening test. The dual-mono case is a two-channel bus with identical channels; a true one-channel host bus, DAW CPU, other buffer sizes, and host compatibility remain separate gates. Slow correction drift on the vocal fixture includes the intentional 7.3 s / 19.1 s thermal operating-point wander; it is reported as a trajectory, not as AGC pumping by itself.
