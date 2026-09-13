import unittest

import numpy as np

from harmonic_detail import harmonics


class HarmonicDetailTests(unittest.TestCase):
    def test_coherent_harmonics_preserve_amplitude(self):
        phase = 2 * np.pi * 375 * np.arange(24576) / 48000
        values = harmonics(0.8 * np.sin(phase) + 0.03 * np.cos(4 * phase), 48000, 375)
        self.assertAlmostEqual(values[0], 0.8, places=12)
        self.assertAlmostEqual(values[3], 0.03, places=12)
        self.assertLess(max(values[i] for i in (1, 2, 4, 5, 6, 7, 8)), 1e-12)

    def test_rejects_incoherent_and_invalid_input(self):
        for data, rate, frequency in ((np.zeros(100), 48000, 375),
                                      ([], 48000, 375), ([np.nan], 48000, 375),
                                      (np.zeros(24576), 48000, 3000),
                                      (np.zeros(24576), 0, 375)):
            with self.assertRaises(ValueError):
                harmonics(data, rate, frequency)


if __name__ == "__main__":
    unittest.main()
