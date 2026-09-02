from __future__ import annotations

import math
from pathlib import Path
import tempfile
import unittest

from aqg.analysis import analyze_case
from aqg.gates import evaluate_rule, overall_status
from aqg.wavfile import read_float32_wav, write_float32_wav


class AnalysisGateTests(unittest.TestCase):
    def test_float_wav_round_trip_and_harmonics(self) -> None:
        rate = 48000
        frames = 8192
        frequency = 375.0
        signal = [
            0.5 * math.sin(2.0 * math.pi * frequency * index / rate)
            + 0.1 * math.sin(2.0 * math.pi * frequency * 3.0 * index / rate)
            for index in range(frames)
        ]
        case = {
            "id": "tone",
            "fixture": "sine",
            "sample_rate": rate,
            "block_pattern": [256],
            "duration_samples": frames,
            "warmup_samples": 1024,
            "frequency_hz": frequency,
            "amplitude": 0.5,
        }
        with tempfile.TemporaryDirectory() as temp:
            path = Path(temp) / "tone.wav"
            write_float32_wav(path, rate, [signal, signal])
            wav = read_float32_wav(path)
            self.assertEqual((wav.channels, wav.frames), (2, frames))
            metrics = analyze_case(case, path)
        self.assertTrue(metrics["samples.finite"])
        self.assertGreater(metrics["harmonics.h3_over_h2"], 1000.0)
        self.assertAlmostEqual(metrics["harmonics.density_h2_h7"], 0.2, delta=0.015)

    def test_gate_and_overall_status(self) -> None:
        metrics = {"a": {"metric": 1.0}, "b": {"metric": 2.0}}
        rule = {
            "id": "growth",
            "metric": "metric",
            "case_group": ["a", "b"],
            "operator": "monotonic",
            "direction": "increasing",
        }
        check = evaluate_rule(rule, metrics, "required")
        self.assertEqual(check["status"], "PASS")
        blocked = {
            "check_id": "validator",
            "tier": "Q4",
            "severity": "required",
            "status": "BLOCKED",
        }
        self.assertEqual(overall_status([check, blocked]), "INCOMPLETE")
        failed = {**blocked, "status": "FAIL"}
        self.assertEqual(overall_status([check, failed]), "FAILED")

    def test_multichannel_non_finite_detection(self) -> None:
        """Non-finite values in any channel must be detected, not just channel 0."""
        rate = 48000
        frames = 8
        case = {
            "id": "stereo",
            "fixture": "silence",
            "sample_rate": rate,
            "block_pattern": [8],
            "duration_samples": frames,
        }
        with tempfile.TemporaryDirectory(prefix="aqg-multichannel-") as temp:
            path = Path(temp) / "stereo.wav"
            # Left channel clean, right channel has NaN
            left = [0.0] * frames
            right = [float("nan")] * frames
            write_float32_wav(path, rate, [left, right])
            metrics = analyze_case(case, path)
        self.assertFalse(metrics["samples.finite"])
        self.assertEqual(metrics["samples.non_finite_count"], frames)
        self.assertEqual(metrics["samples.channels"], 2)


if __name__ == "__main__":
    unittest.main()
