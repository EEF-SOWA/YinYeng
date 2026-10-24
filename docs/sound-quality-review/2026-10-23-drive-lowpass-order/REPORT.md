# 4th-order drive pre-filter — 18/19 kHz IMD vs air

Date: 2026-10-23

## Change

The nonlinear drive pre-filter changed from a single second-order Butterworth
biquad (12 dB/oct) to two cascaded biquads with the fourth-order Butterworth
pole Qs, 0.5411961 and 1.3065630 (24 dB/oct). The adaptive cutoff law is
unchanged except for its ceiling, which moved from 18 kHz to 16 kHz.

No public parameter ID, preset index, allocation, lock, latency, or
oversampling contract changed. The filter still runs per-sample with state
preallocated in `prepare()`.

## Why

The previous ceiling was chosen for a 12 dB/oct section: pushing the cutoff
down far enough to suppress 18/19 kHz intermodulation would also have removed
audible 10-15 kHz air. A 24 dB/oct slope decouples those two: it can be set
lower without eating the passband, because the extra rejection comes from the
slope rather than from a lower corner.

## Objective evidence

Measured on `YinYengDSPTests` with the same tone and two-tone harness the
existing gates use (YANG=1, mix=1, autoGain off).

18/19 kHz two-tone at 384 kHz, 1 kHz difference-tone ratio (gate < 0.025):

| Drive filter | Ceiling | Difference tone |
|---|---|---|
| 2nd order (previous) | 18 kHz | 0.01411 |
| 4th order | 18 kHz | 0.01305 |
| 4th order | 17 kHz | 0.00920 |
| **4th order (shipped)** | **16 kHz** | **0.00606** |
| 4th order | 15 kHz | 0.00377 |

Residual RMS at 96 kHz for single tones in the air band (higher = more
generated high-frequency content retained):

| Drive filter | 12 kHz | 14 kHz | 15 kHz |
|---|---|---|---|
| 2nd order @ 18 kHz (previous) | 0.02042 | 0.02001 | 0.01881 |
| 4th order @ 18 kHz | 0.02213 | 0.02249 | 0.02134 |
| 4th order @ 17 kHz | 0.02067 | 0.02134 | 0.01961 |
| **4th order @ 16 kHz (shipped)** | **0.02008** | **0.01961** | **0.01720** |
| 4th order @ 15 kHz | 0.02017 | 0.01720 | 0.01424 |

Shipped point versus the previous filter: difference tone -7.34 dB
(0.01411 -> 0.00606), while 12/14/15 kHz air stays within -0.15 dB
(0.02042 -> 0.02008, 0.02001 -> 0.01961, 0.01881 -> 0.01720). 17 kHz was
rejected as the final point because 15 kHz air drops 2.3 dB for a smaller
IMD gain.

The existing host-rate air gate (`testHighSampleRateDrivePreservesAir`,
requires the 96 kHz residual to exceed the 48 kHz residual by 1.10x) still
passes: 0.00855 / 0.000176 = **48.6x** at the 18 kHz tone.

## Build and test

- Build path: `/tmp/yinyeng-gate`, Release, configured from `/tmp/yinyeng-src`
  (symlink to the checkout) because the checkout path contains `&`, which
  breaks the JUCE VST3 manifest post-build step. This is the workaround
  documented in README.
- CTest: **11/11 passed**, including `YinYengDSPTests`,
  `YinYengPresetRenderTests`, `YinYengPluginTests`,
  `YinYengEditorContractTests`, `YinYengUIShot`, and
  `YinYengVST3Manifest`.
- Re-verified after removing all temporary diagnostic prints.

## Plugin validation

Run against the same `/tmp/yinyeng-gate` Release artefacts:

- `pluginval` 1.0.4, strictness 10, `--validate-in-process --skip-gui-tests`
  on the VST3 bundle: **SUCCESS** (exit 0).
- `auval` 1.10.0 on the AU component: **AU VALIDATION SUCCEEDED** (exit 0,
  35 PASS lines). Because `auval` only sees components installed under
  `~/Library/Audio/Plug-Ins/Components`, the gate bundle was copied there for
  the run and the previously installed component was restored afterwards; the
  installed binary SHA-256 was verified unchanged
  (`be2211a0f67b080d5fed9e06d8a667babd27ca2fd2a20a599a72ed26b33dd8ce`).
  The installed build is a different, older build (manufacturer `Eons`), not
  this change.
- `aqg run --suite core` on the same build directory: **PASSED**, covering
  `native.ctest`, digital silence, non-finite containment, output safety,
  YIN odd dominance, YANG even dominance, harmonic growth and its bound,
  transient peak/protection, and low-bass protection.

## Not covered

No DAW load, CPU/dropout soak, or blind listening run was performed for this
change. The numbers above are deterministic offline measurements, not a
listening verdict.
