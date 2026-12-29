from __future__ import annotations

import importlib.util
import math
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch


MODULE_PATH = Path(__file__).parents[1] / "sound_review.py"
SPEC = importlib.util.spec_from_file_location("yinyeng_sound_review", MODULE_PATH)
assert SPEC is not None and SPEC.loader is not None
sound_review = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(sound_review)


class SoundReviewTests(unittest.TestCase):
    def test_existing_output_is_preserved(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            old = root / "real-listening-match.csv"
            old.write_text("previous run")
            with patch("sys.argv", ["sound-review", "--renderer", str(MODULE_PATH),
                                    "--output-dir", str(root)]):
                self.assertEqual(sound_review.main(), 3)
            self.assertEqual(old.read_text(), "previous run")
            dangling = root / "dangling"
            missing = root / "missing-target"
            dangling.symlink_to(missing, target_is_directory=True)
            with patch("sys.argv", ["sound-review", "--renderer", str(MODULE_PATH),
                                    "--output-dir", str(dangling)]):
                self.assertEqual(sound_review.main(), 3)
            self.assertFalse(missing.exists())

    def test_invalid_input_does_not_create_output(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp) / "new"
            with patch("sys.argv", ["sound-review", "--renderer", str(MODULE_PATH),
                                    "--output-dir", str(output), "--real-source", "invalid"]):
                self.assertEqual(sound_review.main(), 3)
            self.assertFalse(output.exists())

    def test_loudness_match_reaches_dry_rms(self) -> None:
        dry = [0.5, -0.5] * 256
        wet = [0.25, -0.25] * 256
        matched, gain_db = sound_review.loudness_match(dry, wet)
        self.assertAlmostEqual(gain_db, 20.0 * math.log10(2.0), places=5)
        self.assertAlmostEqual(sound_review.rms(matched), sound_review.rms(dry), places=7)

    def test_loudness_match_is_bounded(self) -> None:
        dry = [1.0, -1.0] * 64
        wet = [0.001, -0.001] * 64
        matched, gain_db = sound_review.loudness_match(dry, wet, max_gain_db=12.0)
        self.assertAlmostEqual(gain_db, 12.0)
        self.assertLess(sound_review.rms(matched), 0.01)

    def test_fold_frequency_reflects_above_nyquist(self) -> None:
        self.assertAlmostEqual(sound_review.fold_frequency(28_000.0, 48_000.0), 20_000.0)
        self.assertAlmostEqual(sound_review.fold_frequency(42_000.0, 48_000.0), 6_000.0)
        self.assertAlmostEqual(sound_review.fold_frequency(52_000.0, 48_000.0), 4_000.0)

    def test_tone_analysis_reports_known_thd(self) -> None:
        rate = 48_000.0
        frequency = 375.0
        frames = 8192
        signal = [
            math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.1 * math.sin(2.0 * math.pi * frequency * 2.0 * index / rate)
            + 0.05 * math.sin(2.0 * math.pi * frequency * 3.0 * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_tone(signal, rate, frequency, harmonic_limit=7)
        self.assertAlmostEqual(metrics["thd_ratio"], math.sqrt(0.1**2 + 0.05**2), delta=0.002)
        self.assertAlmostEqual(metrics["thd_db"], 20.0 * math.log10(math.sqrt(0.1**2 + 0.05**2)), delta=0.2)

    def test_tone_analysis_rejects_off_bin_fundamental_leakage(self) -> None:
        rate = 48_000.0
        frequency = 1_000.0
        frames = 16_384  # 341.33 cycles: the old unwindowed DFT leaked into every harmonic
        signal = [math.sin(2.0 * math.pi * frequency * index / rate) for index in range(frames)]
        metrics = sound_review.analyse_tone(signal, rate, frequency)
        self.assertLess(metrics["thd_db"], -120.0)

    def test_tone_analysis_counts_harmonics_above_ninth(self) -> None:
        rate = 48_000.0
        frequency = 375.0
        frames = 8_192
        signal = [
            math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.05 * math.sin(2.0 * math.pi * 12.0 * frequency * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_tone(signal, rate, frequency)
        self.assertAlmostEqual(metrics["thd_ratio"], 0.05, delta=0.002)

    def test_tone_analysis_reports_shorter_weighted_thd(self) -> None:
        rate = 48_000.0
        frequency = 375.0
        frames = 8_192
        signal = [
            math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.1 * math.sin(2.0 * math.pi * 3.0 * frequency * index / rate)
            + 0.01 * math.sin(2.0 * math.pi * 7.0 * frequency * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_tone(signal, rate, frequency, harmonic_limit=7)
        expected = math.sqrt(9.0 / 4.0 * 0.1**2 + 49.0 / 4.0 * 0.01**2)
        self.assertAlmostEqual(metrics["shorter_thd_ratio"], expected, delta=0.002)

    def test_imd_analysis_rejects_fundamental_leakage(self) -> None:
        rate = 48_000.0
        frequency1 = 60.0
        frequency2 = 7_000.0
        frames = 12_288
        signal = [
            0.5 * math.sin(2.0 * math.pi * frequency1 * index / rate)
            + 0.5 * math.sin(2.0 * math.pi * frequency2 * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_imd(signal, rate, frequency1, frequency2)
        # The 60 Hz tone is not an integer number of cycles in the old 12288
        # sample window, so its leakage used to read about -37 dB of IMD.
        self.assertLess(metrics["imd_db"], -120.0)

    def test_irrational_tones_use_the_windowed_fallback(self) -> None:
        rate = 48_000.0
        frequency = 1_000.0 * math.sqrt(2.0)
        frames = 12_288
        tone = [math.sin(2.0 * math.pi * frequency * index / rate) for index in range(frames)]
        metrics = sound_review.analyse_tone(tone, rate, frequency)
        self.assertLess(metrics["thd_db"], -110.0)
        pair = 60.0 * math.sqrt(2.0), 7_000.0 * math.sqrt(3.0)
        signal = [
            0.5 * math.sin(2.0 * math.pi * pair[0] * index / rate)
            + 0.5 * math.sin(2.0 * math.pi * pair[1] * index / rate)
            for index in range(frames)
        ]
        imd = sound_review.analyse_imd(signal, rate, pair[0], pair[1])
        self.assertLess(imd["imd_db"], -90.0)

    def test_alias_analysis_finds_folded_harmonic(self) -> None:
        rate = 48_000.0
        frequency = 14_000.0
        frames = 12_288
        signal = [
            0.8 * math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.04 * math.sin(2.0 * math.pi * 6_000.0 * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_alias(
            signal, rate, frequency, harmonic_limit=3
        )
        self.assertAlmostEqual(metrics["alias_ratio"], 0.05, delta=0.002)
        self.assertAlmostEqual(metrics["alias_db"], 20.0 * math.log10(0.05), delta=0.2)

    def test_alias_analysis_excludes_real_in_band_harmonics(self) -> None:
        rate = 48_000.0
        frequency = 6_000.0
        frames = 12_288
        signal = [
            math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.1 * math.sin(2.0 * math.pi * frequency * 2.0 * index / rate)
            + 0.05 * math.sin(2.0 * math.pi * frequency * 3.0 * index / rate)
            + 0.2 * (-1.0 if index % 2 else 1.0)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_alias(signal, rate, frequency)
        self.assertLess(metrics["alias_ratio"], 1.0e-9)

    def test_alias_analysis_scans_high_orders_without_counting_high_in_band_harmonics(self) -> None:
        rate = 48_000.0
        frequency = 1_800.0
        frames = 12_800
        signal = [
            math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.1 * math.sin(2.0 * math.pi * 10.0 * frequency * index / rate)
            + 0.05 * math.sin(2.0 * math.pi * 15.0 * frequency * index / rate)
            for index in range(frames)
        ]
        metrics = sound_review.analyse_alias(signal, rate, frequency)
        self.assertAlmostEqual(metrics["alias_ratio"], 0.05, delta=0.002)

    def test_imd_analysis_reports_known_products(self) -> None:
        rate = 48_000.0
        frequency1 = 6_000.0
        frequency2 = 7_000.0
        frames = 12_288
        products = ((1_000.0, 0.05), (5_000.0, 0.025), (8_000.0, 0.0125))
        signal = [
            0.5 * math.sin(2.0 * math.pi * frequency1 * index / rate)
            + 0.5 * math.sin(2.0 * math.pi * frequency2 * index / rate)
            + sum(
                amplitude * math.sin(2.0 * math.pi * frequency * index / rate)
                for frequency, amplitude in products
            )
            for index in range(frames)
        ]
        metrics = sound_review.analyse_imd(signal, rate, frequency1, frequency2)
        expected = math.sqrt(sum(amplitude**2 for _, amplitude in products)) / math.sqrt(0.5**2 + 0.5**2)
        self.assertAlmostEqual(metrics["imd_ratio"], expected, delta=0.002)
        self.assertAlmostEqual(metrics["imd_db"], 20.0 * math.log10(expected), delta=0.2)

    def test_real_source_spec_preserves_paths_with_spaces(self) -> None:
        parsed = sound_review.parse_real_source_spec(
            "full-mix|45.5|12|/tmp/example/Music/My Song.wav"
        )
        self.assertEqual(parsed.label, "full-mix")
        self.assertEqual(parsed.start_seconds, 45.5)
        self.assertEqual(parsed.duration_seconds, 12.0)
        self.assertEqual(parsed.path, Path("/tmp/example/Music/My Song.wav"))

    def test_stereo_loudness_match_uses_all_channels(self) -> None:
        dry = [[0.5, -0.5] * 64, [0.25, -0.25] * 64]
        wet = [[0.25, -0.25] * 64, [0.125, -0.125] * 64]
        matched, gain_db = sound_review.loudness_match_channels(dry, wet)
        self.assertAlmostEqual(gain_db, 20.0 * math.log10(2.0), places=6)
        self.assertAlmostEqual(sound_review.rms_channels(matched), sound_review.rms_channels(dry), places=7)

    def test_manifest_excludes_previous_manifest_and_work_files(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            (root / "deliverable.txt").write_text("ok", encoding="utf-8")
            (root / "manifest.json").write_text("old", encoding="utf-8")
            work = root / ".work-real"
            work.mkdir()
            (work / "scratch.wav").write_text("scratch", encoding="utf-8")
            sound_review._write_manifest(root)
            payload = (root / "manifest.json").read_text(encoding="utf-8")
            self.assertIn("deliverable.txt", payload)
            self.assertNotIn("manifest.json", payload)
            self.assertNotIn("scratch.wav", payload)

    def test_csv_writer_uses_lf_line_endings(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "measurements.csv"
            sound_review._write_csv(path, [{"name": "test", "value": 1.0}])
            payload = path.read_bytes()
            self.assertNotIn(b"\r\n", payload)
            self.assertEqual(payload, b"name,value\ntest,1.0\n")


if __name__ == "__main__":
    unittest.main()
