# AQG Report — com.eonaudio.yinyeng

- Overall: **PASSED**
- Suite: `core`
- Revision: `82e152e0b08f`
- Dirty: `true`
- Tool: `aqg 0.1.0`

| Tier | Check | Severity | Status | Measurements |
|---|---|---|---|---|
| Q1 | `adapter.protocol` | required | **PASS** |  |
| Q1 | `adapter.run` | required | **PASS** |  |
| Q0 | `native.ctest` | required | **PASS** |  |
| Q1 | `dsp.digital_silence` | required | **PASS** | silence-yang=2.6151217e-10 |
| Q1 | `dsp.non_finite_containment` | required | **PASS** | nonfinite-both=true |
| Q1 | `dsp.output_safety` | required | **PASS** | both-loud=1.635314 |
| Q1 | `yinyeng.yin_odd_dominance` | required | **PASS** | yin-only-375hz=96.340972 |
| Q1 | `yinyeng.yang_even_dominance` | required | **PASS** | yang-only-375hz=605.13432 |
| Q1 | `yinyeng.harmonic_growth` | required | **PASS** | both-quiet=0.012832316; both-medium=0.047843799; both-loud=0.22016734 |
| Q1 | `yinyeng.harmonic_growth_bound` | required | **PASS** | both-loud=0.22016734 |
| Q1 | `yinyeng.transient_peak` | required | **PASS** | transient-both=1.0068812 |
| Q1 | `yinyeng.transient_protection` | required | **PASS** | transient-both=0.83883546 |
| Q1 | `yinyeng.low_bass_protection` | required | **PASS** | low-bass-80hz=0.13922058; presence-2000hz=0.40901481 |

## Evidence Boundary

This report covers only the checks listed above. Plugin validators, host loading, UI,
and listening are not implied unless their own Q4-Q6 checks appear as PASS.
