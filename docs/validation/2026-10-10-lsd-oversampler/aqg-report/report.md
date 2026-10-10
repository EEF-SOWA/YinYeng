# AQG Report — com.eonaudio.yinyeng

- Overall: **FAILED**
- Suite: `core`
- Revision: `8755dd9997c9`
- Dirty: `true`
- Tool: `aqg 0.1.0`

| Tier | Check | Severity | Status | Measurements |
|---|---|---|---|---|
| Q1 | `adapter.protocol` | required | **PASS** |  |
| Q1 | `adapter.run` | required | **PASS** |  |
| Q0 | `native.ctest` | required | **PASS** |  |
| Q1 | `dsp.digital_silence` | required | **PASS** | silence-yang=0 |
| Q1 | `dsp.non_finite_containment` | required | **PASS** | nonfinite-both=true |
| Q1 | `dsp.output_safety` | required | **PASS** | both-loud=0.97494614 |
| Q1 | `yinyeng.yin_odd_dominance` | required | **PASS** | yin-only-375hz=77.289858 |
| Q1 | `yinyeng.yang_even_dominance` | required | **PASS** | yang-only-375hz=437.00546 |
| Q1 | `yinyeng.harmonic_growth` | required | **PASS** | both-quiet=0.001826208; both-medium=0.012489433; both-loud=0.057366734 |
| Q1 | `yinyeng.harmonic_growth_bound` | required | **PASS** | both-loud=0.057366734 |
| Q1 | `yinyeng.transient_peak` | required | **PASS** | transient-both=0.97913947 |
| Q1 | `yinyeng.transient_protection` | required | **PASS** | transient-both=0.86270364 |
| Q1 | `yinyeng.low_bass_protection` | required | **FAIL** | low-bass-80hz=0.10819707; presence-2000hz=0.15710253 |

## Evidence Boundary

This report covers only the checks listed above. Plugin validators, host loading, UI,
and listening are not implied unless their own Q4-Q6 checks appear as PASS.
