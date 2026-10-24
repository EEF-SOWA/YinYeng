#!/usr/bin/env python3
"""Compare synthetic fixture noise density across host sample rates."""

from __future__ import annotations

import math
from pathlib import Path
import subprocess
import sys
import tempfile


def read_mono(path: Path) -> tuple[int, list[float]]:
    sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "quality"))
    from sound_review import _read_mono

    return _read_mono(path)


def spectrum(signal: list[float], sample_rate: int) -> tuple[float, float, float]:
    import numpy as np

    samples = np.asarray(signal, dtype=np.float64)[4096:]
    size, step = 4096, 2048
    window = np.hanning(size)
    power = np.zeros(size // 2 + 1)
    count = 0
    for start in range(0, len(samples) - size + 1, step):
        power += np.abs(np.fft.rfft(samples[start:start + size] * window)) ** 2
        count += 1
    density = power / max(count, 1) / float(np.sum(window ** 2))
    frequencies = np.fft.rfftfreq(size, 1.0 / sample_rate)
    band = (frequencies >= 12_000.0) & (frequencies <= 20_000.0)
    rms = 20.0 * math.log10(max(float(np.sqrt(np.mean(samples ** 2))), 1.0e-30))

    full = np.fft.rfft(samples)
    full_frequencies = np.fft.rfftfreq(len(samples), 1.0 / sample_rate)
    full[(full_frequencies < 12_000.0) | (full_frequencies > 20_000.0)] = 0.0
    filtered = np.fft.irfft(full, len(samples))
    band_rms = 20.0 * math.log10(max(float(np.sqrt(np.mean(filtered ** 2))), 1.0e-30))
    return 10.0 * math.log10(max(float(np.mean(density[band])), 1.0e-30)), rms, band_rms


def main() -> int:
    if len(sys.argv) != 2:
        raise SystemExit(f"usage: {sys.argv[0]} <renderer>")
    renderer = Path(sys.argv[1]).resolve()
    print("fixture   rate      density(12-20k)   total RMS   band RMS   band-total")
    for fixture in ("snare", "drumbus"):
        spreads = []
        for rate in (48_000, 96_000, 192_000):
            with tempfile.TemporaryDirectory(prefix="yinyeng-fixture-") as temporary:
                output = Path(temporary) / "dry.wav"
                subprocess.run(
                    [str(renderer), "--output", str(output), "--fixture", fixture,
                     "--sample-rate", str(rate), "--duration-samples", str(rate),
                     "--block-pattern", "64,127,256", "--bypass", "true"],
                    check=True, capture_output=True, text=True,
                )
                measured_rate, signal = read_mono(output)
            density, rms, band_rms = spectrum(signal, measured_rate)
            spreads.append(density)
            print(f"{fixture:<9s} {rate:>6d}   {density:>14.3f}   {rms:>8.3f}   "
                  f"{band_rms:>8.3f}   {band_rms - rms:>9.3f}")
        print(f"{fixture:<9s} spread  {max(spreads) - min(spreads):.3f} dB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
