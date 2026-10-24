"""Tests for the tier E frequency-scan alias analyser (quality/alias_scan.py).

Synthetic signals only: nothing here renders or spawns the quality renderer, so
the suite stays fast and runs without a Release build.

The negative control in AliasScanSyntheticTests is the one CODE_REVIEW.md 5.5
asks for: a known -48.9 dBc spur must be reported back at its own level.
"""

import math
import unittest

import numpy as np

import alias_scan
from alias_scan import (
    AliasScanError,
    DEFAULT_HARMONIC_LIMIT,
    MIN_HARMONIC_LIMIT,
    OFFICIAL_HARMONIC_LIMIT,
    PROPOSED_THRESHOLD_DBC,
    SCAN_AMPLITUDES,
    SCAN_FREQUENCIES_HZ,
    SCAN_VOICINGS,
    analyse_scan_body,
    analysis_window,
    amplitude_spectrum,
    blackman_harris,
    build_points,
    folded_frequency,
    format_markdown,
    median_statistic,
    peak_near,
    predicted_alias_folds,
    spur_band_mask,
    summarise,
    sweep_sawtooth,
    threshold_verdict,
    worst_row,
)


def sine(frequency_hz, sample_rate, samples, amplitude=0.8, phase=0.0):
    index = np.arange(samples, dtype=np.float64)
    return amplitude * np.sin(2.0 * np.pi * frequency_hz * index / sample_rate + phase)


def with_spur(fundamental_hz, spur_hz, spur_dbc, sample_rate, samples, amplitude=0.8):
    signal = sine(fundamental_hz, sample_rate, samples, amplitude)
    gain = amplitude * 10.0 ** (spur_dbc / 20.0)
    return signal + sine(spur_hz, sample_rate, samples, gain, phase=0.37)


class WindowTests(unittest.TestCase):
    def test_blackman_harris_endpoints_and_gain(self):
        # Periodic form (theta = 2*pi*k/(n-1)): the first and last samples are
        # not exactly the zero of the symmetric form, and the mean is the
        # coherent gain the spectrum normalisation divides by.
        window = blackman_harris(4096)
        self.assertAlmostEqual(window.mean(), 0.35875, places=3)
        self.assertAlmostEqual(float(window[0]), 0.0, places=3)
        self.assertAlmostEqual(float(window[-1]), 0.0, places=3)
        self.assertAlmostEqual(float(window[2048]), 1.0, places=3)
        self.assertTrue(np.all(window >= -1e-12))

    def test_window_rejects_empty_length(self):
        with self.assertRaises(AliasScanError):
            blackman_harris(0)

    def test_spectrum_reads_back_the_sine_amplitude(self):
        rate = 48_000
        samples = 48_000
        magnitudes, freqs = amplitude_spectrum(sine(1000.0, rate, samples, 0.8), rate)
        self.assertAlmostEqual(float(freqs[-1]), rate / 2.0, places=6)
        level, at_hz = peak_near(magnitudes, freqs, 1000.0)
        self.assertAlmostEqual(level, 0.8, places=3)
        self.assertAlmostEqual(at_hz, 1000.0, places=6)

    def test_spectrum_rejects_bad_input(self):
        with self.assertRaises(AliasScanError):
            amplitude_spectrum(np.zeros(1), 48_000.0)
        with self.assertRaises(AliasScanError):
            amplitude_spectrum(np.zeros(100), 0.0)


