# YinYeng sound-quality review

Date: 2026-09-06
Renderer: `/private/tmp/yinyeng-sound-build.YFm7iK/YinYengQualityRender`
Configuration: Release arm64, WDF enabled, plug-in processor path; independent Yin/Yang drive and monotonic even harmonics

## Evidence boundary

This pack uses deterministic synthetic mono fixtures plus selected stereo excerpts from the local Music folder. It proves repeatable offline behavior through the plug-in processor path; it does not prove DAW loading or subjective listening quality until a human auditions the files.

## Objective assessment

Engineering inference: the algorithm is at a strong pre-release/beta level, not yet a fully demonstrated commercial release. Normal and High keep the worst measured high-frequency folded harmonic at -85.46 dB and -96.35 dB, while Eco reaches -53.45 dB under hot synthetic tones. The 60 Hz + 7 kHz IMD case peaks at -31.88 dB, but the deliberately severe 18/19 kHz pair reaches -29.47 dB. With Auto Gain disabled, the sweep reaches 1.22 peak, so output headroom remains a user-facing concern. The deterministic gates pass and stereo real-source renders are included, but a release-grade claim still needs human audition and DAW/host evidence.

## Loudness-matched A/B pack

Each fixture contains one High-quality dry reference and three processed alternatives. Matching uses post-warm-up RMS; all four files then receive one shared peak-safety scale.

| Fixture | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---:|---:|---:|
| vocal | yin | -0.438 | 0.000000 |
| vocal | yang | -0.002 | 0.000000 |
| vocal | balanced | -0.323 | -0.000000 |
| kick | yin | -0.010 | 0.000000 |
| kick | yang | -0.002 | 0.000000 |
| kick | balanced | -0.008 | 0.000000 |
| snare | yin | -0.019 | 0.000000 |
| snare | yang | -0.002 | 0.000000 |
| snare | balanced | -0.015 | 0.000000 |
| drumbus | yin | -0.008 | 0.000000 |
| drumbus | yang | -0.002 | 0.000000 |
| drumbus | balanced | -0.007 | 0.000000 |

## Real-source stereo A/B pack

The source files were read without modification. Only bounded excerpts were decoded into the review pack; absolute source paths are intentionally omitted.

| Source label | Source file | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---|---:|---:|---:|
| personal-mix | SERO_REBOUND_113 Db.wav | yin | -0.041 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | yang | 0.002 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | balanced | -0.029 | 0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yin | -1.016 | -0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yang | -0.019 | -0.000000 |
| vocal-guide | Aoi Yume guide2.wav | balanced | -0.786 | 0.000000 |
| drum-loop | Vintage Soul Break.caf | yin | -0.026 | 0.000000 |
| drum-loop | Vintage Soul Break.caf | yang | -0.001 | 0.000000 |
| drum-loop | Vintage Soul Break.caf | balanced | -0.020 | 0.000000 |
| vocal-loop | Feeling The Flow Vocal 01.caf | yin | -0.131 | 0.000000 |
| vocal-loop | Feeling The Flow Vocal 01.caf | yang | -0.030 | 0.000000 |
| vocal-loop | Feeling The Flow Vocal 01.caf | balanced | -0.108 | 0.000000 |

## Tone sweep summary

THD is the intended harmonic character here, so lower is not automatically better. Folded-harmonic level is an alias-risk estimate; more-negative values are cleaner.

| Character | Quality | Median THD (dB) | Worst HF folded harmonic (dB) |
|---|---:|---:|---:|
| yin | Eco | -46.93 | -53.45 |
| yin | Normal | -46.88 | -95.19 |
| yin | High | -46.85 | -96.35 |
| yang | Eco | -30.83 | -68.14 |
| yang | Normal | -30.80 | -85.46 |
| yang | High | -30.78 | -96.58 |
| balanced | Eco | -38.22 | -64.13 |
| balanced | Normal | -38.29 | -98.01 |
| balanced | High | -38.30 | -99.08 |

Across matched 6–14 kHz cases, High improves the median folded-harmonic estimate over Eco by 3.42 dB (positive means cleaner).

## IMD summary

The table reports the strongest measured case per character and quality. IMD is also partly intentional in a nonlinear colour processor; compare modes and levels rather than treating it as a transparent-device pass/fail.

| Character | Quality | Worst IMD (dB) |
|---|---:|---:|
| yin | Eco | -29.47 |
| yin | Normal | -30.21 |
| yin | High | -30.33 |
| yang | Eco | -30.68 |
| yang | Normal | -31.50 |
| yang | High | -31.68 |
| balanced | Eco | -34.51 |
| balanced | Normal | -34.66 |
| balanced | High | -34.70 |

## Files

- `listening/`: loudness-matched WAV pairs
- `tone-sweep.csv`: per-case THD and folded-harmonic measurements
- `imd.csv`: two-tone intermodulation measurements
- `listening-match.csv`: exact A/B gain and mismatch values
- `real-listening/`: stereo excerpts from selected Music-folder sources
- `real-listening-match.csv`: source hashes, excerpt bounds, and exact A/B matching
- `manifest.json`: SHA-256 inventory of deliverable files
- `AQG-report.md`: canonical core quality-gate summary
