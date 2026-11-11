# YinYeng sound-quality review

Date: 2026-11-11
Renderer: `/private/tmp/claude-501/-Users-sungha-dev/3a024f16-9f9c-46a1-85ee-ac5ad3ba4909/scratchpad/render-baseline`
Configuration: 4d9f5bf, knee 0.02 fixed

## Evidence boundary

This pack uses deterministic synthetic mono fixtures plus selected stereo excerpts from the local Music folder. It proves repeatable offline behavior through the plug-in processor path; it does not prove DAW loading or subjective listening quality until a human auditions the files.

## Objective assessment

Normal and High have the worst measured high-frequency folded harmonic at -58.59 dB and -59.35 dB, while Eco reaches -58.69 dB under hot synthetic tones. The 60 Hz + 7 kHz IMD case peaks at -21.20 dB, but the deliberately severe 18/19 kHz pair reaches -39.95 dB. With Auto Gain disabled, the sweep reaches 0.98 peak, so output headroom remains a user-facing concern. These measurements do not establish that CTest or AQG passed. Consult their separate reports. RMS matching is not an integrated-loudness measurement; host behavior and listening preference remain unverified.

## Loudness-matched A/B pack

Each fixture contains one High-quality dry reference and three processed alternatives. Matching uses post-warm-up RMS; all four files then receive one shared peak-safety scale.

| Fixture | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---:|---:|---:|
| vocal | yin | -6.258 | 0.000000 |
| vocal | yang | -0.086 | 0.000000 |
| vocal | balanced | -5.497 | 0.000000 |
| kick | yin | -1.305 | 0.000000 |
| kick | yang | -0.249 | 0.000000 |
| kick | balanced | -1.173 | -0.000000 |
| snare | yin | -1.552 | 0.000000 |
| snare | yang | -0.133 | 0.000000 |
| snare | balanced | -1.332 | 0.000000 |
| drumbus | yin | -1.441 | 0.000000 |
| drumbus | yang | -0.286 | 0.000000 |
| drumbus | balanced | -1.300 | 0.000000 |

## Real-source stereo A/B pack

The source files were read without modification. Only bounded excerpts were decoded into the review pack; absolute source paths are intentionally omitted.

| Source label | Source file | Character | Match gain (dB) | Residual mismatch (dB) |
|---|---|---:|---:|---:|
| drums | 2 Drums.wav | yin | -2.535 | 0.000000 |
| drums | 2 Drums.wav | yang | -0.024 | 0.000000 |
| drums | 2 Drums.wav | balanced | -2.126 | -0.000000 |
| bass | 3 Bass.wav | yin | -2.540 | 0.000000 |
| bass | 3 Bass.wav | yang | -0.046 | 0.000000 |
| bass | 3 Bass.wav | balanced | -2.146 | 0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yin | -5.308 | -0.000000 |
| vocal-guide | Aoi Yume guide2.wav | yang | -0.147 | 0.000000 |
| vocal-guide | Aoi Yume guide2.wav | balanced | -4.953 | -0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | yin | -4.491 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | yang | -0.049 | 0.000000 |
| personal-mix | SERO_REBOUND_113 Db.wav | balanced | -3.836 | 0.000000 |

## Tone sweep summary

THD is the intended harmonic character here, so lower is not automatically better. Folded-harmonic level is an alias-risk estimate; more-negative values are cleaner.

| Character | Quality | Median THD (dB) | Worst HF folded harmonic (dB) |
|---|---:|---:|---:|
| yin | Eco | -33.25 | -58.69 |
| yin | Normal | -33.19 | -58.59 |
| yin | High | -33.23 | -59.35 |
| yang | Eco | -20.54 | -63.56 |
| yang | Normal | -19.43 | -85.59 |
| yang | High | -19.24 | -89.23 |
| balanced | Eco | -27.78 | -63.55 |
| balanced | Normal | -27.34 | -64.51 |
| balanced | High | -27.36 | -65.13 |

Across matched 6–14 kHz cases, High improves the median folded-harmonic estimate over Eco by 0.84 dB (positive means cleaner).

## IMD summary

The table reports the strongest measured case per character and quality. IMD is also partly intentional in a nonlinear colour processor; compare modes and levels rather than treating it as a transparent-device pass/fail.

| Character | Quality | Worst IMD (dB) |
|---|---:|---:|
| yin | Eco | -35.02 |
| yin | Normal | -34.68 |
| yin | High | -34.47 |
| yang | Eco | -22.26 |
| yang | Normal | -21.47 |
| yang | High | -21.20 |
| balanced | Eco | -31.86 |
| balanced | Normal | -30.78 |
| balanced | High | -30.36 |

## Files

- `listening/`: loudness-matched WAV pairs
- `tone-sweep.csv`: per-case THD and folded-harmonic measurements
- `imd.csv`: two-tone intermodulation measurements
- `listening-match.csv`: exact A/B gain and mismatch values
- `real-listening/`: stereo excerpts from selected Music-folder sources
- `real-listening-match.csv`: source hashes, excerpt bounds, and exact A/B matching
- `manifest.json`: SHA-256 inventory of deliverable files
