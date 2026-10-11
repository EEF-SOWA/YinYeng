# LSD oversampler validation — 2026-10-10

Scope: verify the v0.1.5 eon-platform pin (least-squares half-band taps, PR #6)
on the Yin&Yeng plugin, versus the pre-LSD Kaiser taps (eon-platform 181bc9b).

## Binaries under test

- Release build: `/tmp/yy-release` (out-of-tree; in-tree `&` path breaks the
  JUCE vst3_helper moduleinfo step — pre-existing constraint)
- VST3 binary SHA256: `162ed3e4fed842a57263951020f3c4b828a68618bde8b9cc3ad1a45a38e26723`
- AU binary SHA256: `d9c1187363349460713297cb27a1c2535730429c28416dac67ff3c8a65e0215b`
- eon-platform-src checkout: `4ed177bc923bff6c9cf01ecfa47d7c807ae82cb2` (= v0.1.5)
- Kaiser reference renderer: `/tmp/yy-kaiser/YinYengQualityRender` (eon-platform 181bc9b)

## Results

### ctest (debug, in-tree)

10/11 pass. Only failure: `YinYengVST3Manifest` — in-tree `&` path limitation,
unrelated to the tap change. CI (PR #6) passed both legs.

### pluginval / auval (release binaries)

- VST3, strictness 10: PASS
- AU, auval -v aufx Yy01 Eons (installed binary, hash above): PASS
- pluginval on AU: not usable — reports "No types found" for the v2 component
  even after real-directory install; auval is the authority gate here.

### Aliasing floor (quality_order harness, 2560-cycle integer window)

| rate | Eco | Normal | High | spread | verdict |
|------|-----|--------|------|--------|---------|
| 48k LSD | -71.42 | -74.19 | -78.33 | -6.91 | pass |
| 96k LSD | -74.62 | -78.11 | -85.56 | -10.95 | pass |
| 48k Kaiser | -71.42 | -74.19 | -78.35 | -6.92 | pass |
| 96k Kaiser | -74.58 | -78.06 | -85.43 | -10.85 | pass |

Read: the folded-alias metric is dominated by shaper-generated harmonics, so
Kaiser and LSD are within measurement noise at plugin level — no regression.
The kernel-level stopband gain (-65/-42/-31 dB vs -43.5/-25.8/-19.6) is real
margin below the nonlinearity floor, verified at eon-platform unit level.

### A/B listening material

`evidence/ab/`: 14 level-matched renders (vocal/kick/drumbus x Eco/High x
{lsd,kaiser}, plus 19 kHz sine at High). Deterministic renderer, identical
settings — level match is structural. Human listening verdict: pending.

### REAPER PDC probe (real host, v0.1.5 VST3)

`reaper/Scripts/EON/yinyeng_pdc.lua`, isolated profile, vstpath limited to
the installed v0.1.5 bundle. REAPER reports TrackFX 'pdc' = **51 samples at
all three quality tiers** (Eco/Normal/High). Matches the design: the plugin
reports maximumLatency and delay-compensates lower tiers internally, so tier
switching never changes host PDC. An earlier pre-LSD install reported 65.

Note: first probe run (pdc=65) accidentally hit the previously installed
build — `ln -sfn` onto an existing bundle dir nests the link inside it.
Replaced the install with the real v0.1.5 bundle (hash-verified) and reran.

## Not covered

- Ableton Live 12 host load (Suite installed; manual gate)
- Listening verdict (files staged in evidence/ab/)

## AQG core suite benchmark (release build, 2026-10-10)

`aqg run --suite core` against /tmp/yy-release → `aqg-report/`: **11/12 PASS**.

| check | v0.1.5 (LSD) | 181bc9b (Kaiser) | 2026-09-08 baseline |
|-------|--------------|------------------|---------------------|
| low-bass-80hz residual | 0.10820 | 0.10808 | 0.14010 |
| presence-2000hz residual | 0.15710 | 0.15710 | 0.37060 |
| low_bass_protection ratio (<0.65) | 0.689 FAIL | 0.688 FAIL | 0.378 PASS |
| all other 11 checks | PASS | — | PASS |

Read: the failure is identical on the Kaiser build, so the oversampler/LSD
swap is not the cause. Since Sep 8 the presence-band residual fell 0.371 →
0.157 while the 80 Hz residual barely moved; the spec's 0.65 ratio no longer
matches the current distortion profile (Sep 29-30 drive-law/density work).
Action needed is a spec-vs-design decision, not an oversampler fix.

## Even/odd harmonic split (1 kHz, q=High, blend 0.35, 2026-10-10)

Rerun of the 2026-09-29 yy_even_null harness on the v0.1.5 renderer;
`evidence/yin-sweep-v015.txt`, `evidence/yang-sweep-v015.txt`.

- YIN (odd path): H3 saturates at -9.6..-9.9 dB above +6 dB input; even
  content stays at the render floor (-104 to -300 dB). Odd purity > 90 dB.
- YANG (even path): H2 peaks -18.7 dB at +6 dB then declines; even total
  peaks -15.7 dB at +9 dB; odd H3 stays ~-33/-35 dB. H2 phase fixed at
  ~353 deg — saturation mechanism, no antiphase null, same as 09-29.
- Both sweeps reproduce the 09-29 measurements within ~0.1 dB: the
  even/odd split is unchanged by the eon::Oversampler + LSD tap swap.
