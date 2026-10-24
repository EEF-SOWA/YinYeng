# T7 Auto Gain measurement

- Renderer: `/tmp/yinyeng-16x-build/YinYengQualityRender`
- SHA256: `9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d`
- Product path: High (quality 2), 48000 Hz, 512-sample blocks, 60 Hz
- Macros: YIN 0.7, YANG 0.9, Mix 1.0
- Primary envelope: 100 ms non-overlapping RMS over t=2.0-12.0 s

| Input peak | AG | 10 s envelope range | Max deviation from median | Result |
|---:|---|---:|---:|---|
| 0.8 | on | 1.744e-06 dB | 1.642e-06 dB | PASS |
| 0.8 | off | 1.728e-06 dB | 1.635e-06 dB | reference |
| 0.3 | on | 1.329e-06 dB | 1.199e-06 dB | PASS |
| 0.3 | off | 1.324e-06 dB | 1.193e-06 dB | reference |

| Dual-mono path | AG | 10 s envelope range | Max deviation from median | Result |
|---|---|---:|---:|---|
| left | on | 1.761e-06 dB | 1.663e-06 dB | PASS |
| left | off | 1.763e-06 dB | 1.658e-06 dB | reference |
| right | on | 1.640e-06 dB | 1.528e-06 dB | PASS |
| right | off | 1.633e-06 dB | 1.522e-06 dB | reference |
| linked | on | 1.700e-06 dB | 1.595e-06 dB | PASS |
| linked | off | 1.695e-06 dB | 1.590e-06 dB | reference |

- Step correction change: down -0.000004523 dB; up -0.034837 dB. The down step does not materially stimulate Auto Gain.
- The 0.3 dB pumping band is 8.6x wider than the entire up-step correction change. Its 50 ms band entry at 0.050 s is not a settling time.
- Transition-relative plateau at 50 ms (three 60 Hz cycles): 1% in 0.15 s, 0.1% in 0.20 s. The 10 ms cross-check is 0.16 s and 0.23 s; 10 ms is not an integer 60 Hz period.
- The step fixture changes amplitude only at zero crossings; no sample discontinuity is inserted.

Limits: this PASS covers the numeric 60 Hz envelope contract only. Steady Auto Gain correction is -0.082541 dB at peak 0.8 and -0.052067 dB at peak 0.3, so it does not establish broadband, vocal-pause, or program-material pumping immunity. This is an offline deterministic render, not a listening test or DAW host measurement. The dual-mono fixture exercises a two-channel bus with identical channels; a true one-channel host bus remains untested.
