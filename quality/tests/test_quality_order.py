from __future__ import annotations

import importlib.util
import math
from pathlib import Path
import unittest


MODULE_PATH = Path(__file__).parents[1] / "quality_order.py"
SPEC = importlib.util.spec_from_file_location("yinyeng_quality_order", MODULE_PATH)
assert SPEC is not None and SPEC.loader is not None
quality_order = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(quality_order)


class QualityOrderTests(unittest.TestCase):
    """Tier ordering in regression mode (the default contract)."""

    def test_accepts_cleaner_normal_and_high(self) -> None:
        quality_order.assert_quality_order({0: -78.0, 1: -92.0, 2: -93.0})

    def test_accepts_normal_inside_the_regression_envelope(self) -> None:
        # Normal 1.4 dB cleaner than Eco is comfortably inside the envelope.
        quality_order.assert_quality_order({0: -78.0, 1: -79.4, 2: -93.0})

    def test_rejects_normal_outside_the_regression_envelope(self) -> None:
        # Normal is 1.9 dB *worse* than Eco: fails the "worse by more than 1 dB"
        # bound even though its magnitude looks bigger. This is the sign trap.
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order({0: -78.0, 1: -76.1, 2: -93.0})

    def test_rejects_high_that_is_materially_worse_than_normal(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order({0: -78.0, 1: -92.0, 2: -90.9})

    def test_accepts_the_measured_2026_10_23_baseline(self) -> None:
        quality_order.assert_quality_order({0: -73.01, 1: -73.00, 2: -76.02})


class QualityOrderImprovementTests(unittest.TestCase):
    """Tier ordering in improvement mode (the original contract)."""

    def test_accepts_normal_clearing_the_improvement_margin(self) -> None:
        quality_order.assert_quality_order(
            {0: -78.0, 1: -80.5, 2: -93.0}, require_normal_improvement=True
        )

    def test_rejects_normal_that_barely_improves_on_eco(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order(
                {0: -78.0, 1: -79.9, 2: -93.0}, require_normal_improvement=True
            )

    def test_rejects_normal_that_is_worse_than_eco(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order(
                {0: -78.0, 1: -76.0, 2: -93.0}, require_normal_improvement=True
            )

    def test_improvement_mode_still_guards_the_high_tier(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order(
                {0: -78.0, 1: -80.5, 2: -78.0}, require_normal_improvement=True
            )


class YinHotFloorTests(unittest.TestCase):
    """The floor gate guards the worst case the six-case median cannot see."""

    # The 2026-10-23 48 kHz baseline, as measured.
    BASELINE = {0: -57.29, 1: -57.27, 2: -59.92}

    # The shipped floor per host rate, as measured 2026-10-23.
    BY_RATE = {
        44_100: {0: -57.16, 1: -57.16, 2: -62.79},
        48_000: {0: -57.29, 1: -57.27, 2: -59.92},
        96_000: {0: -55.01, 1: -55.61, 2: -54.10},
        192_000: {0: -61.44, 1: -61.44, 2: -61.44},
    }

    def test_shipped_floor_passes_at_every_swept_rate(self) -> None:
        for rate, floor in self.BY_RATE.items():
            with self.subTest(rate=rate):
                quality_order.assert_yin_hot_floor(floor, sample_rate=rate)

    def test_rejects_new_regression_at_every_swept_rate(self) -> None:
        # Negative control: push the worst tier 1.5 dB worse at each rate. If
        # the per-rate table were ignored or the comparison inverted, this
        # would pass and the gate would be measuring nothing.
        for rate, floor in self.BY_RATE.items():
            worst_quality = max(floor, key=lambda quality: floor[quality])
            regressed = {**floor, worst_quality: floor[worst_quality] + 1.5}
            with self.subTest(rate=rate):
                with self.assertRaises(ValueError):
                    quality_order.assert_yin_hot_floor(regressed, sample_rate=rate)

    def test_the_96k_floor_is_looser_than_48k(self) -> None:
        # The floor gets worse with rate; a shared bound would either mask the
        # 96 kHz case or fail the 48 kHz one.
        self.assertGreater(
            quality_order.yin_hot_regression_bound(96_000),
            quality_order.yin_hot_regression_bound(48_000),
        )

    def test_unknown_rate_falls_back_to_the_loosest_bound(self) -> None:
        self.assertEqual(
            quality_order.yin_hot_regression_bound(88_200),
            quality_order.YIN_HOT_REGRESSION_DB,
        )

    def test_rejects_equal_amount_of_alias_in_every_tier(self) -> None:
        # The failure mode a median misses: all tiers drift together, so tier
        # ordering stays flat and only the absolute floor notices.
        with self.assertRaises(ValueError):
            quality_order.assert_yin_hot_floor({0: -52.1, 1: -52.0, 2: -52.2})

    def test_rejects_a_missing_tier(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_yin_hot_floor({0: -60.0, 2: -60.5})

    def test_target_is_advisory_against_the_baseline(self) -> None:
        # T3 is an open program item, so the shipped baseline must not claim it
        # is met, and the target check must be able to say so.
        self.assertFalse(quality_order.yin_hot_target_met(self.BASELINE))

    def test_target_is_met_once_the_floor_clears_60_db(self) -> None:
        self.assertTrue(
            quality_order.yin_hot_target_met({0: -60.5, 1: -61.0, 2: -63.0})
        )
        # One tier short of the target is still a miss; High alone does not
        # carry the claim because every tier ships to someone.
        self.assertFalse(
            quality_order.yin_hot_target_met({0: -59.9, 1: -61.0, 2: -63.0})
        )


class WorstCaseTests(unittest.TestCase):
    def test_worst_is_the_least_negative_row(self) -> None:
        rows = [
            {"case": "yin-hot", "quality": 0, "alias_db": -57.29},
            {"case": "yin-hot", "quality": 2, "alias_db": -59.92},
            {"case": "yang-medium", "quality": 2, "alias_db": -102.12},
        ]
        worst = quality_order.worst_from_rows(rows)
        self.assertEqual(worst["case"], "yin-hot")
        self.assertEqual(worst["quality"], 0)
        self.assertAlmostEqual(worst["alias_db"], -57.29)

    def test_medians_and_worst_disagree_on_the_floor(self) -> None:
        # Guards the statistic separation itself: on the real baseline the
        # median is about -73 dB while the worst case is about -57 dB, so
        # treating one as the other is a 16 dB error.
        rows = [
            {"case": label, "quality": quality, "alias_db": value}
            for quality, values in {
                0: (-70.51, -57.29, -97.81, -89.14, -75.52, -62.52),
                1: (-70.49, -57.27, -97.81, -89.08, -75.50, -62.50),
                2: (-73.50, -59.92, -102.12, -92.57, -78.55, -65.52),
            }.items()
            for label, value in zip(
                ("yin-medium", "yin-hot", "yang-medium",
                 "yang-hot", "balanced-medium", "balanced-hot"),
                values,
            )
        ]
        medians = quality_order.medians_from_rows(rows)
        worst = quality_order.worst_from_rows(rows)
        self.assertLess(medians[0], -70.0)
        self.assertGreater(worst["alias_db"], -60.0)
        self.assertGreater(worst["alias_db"] - medians[0], 10.0)


class AnalysisWindowTests(unittest.TestCase):
    """The DFT body must hold whole cycles of the tone actually measured."""

    def test_window_is_whole_cycles_of_the_probe_tone(self) -> None:
        for rate, frequency in (
            (48_000, 10_000.0),
            (48_000, 5_000.0),
            (44_100, 7_400.0),
            (96_000, 5_000.0),
        ):
            with self.subTest(rate=rate, frequency=frequency):
                warmup, body = quality_order.analysis_window(rate, 16_384, 4_096, frequency)
                period = rate // math.gcd(rate, int(frequency))
                self.assertGreater(body, 0)
                self.assertEqual(body % period, 0)
                self.assertEqual(warmup, 4_096)
                self.assertLessEqual(warmup + body, 16_384)

    def test_default_window_still_targets_the_gate_frequency(self) -> None:
        self.assertEqual(
            quality_order.analysis_window(48_000, 16_384, 4_096),
            quality_order.analysis_window(48_000, 16_384, 4_096, quality_order.FREQUENCY_HZ),
        )

    def test_rejects_a_window_shorter_than_one_period(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.analysis_window(48_000, 4_096 + 10, 4_096, 5_000.0)

    def test_settled_window_skips_the_startup_transient(self) -> None:
        # The 16x path needs about half a second before a 10 kHz tone stops
        # sweeping its alias products; 4096 samples of warm-up sits inside it.
        warmup, body = quality_order.analysis_window(
            44_100, 16_384, 4_096, 10_000.0, settle_seconds=2.0
        )
        self.assertEqual(warmup, 88_200)
        period = 44_100 // math.gcd(44_100, 10_000)
        self.assertEqual(body % period, 0)
        self.assertLessEqual(body, 0.25 * 44_100 + period)


if __name__ == "__main__":
    unittest.main()
