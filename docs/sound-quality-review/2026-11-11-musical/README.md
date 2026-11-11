# 2026-11-11 YANG upper series: listening packs

Three builds of the same YANG change, rendered by `quality/sound_review.py` from the same four excerpts.
Each pack's `real-listening/<source>/` holds `A-dry.wav` and loudness-matched `B-yin`, `B-yang` and
`B-balanced` renders. The YANG differences are in `B-yang` (macro 0.8) and `B-balanced`. WAVs are
gitignored, so re-render them with the command below.

| Pack | Build | YANG even residual |
|---|---|---|
| `no-upper/` | `d02ef5d` with `kEvenPoly 1.0`, `kEvenUpper 0` | the polynomial only, as at `f95302d` |
| `before/` | `4d9f5bf` | polynomial + soft rectifier, fixed knee 0.02 |
| `after-knee/` | `d02ef5d` | knee crossfades from 0.08 to 0.02 between -33 and -21 dBFS program envelope |

Sources (10 s excerpts): drums and bass stems from the SERO Rebound project (60 s), the Aoi Yume vocal
guide (30 s), and the SERO Rebound mix (60 s).

## Measured, not listened

- 220 Hz, macro 1, -18 dBFS: H14/H16 go from almost none (`no-upper`) to -74/-77 dBc (`before`) and
  -76/-79 dBc (`after-knee`).
- 220 Hz, macro 0.5, -36 dBFS: H2 is -53 dBc for `no-upper` and `after-knee`, and -45 dBc for `before`.
- 2.2 kHz YANG tone, macro 1, Normal. The 8.8-17.6 kHz harmonics (H4-H8) re H1 are as follows.

  | Input | `no-upper` | `before` | `after-knee` |
  |---|---|---|---|
  | -18 dBFS | -62.8 dB | -46.1 dB | -46.1 dB |
  | -6 dBFS | -30.4 dB | -29.2 dB | -29.2 dB |

  Mid-level high notes gain 16 dB of air and fizz. Folded energy is unchanged in Eco and Normal.
- CPU on a 20 s High render: unchanged on steady tones outside the crossfade, +17% on a tone held
  inside it, and +6% on the drumbus fixture.

The -33/-21 dBFS crossfade points were set on a steady sine's envelope. Where the knee lands on drums
and vocals is not measured; these packs are where it shows.

## What to listen for

1. `no-upper` vs `before`, `B-yang`: is the added upper series a richer or a harsher sound, especially
   on the vocal and the drum cymbals? This decides whether the rectifier weight should follow the bass
   share of the input.
2. `before` vs `after-knee`, `B-yang`: do quiet passages and decays sound cleaner with the program knee?

## Re-render

```bash
uv run --no-project python quality/sound_review.py --renderer build-claude/YinYengQualityRender \
  --output-dir <pack> --real-source "drums|60|10|<2 Drums.wav>" --real-source "bass|60|10|<3 Bass.wav>" \
  --real-source "vocal-guide|30|10|<Aoi Yume guide2.wav>" --real-source "personal-mix|60|10|<SERO_REBOUND_113 Db.wav>"
```