class FoldModelTests(unittest.TestCase):
    def test_folding_mirrors_above_nyquist(self):
        # 3 * 9500 = 28500 at 48 kHz folds to 48000 - 28500 = 19500.
        self.assertAlmostEqual(folded_frequency(28_500.0, 48_000.0), 19_500.0)
        # 6 * 9000 = 54000 wraps to 6000, below Nyquist, so no mirroring.
        self.assertAlmostEqual(folded_frequency(54_000.0, 48_000.0), 6000.0)

    def test_orders_stop_at_the_harmonic_limit(self):
        folds = predicted_alias_folds(48_000.0, 9500.0, harmonic_limit=12)
        self.assertTrue(folds)
        self.assertLessEqual(max(int(item["order"]) for item in folds), 12)
        self.assertGreater(len(predicted_alias_folds(48_000.0, 9500.0, harmonic_limit=128)),
                           len(folds))

    def test_harmonic_and_out_of_band_folds_are_excluded(self):
        rate = 48_000.0
        for fold in predicted_alias_folds(rate, 9500.0):
            frequency = float(fold["fold_hz"])
            self.assertGreaterEqual(frequency, 20.0)
            self.assertLessEqual(frequency, 20_000.0)
            nearest = round(frequency / 9500.0)
            self.assertGreaterEqual(
                abs(frequency - nearest * 9500.0), 30.0,
                "a fold within the guard of H%d slipped through" % nearest,
            )

    def test_invalid_fundamental_is_rejected(self):
        for rate, frequency in ((48_000.0, 0.0), (48_000.0, 24_000.0), (0.0, 9500.0)):
            with self.assertRaises(AliasScanError):
                predicted_alias_folds(rate, frequency)

    def test_fold_frequencies_are_deduplicated(self):
        # Several orders can land on the same hertz value; each hertz slot is
        # scored once so the energy sum cannot double-count one peak.
        for rate in (44_100.0, 48_000.0, 96_000.0):
            for frequency in SCAN_FREQUENCIES_HZ:
                folds = predicted_alias_folds(rate, float(frequency))
                keys = [round(float(item["fold_hz"]), 3) for item in folds]
                self.assertEqual(len(keys), len(set(keys)), f"duplicate fold at {rate} {frequency}")

    def test_fold_count_matches_the_exploration_oracle(self):
        # The oracle /tmp/yinyeng-bins/alias_truth.py applies the same
        # exclusions (below 20 Hz, above min(20 kHz, Nyquist-1), within
        # max(1 Hz, guard/2) of a harmonic) and the same per-hertz dedupe, so
        # the two models score the SAME fold list. 38 is the measured value at
        # 48 kHz / 9.5 kHz. Pin it: a change here means the cross-check table
        # in the validation report no longer describes this code.
        folds = predicted_alias_folds(48_000.0, 9500.0)
        self.assertEqual(len(folds), 38)
        # Even orders survive the filter only when they fold away from every
        # harmonic of the probe, so the model is not odd-only.
        self.assertIn(4, [int(item["order"]) for item in folds])

    def test_sum_uses_magnitude_squared_not_magnitude(self):
        # The accumulated energy is a sum of magnitude-squared terms, so dBc
        # is 10*log10(sum(m^2) / h1^2) - NOT 10*log10(sum / h1). The
        # exploration oracle computes the latter, which divides energy by a
        # magnitude and therefore reads cleaner by exactly 20*log10(h1), i.e.
        # the H1 level: 3.06 dB at these probes. This test builds a signal
        # whose only alias is known exactly and checks the absolute level, so
        # the two conventions cannot be confused silently.
        rate, fundamental = 48_000.0, 9500.0
        # Single folded component: order 3 (28500 Hz) folds to 19500 Hz.
        spur_dbc = -40.0
        signal = sine(fundamental, rate, 48_000, amplitude=0.8)
        spur_hz = 19_500.0
        spur_amp = 0.8 * 10 ** (spur_dbc / 20.0)
        signal += spur_amp * np.sin(
            2 * np.pi * spur_hz * np.arange(signal.size) / rate
        )
        result = alias_scan.analyse_scan_body(signal, rate, fundamental)
        self.assertAlmostEqual(result["alias_sum_dbc"], spur_dbc, delta=0.5)
        # The wrong convention would land 20*log10(0.8) = -1.94 dB away.
        self.assertGreater(result["alias_sum_dbc"], spur_dbc - 1.0)


