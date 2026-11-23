# DSP upgrade baseline (2026-11-23)

Frozen reference for the DSP upgrade: renders and harmonic measurements from the renderer built before any upgrade change.

- Frozen binary: `build-baseline-2026-11-23/YinYengQualityRender-baseline` (copy of `build-claude/YinYengQualityRender`, gitignored).
- WAVs and `SHA256SUMS.txt`: `build-baseline-2026-11-23/wav/` (gitignored, regenerable with the command below).
- `summary.csv`: baseline metrics (rms, peak, H1 dBFS, H2..H9 dBc, render ms = median of 3).
- `cases.json`: the 63 cases (`id`, `quality`, `kind`, `freq`, renderer `args`).
- `harm.py`: renders cases and measures them. `compare.py`: candidate vs baseline.

All renders: 48 kHz, mono, block pattern 512, 96000 samples (twotone 16384). Quality 0/1/2 = Eco/Normal/High, case id suffix `-eco`/`-normal`/`-high`.

## Run

Python is run with uv (system python3 is 3.9). From this directory:

    uv run --with numpy --with soundfile python compare.py /path/to/YinYengQualityRender
    uv run --with numpy --with soundfile python compare.py /path/to/YinYengQualityRender -v   # every harmonic

Options: `--repeats N` (timing median, default 3), `--baseline-bin BIN` (re-render the baseline with a binary, e.g. to re-time on the same load, instead of reading `summary.csv`). Exit code 1 when a case is flagged.

Re-record the baseline (only when intentionally re-freezing):

    uv run --with numpy --with soundfile python harm.py ../../../build-baseline-2026-11-23/YinYengQualityRender-baseline ../../../build-baseline-2026-11-23/wav summary.csv

## Metrics

Harmonics are measured by DFT at k*f over the last 1 s (whole cycles for integer f), H1 in dBFS, H2..H9 in dBc. Harmonics above Nyquist fold back (10 kHz: H3 lands at 18 kHz, 15 kHz: H2 at 18 kHz, H8 at Nyquist), so for those cases Hk is the aliased energy at the folded bin. Fixtures and the two-tone case report rms and peak over the whole file only. Floor is about -240 dBc; deltas clamp both sides at -120 dBc.

Timing is wall clock of one renderer process (includes startup), so it is noisy; compare totals, not single cases.

## Flags (compare.py)

- `YIN-EVEN`: a yin case (yin>0, yang=0) with any of H2/H4/H6/H8 above -60 dBc.
- `YANG-ODD`: a yang case (yin=0, yang>0) with any of H3/H5/H7/H9 more than 6 dB above baseline and above -100 dBc (below that is noise-floor churn).
- `NONFINITE`: NaN/Inf in rms, peak or harmonics.

## Cases

Each at Eco, Normal and High unless noted.

- `sine{220,1000}-yin1` / `-yang1` / `-both05`: amplitude 0.125 sine, auto-gain off; yin 1 yang 0, yin 0 yang 1, yin 0.5 yang 0.5.
- `sine1000-yin1-in12` / `sine1000-yang1-in12`: same with input +12 dB.
- `sine1000-{yin1,yang1}-in24-normal`: input +24 dB (hard drive), Normal only.
- `tape-375-a0.5-out{0,6,12}`: macros 0 (tape stage only), 375 Hz amplitude 0.5, output +0/+6/+12 dB.
- `tape-{1000,10000}-a{0.01,0.5}-out12`: quiet (0.01) and hot (0.5) tones, output +12 dB.
- `tape-15000-a0.5-out12`: hot 15 kHz tone, output +12 dB (alias probe).
- `{vocal,kick,snare,drumbus}-y07-g05`: fixtures, auto-gain on, yin 0.7 yang 0.5 (level only).
- `twotone-18k-19k-high`: 18 kHz + 19 kHz amplitude 0.4, yin 1 yang 1, High only (level only; 16384 samples).
