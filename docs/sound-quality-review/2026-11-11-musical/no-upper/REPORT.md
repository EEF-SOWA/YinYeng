# YinYeng sound-quality review

Date: 2026-11-12
Renderer: `/private/tmp/claude-501/-Users-sungha-dev/3a024f16-9f9c-46a1-85ee-ac5ad3ba4909/scratchpad/render-noupper`
Configuration: f95302d-equivalent YANG (no rectifier term)

## Evidence boundary

This pack uses deterministic synthetic mono fixtures plus selected stereo excerpts from the local Music folder. It proves repeatable offline behavior through the plug-in processor path; it does not prove DAW loading or subjective listening quality until a human auditions the files.

## Objective assessment

Normal and High have the worst measured high-frequency folded harmonic at -58.59 dB and -59.35 dB, while Eco reaches -58.69 dB under hot synthetic tones. The 60 Hz + 7 kHz IMD case peaks at -20.18 dB, but the deliberately severe 18/19 kHz pair reaches -41.61 dB. With Auto Gain disabled, the sweep reaches 0.98 peak, so output headroom remains a user-facing concern. These measurements do not establish that CTest or AQG passed. Consult their separate reports. RMS matching is not an integrated-loudness measurement; host behavior and listening preference remain unverified.

## Loudness-matched A/B pack

Each fixture contains one High-quality dry reference and three processed alternatives. Matching uses post-warm-up RMS; all four files then receive one shared peak-safety scale.

| Fixture | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---:|---:|---:|
| vocal | yin | -6.258 | 0.000000 |
| vocal | yang | -0.112 | 0.000000 |
| vocal | balanced | -5.496 | 0.000000 |
| kick | yin | -1.305 | 0.000000 |
| kick | yang | -0.288 | 0.000000 |
| kick | balanced | -1.182 | 0.000000 |
| snare | yin | -1.552 | 0.000000 |
| snare | yang | -0.135 | 0.000000 |
| snare | balanced | -1.330 | 0.000000 |
| drumbus | yin | -1.441 | 0.000000 |
| drumbus | yang | -0.292 | 0.000000 |
| drumbus | balanced | -1.297 | 0.000000 |

## Real-source stereo A/B pack

The source files were read without modification. Only bounded excerpts were decoded into the review pack; absolute source paths are intentionally omitted.

| Source label | Source file | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---|---:|---:|---:|
| drums | 2 Drums.wav | yin | -2.535 | 0.000000 |
| drums | 2 Drums.wav | yang | -0.020 | 0.000000 |
| drums | 2 Drums.wav | balanced | -2.125 | -0.000000 |
| bass | 3 Bass.wav | yin | -2.540 | 0.000000 |
| bass | 3 Bass.wav | yang | -0.034 | -0.000000 |
| bass | 3 Bass.wav | balanced | -2.142 | -0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yin | -5.308 | -0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yang | -0.222 | 0.000000 |
| vocal-guide | Aoi Yume guide2.wav | balanced | -4.955 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | yin | -4.491 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | yang | -0.047 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | balanced | -3.835 | 0.000000 |

## Tone sweep summary

THD is the intended harmonic character here, so lower is not automatically better. Folded-harmonic level is an alias-risk estimate; more-negative values are cleaner.

| Character | Quality | Median THD (dB) | Worst HF folded harmonic (dB) |
|---|---:|---:|---:|
| yin | Eco | -33.25 | -58.69 |
| yin | Normal | -33.19 | -58.59 |
| yin | High | -33.23 | -59.35 |
| yang | Eco | -19.51 | -63.42 |
| yang | Normal | -18.21 | -84.69 |
| yang | High | -17.96 | -88.45 |
| balanced | Eco | -27.37 | -63.50 |
| balanced | Normal | -26.71 | -64.51 |
| balanced | High | -26.67 | -65.13 |

Across matched 6–14 kHz cases, High improves the median folded-harmonic estimate over Eco by 0.84 dB (positive means cleaner).

## IMD summary

The table reports the strongest measured case per character and quality. IMD is also partly intentional in a nonlinear colour processor; compare modes and levels rather than treating it as a transparent-device pass/fail.

| Character | Quality | Worst IMD (dB) |
|---|---:|---:|
| yin | Eco | -35.02 |
| yin | Normal | -34.68 |
| yin | High | -34.47 |
| yang | Eco | -21.22 |
| yang | Normal | -20.44 |
| yang | High | -20.18 |
| balanced | Eco | -31.55 |
| balanced | Normal | -30.46 |
| balanced | High | -30.04 |

## Files

- `listening/`: loudness-matched WAV pairs
- `tone-sweep.csv`: per-case THD and folded-harmonic measurements
- `imd.csv`: two-tone intermodulation measurements
- `listening-match.csv`: exact A/B gain and mismatch values
- `real-listening/`: stereo excerpts from selected Music-folder sources
- `real-listening-match.csv`: source hashes, excerpt bounds, and exact A/B matching
- `manifest.json`: SHA-256 inventory of deliverable files