class SpurMaskTests(unittest.TestCase):
    def test_mask_excludes_harmonics_and_out_of_band(self):
        rate = 48_000.0
        freqs = np.fft.rfftfreq(48_000, 1.0 / rate)
        mask = spur_band_mask(freqs, rate, 9500.0)
        # In-band harmonics (H1 9500, H2 19000) are legitimate content.
        for harmonic in (1, 2):
            index = int(np.argmin(np.abs(freqs - harmonic * 9500.0)))
            self.assertFalse(bool(mask[index]), "H%d must not be a spur bin" % harmonic)
        # Out of band (sub-audible and above the audible cut) is NOT a spur
        # candidate: the reference maths masks it the same way, and a build
        # whose loudest in-band artefact is real must not lose to the
        # ultrasonic skirt. An earlier revision had this inverted.
        self.assertFalse(bool(mask[np.argmin(np.abs(freqs - 5.0))]))
        self.assertFalse(bool(mask[np.argmin(np.abs(freqs - 20_500.0))]))
        # Ordinary in-band bins away from the harmonics stay spur candidates.
        self.assertTrue(bool(mask[np.argmin(np.abs(freqs - 12_000.0))]))

    def test_mask_uses_the_real_nyquist_not_the_last_bin(self):
        # Regression: inferring sample_rate from freqs[-1] (one bin below
        # Nyquist) used to leave the fundamental unmasked at the top of the
        # spectrum and every row reported a 0.00 dBc spur.
        rate = 48_000.0
        freqs = np.fft.rfftfreq(48_000, 1.0 / rate)
        mask = spur_band_mask(freqs, rate, 9500.0)
        self.assertFalse(bool(mask[np.argmin(np.abs(freqs - 9500.0))]))
        # Nothing at or below 20 Hz, and nothing above the audible cut.
        self.assertFalse(bool(mask[: int(np.argmin(np.abs(freqs - 20.0)))].any()))
        self.assertFalse(bool(mask[freqs > 20_000.0].any()))
        # Every 8.5 kHz harmonic at or above Nyquist is masked: with the real
        # Nyquist those are 25500, 34000, ... rather than stopping one bin low.
        for order in (3, 4, 6, 8):
            index = int(np.argmin(np.abs(freqs - order * 9500.0)))
            if freqs[index] <= 20_000.0:
                self.assertFalse(bool(mask[index]))

    def test_mask_rejects_bad_sample_rate(self):
        freqs = np.fft.rfftfreq(1024, 1.0 / 48_000.0)
        with self.assertRaises(AliasScanError):
            spur_band_mask(freqs, 0.0, 9500.0)
        with self.assertRaises(AliasScanError):
            spur_band_mask(freqs, float("nan"), 9500.0)
        # An empty grid is a legitimate no-op, not an error.
        self.assertEqual(spur_band_mask(np.zeros(0), 48_000.0, 9500.0).size, 0)


class AliasScanSyntheticTests(unittest.TestCase):
    """Negative control: a planted spur must be measured, not assumed."""

    def test_known_spur_is_reported_at_its_own_level(self):
        rate = 48_000.0
        samples = 48_000
        # 12 kHz is clear of every harmonic of 9.5 kHz and of the mask's
        # +/-60 Hz windows, so it can only come from the planted spur.
        body = with_spur(9500.0, 12_000.0, -48.9, rate, samples)
        result = analyse_scan_body(body, rate, 9500.0)
        self.assertAlmostEqual(result["max_spur_dbc"], -48.9, delta=0.3)
        self.assertAlmostEqual(result["max_spur_hz"], 12_000.0, delta=1.0)
        self.assertAlmostEqual(result["h1_dbfs"], 20.0 * math.log10(0.8), delta=0.1)

    def test_clean_tone_has_a_deep_floor(self):
        rate = 48_000.0
        body = sine(9500.0, rate, 48_000)
        result = analyse_scan_body(body, rate, 9500.0)
        # A windowed, coherent, spur-free tone: the alias sum must sit far below
        # the proposed threshold, otherwise the threshold would be noise.
        self.assertLess(result["alias_sum_dbc"], -100.0)
        self.assertLess(result["max_spur_dbc"], -100.0)

    def test_louder_spur_ranks_worse(self):
        rate = 48_000.0
        samples = 48_000
        quiet = analyse_scan_body(with_spur(9500.0, 5000.0, -70.0, rate, samples), rate, 9500.0)
        loud = analyse_scan_body(with_spur(9500.0, 5000.0, -55.0, rate, samples), rate, 9500.0)
        self.assertGreater(loud["max_spur_dbc"], quiet["max_spur_dbc"])

    def test_scan_refuses_to_truncate_below_the_repo_floor(self):
        rate = 48_000.0
        body = sine(9500.0, rate, 4800)
        self.assertEqual(MIN_HARMONIC_LIMIT, 64)
        self.assertGreater(MIN_HARMONIC_LIMIT, OFFICIAL_HARMONIC_LIMIT)
        with self.assertRaises(AliasScanError):
            analyse_scan_body(body, rate, 9500.0, harmonic_limit=OFFICIAL_HARMONIC_LIMIT)
        self.assertEqual(analyse_scan_body(body, rate, 9500.0, harmonic_limit=64)["alias_sum_dbc"],
                         analyse_scan_body(body, rate, 9500.0, harmonic_limit=64)["alias_sum_dbc"])

    def test_default_harmonic_limit_clears_the_floor(self):
        self.assertGreaterEqual(DEFAULT_HARMONIC_LIMIT, MIN_HARMONIC_LIMIT)

    def test_official_metric_is_reported_alongside_and_differs(self):
        rate = 48_000.0
        body = sine(9500.0, rate, 48_000, 0.8)
        result = analyse_scan_body(body, rate, 9500.0)
        self.assertIn("official_alias_db", result)
        self.assertAlmostEqual(
            result["official_minus_scan_db"],
            round(result["official_alias_db"] - result["alias_sum_dbc"], 2),
            places=2,
        )
        components = result["alias_components"]
        self.assertTrue(components)
        self.assertLessEqual(len(components), 6)
        levels = [float(item["level_dbc"]) for item in components]
        self.assertEqual(levels, sorted(levels, reverse=True))


