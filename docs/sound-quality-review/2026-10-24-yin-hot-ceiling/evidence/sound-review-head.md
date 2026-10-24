# YinYeng sound-quality review

Date: 2026-10-24
Renderer: `/private/tmp/q-gate/YinYengQualityRender`
Configuration: Release, Ninja, WDF ON, drive ADAA2 off, Apple M1 Ultra (macOS 15.7.9)

## Evidence boundary

This pack uses deterministic synthetic mono fixtures plus selected stereo excerpts from the local Music folder. It proves repeatable offline behavior through the plug-in processor path; it does not prove DAW loading or subjective listening quality until a human auditions the files.

## Objective assessment

Normal and High have the worst measured high-frequency folded harmonic at -56.49 dB and -59.78 dB, while Eco reaches -56.50 dB under hot synthetic tones. The 60 Hz + 7 kHz IMD case peaks at -37.42 dB, but the deliberately severe 18/19 kHz pair reaches -62.42 dB. With Auto Gain disabled, the sweep reaches 0.98 peak, so output headroom remains a user-facing concern. These measurements do not establish that CTest or AQG passed. Consult their separate reports. RMS matching is not an integrated-loudness measurement; host behavior and listening preference remain unverified.

## Loudness-matched A/B pack

Each fixture contains one High-quality dry reference and three processed alternatives. Matching uses post-warm-up RMS; all four files then receive one shared peak-safety scale.

| Fixture | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---:|---:|---:|
| vocal | yin | -0.815 | -0.000000 |
| vocal | yang | -0.001 | 0.000000 |
| vocal | balanced | -0.675 | 0.000000 |
| kick | yin | -0.118 | 0.000000 |
| kick | yang | -0.001 | 0.000000 |
| kick | balanced | -0.098 | 0.000000 |
| snare | yin | -0.122 | 0.000000 |
| snare | yang | -0.001 | 0.000000 |
| snare | balanced | -0.101 | 0.000000 |
| drumbus | yin | -0.132 | 0.000000 |
| drumbus | yang | -0.001 | 0.000000 |
| drumbus | balanced | -0.109 | 0.000000 |

## Tone sweep summary

THD is the intended harmonic character here, so lower is not automatically better. Folded-harmonic level is an alias-risk estimate; more-negative values are cleaner.

| Character | Quality | Median THD (dB) | Worst HF folded harmonic (dB) |
|---|---:|---:|---:|
| yin | Eco | -50.74 | -56.50 |
| yin | Normal | -50.70 | -56.49 |
| yin | High | -50.71 | -59.78 |
| yang | Eco | -34.23 | -89.90 |
| yang | Normal | -34.23 | -89.77 |
| yang | High | -34.09 | -92.44 |
| balanced | Eco | -43.22 | -62.03 |
| balanced | Normal | -43.23 | -62.02 |
| balanced | High | -43.13 | -65.44 |

Across matched 6–14 kHz cases, High improves the median folded-harmonic estimate over Eco by 3.40 dB (positive means cleaner).

## IMD summary

The table reports the strongest measured case per character and quality. IMD is also partly intentional in a nonlinear colour processor; compare modes and levels rather than treating it as a transparent-device pass/fail.

| Character | Quality | Worst IMD (dB) |
|---|---:|---:|
| yin | Eco | -37.52 |
| yin | Normal | -37.52 |
| yin | High | -37.42 |
| yang | Eco | -40.82 |
| yang | Normal | -40.82 |
| yang | High | -40.08 |
| balanced | Eco | -38.62 |
| balanced | Normal | -38.62 |
| balanced | High | -38.41 |

## Files

- `listening/`: loudness-matched WAV pairs
- `tone-sweep.csv`: per-case THD and folded-harmonic measurements
- `imd.csv`: two-tone intermodulation measurements
- `listening-match.csv`: exact A/B gain and mismatch values
- `real-listening/`: stereo excerpts from selected Music-folder sources
- `real-listening-match.csv`: source hashes, excerpt bounds, and exact A/B matching
- `manifest.json`: SHA-256 inventory of deliverable files
- `AQG-report.md`: canonical core quality-gate summary
