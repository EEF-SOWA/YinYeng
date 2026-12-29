#!/usr/bin/env python3
r"""Settled H1-H9 spectra of soundcraft reference renders.

The UAD reference plug-ins and Yin&Yeng can be rendered through the same
soundcraft contract, so their measured colour can be compared on identical
input. This script reads one or more soundcraft run directories, takes every
<scenario>_output.wav, and reports the coherent H1-H9 spectrum of the settled
part of the render.

The analysis window is trimmed to an integer number of fundamental cycles, so
the DFT is coherent and no window function is needed. THD sums every in-band
harmonic up to H64, not only the H1-H9 columns carried for compatibility. The
first samples are skipped because filters, saturation and compression settle
after the tone starts.

Run it with the quality package on the path:

    PYTHONPATH=quality python3 quality/reference_harmonics.py \
        --label 610-B=/path/to/runs/uaudio-610-b-... \
        --label YinYeng=/path/to/runs/yinyeng-... \
        --frequency-hz 1000 \
        --output out.csv

This reports a spectrum, not a listening verdict, and not a match to the
hardware the reference models.
"""

from __future__ import annotations

import argparse
import csv
import math
from pathlib import Path

import numpy as np

from sound_review import _read_audio

HARMONIC_COUNT = 9
MAX_THD_ORDER = 64


def settled_window(samples: np.ndarray, rate: int, frequency: float,
                   skip_samples: int) -> tuple[np.ndarray, int]:
    """Return the longest integer-cycle window after the settling skip."""
    if samples.ndim != 1 or samples.size == 0:
        raise ValueError("expected a nonempty mono signal")
    if rate <= 0 or not math.isfinite(frequency) or frequency <= 0:
        raise ValueError("expected a positive sample rate and frequency")
    if skip_samples < 0 or skip_samples >= samples.size:
        raise ValueError("skip_samples must leave at least one sample")
    available = samples.size - skip_samples
    cycles = frequency * available / rate
    whole = int(math.floor(cycles + 1e-9))
    if whole < HARMONIC_COUNT:
        raise ValueError(f"window is too short for {HARMONIC_COUNT} harmonics")
    length = int(round(whole * rate / frequency))
    return samples[skip_samples:skip_samples + length], whole


def harmonic_amplitudes(window: np.ndarray, rate: int, frequency: float,
                        cycles: int, count: int) -> list[float]:
    spectrum = np.fft.rfft(window)
    scale = 2.0 / window.size
    bins = np.arange(1, count + 1) * cycles
    if bins[-1] >= spectrum.size:
        raise ValueError("harmonic bin is beyond Nyquist for this window")
    return (np.abs(spectrum[bins]) * scale).tolist()


def measure(path: Path, frequency: float, skip_samples: int) -> dict:
    rate, channels = _read_audio(path)
    mono = np.mean(np.asarray(channels, dtype=np.float64), axis=0)
    window, cycles = settled_window(mono, rate, frequency, skip_samples)
    in_band = int(math.floor((rate * 0.5 - 1.0e-9) / frequency))
    count = max(1, min(MAX_THD_ORDER, in_band))
    amplitudes = harmonic_amplitudes(window, rate, frequency, cycles, count)
    fundamental_lin = max(amplitudes[0], 1e-15)
    if len(amplitudes) < HARMONIC_COUNT:
        amplitudes = amplitudes + [1.0e-15] * (HARMONIC_COUNT - len(amplitudes))
    magnitudes = [20.0 * math.log10(max(value, 1e-15)) for value in amplitudes[:HARMONIC_COUNT]]
    fundamental = magnitudes[0]
    harmonics = magnitudes[1:]
    residual = math.sqrt(sum(value * value for value in amplitudes[1:count]) / (fundamental_lin * fundamental_lin))
    shorter = math.sqrt(sum(
        (order * order / 4.0) * (value * value)
        for order, value in enumerate(amplitudes[1:count], 2)
    ) / (fundamental_lin * fundamental_lin))
    row = {
        "sample_rate": rate,
        "analysis_samples": int(window.size),
        "window_cycles": cycles,
        "rms_dbfs": 20.0 * math.log10(max(float(np.sqrt(np.mean(window ** 2))), 1e-15)),
        "peak_dbfs": 20.0 * math.log10(max(float(np.max(np.abs(window))), 1e-15)),
        "crest_db": 20.0 * math.log10(max(float(np.max(np.abs(window))), 1e-15))
                    - 20.0 * math.log10(max(float(np.sqrt(np.mean(window ** 2))), 1e-15)),
        "h1_dbfs": fundamental,
        "thd_percent_fft": 100.0 * residual,
        "shorter_thd_percent": 100.0 * shorter,
    }
    for index, value in enumerate(magnitudes, 1):
        row[f"h{index}_dbfs"] = value
    for index, value in enumerate(harmonics, 2):
        row[f"h{index}_rel_db"] = value - fundamental
    return row


def run_rows(label: str, run_dir: Path, frequency: float, skip_samples: int) -> list[dict]:
    outputs = sorted(run_dir.glob("*_output.wav"))
    if not outputs:
        raise SystemExit(f"no *_output.wav in {run_dir}")
    rows = []
    for path in outputs:
        row = {"label": label, "scenario": path.name[: -len("_output.wav")]}
        row.update(measure(path, frequency, skip_samples))
        rows.append(row)
    return rows


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--label", action="append", required=True, metavar="NAME=DIR",
                        help="device label and soundcraft run directory; repeatable")
    parser.add_argument("--frequency-hz", type=float, required=True,
                        help="input sine frequency of these renders; must match the manifest")
    parser.add_argument("--settle-samples", type=int, default=12000)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()

    rows: list[dict] = []
    for entry in args.label:
        name, _, directory = entry.partition("=")
        if not name or not directory:
            raise SystemExit(f"--label must be NAME=DIR, got {entry!r}")
        rows.extend(run_rows(name, Path(directory).expanduser(), args.frequency_hz,
                             args.settle_samples))

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("w", encoding="utf-8", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    print(f"wrote {len(rows)} rows to {args.output}")


if __name__ == "__main__":
    main()