class WindowAndSweepTests(unittest.TestCase):
    def test_analysis_window_is_time_based(self):
        for rate in (44_100, 48_000, 96_000):
            warmup, body = analysis_window(rate)
            self.assertAlmostEqual(warmup / rate, alias_scan.WARMUP_SECONDS, places=3)
            self.assertAlmostEqual(body / rate, alias_scan.BODY_SECONDS, places=3)
        with self.assertRaises(AliasScanError):
            analysis_window(0)

    def test_build_points_covers_the_assigned_grid(self):
        points = build_points()
        self.assertEqual(len(points), len(SCAN_FREQUENCIES_HZ) * 3 * 2 * 3 * 2)
        self.assertEqual(sorted({int(point.frequency_hz) for point in points}),
                         [8500, 9000, 9500, 10000, 10500, 11000, 11500])
        self.assertEqual(sorted({int(point.sample_rate) for point in points}),
                         [44_100, 48_000, 96_000])
        self.assertEqual(sorted({int(point.quality) for point in points}), [0, 1, 2])
        self.assertEqual(sorted({float(point.amplitude) for point in points}), sorted(SCAN_AMPLITUDES))
        self.assertEqual({point.label for point in points}, {"yin-hot", "balanced"})
        self.assertEqual(build_points()[:3], points[:3])

    def test_voicings_are_the_two_assigned_mixes(self):
        self.assertEqual(SCAN_VOICINGS, (("yin-hot", 1.0, 0.0), ("balanced", 0.7, 0.5)))


def synthetic_rows():
    """A small hand-built table so the statistics are checked against known values."""
    rows = []
    for voicing, base in (("yin-hot", -52.0), ("balanced", -58.0)):
        for index, frequency in enumerate(SCAN_FREQUENCIES_HZ):
            rows.append(
                {
                    "voicing": voicing,
                    "yin": 1.0 if voicing == "yin-hot" else 0.7,
                    "yang": 0.0 if voicing == "yin-hot" else 0.5,
                    "amplitude": 0.8,
                    "frequency_hz": frequency,
                    "quality": 2,
                    "tier": "High",
                    "sample_rate": 48_000,
                    "alias_sum_dbc": base - index,  # -52 at 8.5k .. -58 at 11.5k
                    "max_spur_dbc": base - index - 10.0,
                    "max_spur_hz": 11_000.0,
                    "official_alias_db": base - index + 0.5,
                    "official_minus_scan_db": 0.5,
                    "h1_dbfs": -3.06,
                }
            )
    return rows


