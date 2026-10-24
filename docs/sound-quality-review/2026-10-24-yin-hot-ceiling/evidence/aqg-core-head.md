# AQG Report — com.eeflabs.yinyeng

- Overall: **PASSED**
- Suite: `core`
- Revision: `3f7a96132098`
- Dirty: `true`
- Tool: `aqg 0.1.0`

| Tier | Check | Severity | Status | Measurements |
|---|---|---|---|---|
| Q1 | `adapter.protocol` | required | **PASS** |  |
| Q1 | `adapter.run` | required | **PASS** |  |
| Q0 | `native.ctest` | required | **PASS** |  |
| Q1 | `dsp.digital_silence` | required | **PASS** | silence-yang=0 |
| Q1 | `dsp.non_finite_containment` | required | **PASS** | nonfinite-both=true |
| Q1 | `dsp.output_safety` | required | **PASS** | both-loud=0.9749735 |
| Q1 | `yinyeng.yin_odd_dominance` | required | **PASS** | yin-only-375hz=78.378513 |
| Q1 | `yinyeng.yang_even_dominance` | required | **PASS** | yang-only-375hz=437.11208 |
| Q1 | `yinyeng.harmonic_growth` | required | **PASS** | both-quiet=0.0018123662; both-medium=0.012477436; both-loud=0.057079378 |
| Q1 | `yinyeng.harmonic_growth_bound` | required | **PASS** | both-loud=0.057079378 |
| Q1 | `yinyeng.transient_peak` | required | **PASS** | transient-both=0.97919702 |
| Q1 | `yinyeng.transient_protection` | required | **PASS** | transient-both=0.86217705 |
| Q1 | `yinyeng.low_bass_protection` | required | **PASS** | low-bass-80hz=0.10827154 |

## Evidence Boundary

This report covers only the checks listed above. Plugin validators, host loading, UI,
and listening are not implied unless their own Q4-Q6 checks appear as PASS.
