from __future__ import annotations

import math
from pathlib import Path
import tempfile
import unittest

import reference_harmonics
from sound_review import _wav_helpers


class ReferenceHarmonicsTests(unittest.TestCase):
    def _write(self, path: Path, rate: int, frequency: float,
               amplitude: float, extra_order: int | None = None,
               extra_amplitude: float = 0.0, seconds: float = 0.5) -> None:
        frames = round(rate * seconds)
        signal = [
            amplitude * math.sin(2.0 * math.pi * frequency * index / rate)
            + (extra_amplitude * math.sin(2.0 * math.pi * frequency * extra_order * index / rate)
               if extra_order is not None else 0.0)
            for index in range(frames)
        ]
        _, write = _wav_helpers()
        write(path, rate, [signal])

    def test_thd_counts_the_highest_in_band_harmonic(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "tone.wav"
            self._write(path, 44100, 1000.0, 0.5, extra_order=22, extra_amplitude=0.05, seconds=1.0)
            row = reference_harmonics.measure(path, 1000.0, 0)
        self.assertAlmostEqual(row["thd_percent_fft"], 10.0, delta=0.3)
        self.assertGreater(row["shorter_thd_percent"], row["thd_percent_fft"])

    def test_high_frequency_tone_with_few_in_band_harmonics(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "tone.wav"
            self._write(path, 48000, 6000.0, 0.5, seconds=0.1)
            row = reference_harmonics.measure(path, 6000.0, 0)
        self.assertLess(row["h4_dbfs"], -250.0)
        self.assertTrue(math.isfinite(row["thd_percent_fft"]))


if __name__ == "__main__":
    unittest.main()