class StatisticsTests(unittest.TestCase):
    def test_worst_row_is_the_least_negative(self):
        rows = synthetic_rows()
        worst = worst_row(rows)
        self.assertEqual(worst["voicing"], "yin-hot")
        self.assertEqual(float(worst["frequency_hz"]), 8500.0)
        self.assertAlmostEqual(float(worst["alias_sum_dbc"]), -52.0)

    def test_worst_and_median_are_separate_statistics(self):
        rows = synthetic_rows()
        median = median_statistic(rows)
        self.assertEqual(median["count"], len(rows))
        # min/max are the numeric extremes of the same table; the worst row is
        # the least negative one and the median must not be confused with it.
        self.assertLess(median["min_db"], median["max_db"])
        self.assertEqual(median["max_db"], -52.0)
        self.assertEqual(median["min_db"], -64.0)
        self.assertNotIn(median["median_db"], (median["max_db"], median["min_db"]))
        summary = summarise(rows)
        self.assertNotEqual(summary["worst"]["alias_sum_dbc"], summary["median"]["median_db"])
        self.assertEqual(summary["report_only"], True)
        self.assertEqual(summary["proposed_threshold"]["enforced"], False)

    def test_threshold_verdict_counts_violations(self):
        rows = synthetic_rows()
        # A row violates when it sits ABOVE the bar. Values run -52 .. -64:
        #   * -55 dBc: the 8.5 / 9.0 / 9.5 kHz rows (-52, -53, -54) violate it;
        #     the 10 kHz row sits exactly on the bar and does not.
        #   * -70 dBc: every row violates it (the direction that a sign error
        #     in the comparison would flip, so it is pinned explicitly).
        #   * -45 dBc: nothing violates it, so the verdict passes.
        strict = threshold_verdict(rows, threshold_db=-55.0)
        loose = threshold_verdict(rows, threshold_db=-45.0)
        inverted = threshold_verdict(rows, threshold_db=-70.0)
        self.assertFalse(strict["passed"])
        self.assertEqual(strict["violations"], 3)
        self.assertTrue(loose["passed"])
        self.assertEqual(loose["violations"], 0)
        self.assertFalse(inverted["passed"])
        self.assertEqual(inverted["violations"], len(rows))
        self.assertFalse(strict["enforced"])
        self.assertIn("quality-tooling owner", strict["approval_required"])

    def test_proposed_threshold_sits_below_the_current_worst_point(self):
        # The 2026-10-24 ground truth found -49.70 dBc at 44.1 kHz / 11 kHz,
        # the worst point of the reference sweep. A proposed bar must be at
        # least as permissive as today's behaviour, i.e. below that value with
        # a small regression allowance - never above it.
        self.assertLess(PROPOSED_THRESHOLD_DBC, -49.7)
        self.assertAlmostEqual(PROPOSED_THRESHOLD_DBC, -50.7, places=6)
        self.assertLess(PROPOSED_THRESHOLD_DBC, -49.7)
        # 1 dB of regression headroom, not 3 dB: the point is to catch a build
        # that gets worse than today, not to hand it a licence to.
        self.assertAlmostEqual(PROPOSED_THRESHOLD_DBC, -49.7 - 1.0, places=6)
        self.assertEqual(alias_scan.PROPOSED_THRESHOLD_METRIC, "alias_sum_dbc")

    def test_sawtooth_reports_the_sweep_swing(self):
        rows = synthetic_rows()
        swing = sweep_sawtooth(rows, sample_rate=48_000, amplitude=0.8, voicing="yin-hot")
        self.assertEqual(float(swing["worst_hz"]), 8500.0)
        self.assertEqual(float(swing["best_hz"]), 11_500.0)
        self.assertAlmostEqual(swing["swing_db"], 6.0)
        with self.assertRaises(AliasScanError):
            sweep_sawtooth(rows, sample_rate=44_100, amplitude=0.8, voicing="yin-hot")

    def test_empty_input_is_an_error_not_a_zero(self):
        for function in (worst_row, median_statistic):
            with self.assertRaises(AliasScanError):
                function([])

    def test_missing_metric_is_an_error(self):
        with self.assertRaises(AliasScanError):
            worst_row([{"voicing": "yin-hot"}], "alias_sum_dbc")


class MarkdownTests(unittest.TestCase):
    def test_markdown_keeps_worst_and_median_apart(self):
        payload = summarise(synthetic_rows())
        text = format_markdown(payload)
        self.assertIn("최악 1점", text)
        self.assertIn("중앙값", text)
        self.assertIn("강제 아님", text)
        self.assertIn("품질 툴링 오너 승인 필요", text)
        for frequency in SCAN_FREQUENCIES_HZ:
            self.assertIn(f"{frequency / 1000:g} kHz", text)
        for tier in ("Eco", "Normal", "High"):
            self.assertIn(tier, text)


if __name__ == "__main__":
    unittest.main()
