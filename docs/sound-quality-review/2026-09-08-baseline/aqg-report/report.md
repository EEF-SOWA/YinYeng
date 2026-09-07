# AQG Report — com.eonaudio.yinyeng

- Overall: **FAILED**
- Suite: `core`
- Revision: `d3e598b2e3b1`
- Dirty: `true`
- Tool: `aqg 0.1.0`

| Tier | Check | Severity | Status | Measurements |
|---|---|---|---|---|
| Q1 | `adapter.protocol` | required | **PASS** |  |
| Q1 | `adapter.run` | required | **PASS** |  |
| Q0 | `native.ctest` | required | **FAIL** | command exited 8 |
| Q1 | `dsp.digital_silence` | required | **PASS** | silence-yang=4.8902771e-11 |
| Q1 | `dsp.non_finite_containment` | required | **PASS** | nonfinite-both=true |
| Q1 | `dsp.output_safety` | required | **PASS** | both-loud=1.206141 |
| Q1 | `yinyeng.yin_odd_dominance` | required | **PASS** | yin-only-375hz=96.340972 |
| Q1 | `yinyeng.yang_even_dominance` | required | **PASS** | yang-only-375hz=330.06528 |
| Q1 | `yinyeng.harmonic_growth` | required | **PASS** | both-quiet=0.0031091418; both-medium=0.025054977; both-loud=0.072275133 |
| Q1 | `yinyeng.harmonic_growth_bound` | required | **PASS** | both-loud=0.072275133 |
| Q1 | `yinyeng.transient_peak` | required | **PASS** | transient-both=1.0097742 |
| Q1 | `yinyeng.transient_protection` | required | **PASS** | transient-both=0.842615 |
| Q1 | `yinyeng.low_bass_protection` | required | **PASS** | low-bass-80hz=0.14009975; presence-2000hz=0.37059744 |

## Evidence Boundary

This report covers only the checks listed above. Plugin validators, host loading, UI,
and listening are not implied unless their own Q4-Q6 checks appear as PASS.
