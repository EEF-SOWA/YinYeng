#!/usr/bin/env python3
"""Coherent, settled H1-H9 measurements of preserved actual C++ renderers.

Polynomial coefficients are not harmonic amplitudes after tanh. This diagnostic
reports the spectrum, not a listening verdict or a replacement acceptance gate.
"""
from __future__ import annotations

import argparse
import csv
import math
from pathlib import Path
import tempfile

import numpy as np

from sound_review import _read_mono, _render


def harmonics(signal, rate: int, frequency: float) -> list[float]:
    data = np.asarray(signal, dtype=np.float64)
    if data.ndim != 1 or not data.size or not np.isfinite(data).all():
        raise ValueError("expected finite nonempty mono signal")
    if rate <= 0 or not math.isfinite(frequency) or not 0 < frequency * 9 < rate / 2:
        raise ValueError("all nine harmonics must be below Nyquist")
    cycles = frequency * data.size / rate
    if abs(cycles - round(cycles)) > 1e-8:
        raise ValueError("analysis window must contain an integer number of cycles")
    bins = np.arange(1, 10) * round(cycles)
    return (2 * np.abs(np.fft.rfft(data)[bins]) / data.size).tolist()


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    rows = []
    with tempfile.TemporaryDirectory(prefix="yinyeng-harmonic-detail-") as temp:
        wav = Path(temp) / "tone.wav"
        for name in ("baseline", "candidate"):
            renderer = (args.root / name / "YinYengQualityRender").resolve()
            for frequency in (375, 1000):
                for amplitude in (0.1, 0.4, 0.8):
                    for character, yin, yang in (("yin", 1, 0), ("yang", 0, 1)):
                        _render(renderer, wav, "sine", frequency_hz=frequency,
                                amplitude=amplitude, yin=yin, yang=yang, quality=2,
                                duration_samples=49152)
                        rate, samples = _read_mono(wav)
                        magnitudes = harmonics(samples[24576:], rate, frequency)
                        row = dict(variant=name, frequency_hz=frequency,
                                   input_amplitude=amplitude, character=character,
                                   quality=2, sample_rate=rate, analysis_samples=24576)
                        row.update({f"h{i}_dbfs": 20 * math.log10(max(m, 1e-15))
                                    for i, m in enumerate(magnitudes, 1)})
                        rows.append(row)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("x", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


if __name__ == "__main__":
    main()
