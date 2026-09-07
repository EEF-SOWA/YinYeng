from pathlib import Path
import tempfile
import unittest
import wave
import hashlib
import json
import zipfile
from unittest.mock import patch

import numpy as np

import personal_compare as compare


class PersonalCompareTests(unittest.TestCase):
    def test_archive_excludes_key_and_binds_public_bytes(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory) / "session"
            (root / "private").mkdir(parents=True)
            (root / "private/key.json").write_text("secret mapping")
            (root / "session.json").write_text("{}")
            target = Path(directory) / "preview.zip"
            compare.archive_public_session(root, target)
            with zipfile.ZipFile(target) as archive:
                self.assertIsNone(archive.testzip())
                self.assertFalse(any("private" in n or "key.json" in n for n in archive.namelist()))
                manifest = json.loads(archive.read("YinYeng-listening/SHA256.json"))
                for name, expected in manifest.items():
                    self.assertEqual(hashlib.sha256(archive.read("YinYeng-listening/" + name)).hexdigest(),
                                     expected)

    def test_loudness_parser_accepts_trailing_ffmpeg_log(self):
        with patch.object(compare.subprocess, "run") as run:
            run.return_value.stderr = 'log\n{"input_i": "-18.05"}\n[out#0] done\n'
            self.assertEqual(compare.integrated_loudness("ffmpeg", Path("x.wav")), -18.05)

    def test_alignment_detects_shift_in_antiphase_stereo(self):
        mono = np.random.default_rng(1).normal(size=40000)
        reference = np.vstack((mono, -mono))
        lag, correlation = compare.lag_near_zero(reference, np.roll(reference, 17, axis=1))
        self.assertEqual(lag, 17)
        self.assertAlmostEqual(correlation, 1)

    def test_silent_alignment_rejected(self):
        with self.assertRaises(ValueError):
            compare.lag_near_zero(np.zeros((2, 40000)), np.zeros((2, 40000)))

    def test_pcm_rejects_nonfinite_or_clipping(self):
        with tempfile.TemporaryDirectory() as directory:
            for bad in (np.nan, np.inf, 1.0, -1.1):
                with self.assertRaises(ValueError):
                    compare.pcm32(Path(directory) / "bad.wav", 48000, np.array([[bad], [0.0]]))

    def test_pcm_export_preserves_stereo_and_gain(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "pair.wav"
            source = np.array([[0.25, -0.5, 0.1], [-0.1, 0.3, 0.0]])
            quantized = compare.pcm32(path, 48000, source)
            self.assertLess(float(np.max(abs(source - quantized))), 1e-9)
            with wave.open(str(path)) as handle:
                self.assertEqual((handle.getnchannels(), handle.getsampwidth(),
                                  handle.getframerate(), handle.getnframes()), (2, 4, 48000, 3))

    def test_ratios_fail_on_invalid_measurements(self):
        for value in (np.nan, np.inf, 0, -1):
            with self.assertRaises(ValueError):
                compare.ratio_db(value, 1)


if __name__ == "__main__":
    unittest.main()
