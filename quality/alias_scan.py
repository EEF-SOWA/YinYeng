"""Windowed frequency-scan alias analyser (tier E tooling, report-only).

Why this exists
---------------
quality_order.py / alias_by_rate.py ask one question: at a fixed 10 kHz probe,
how much folded-harmonic energy does this build emit? They answer it with
sound_review.analyse_alias, a *single-bin* DFT (Goertzel-style
_tone_magnitude) that sums orders 2..32.

That metric cannot see the shape of the alias floor in *input frequency*.
Truncating the folded-harmonic sum at order 32 silently drops every component
above H32, and with a single bin per fold the result depends on whether the
fundamental happened to sit on a bin edge. The 2026-10-24 ground-truth run
(Blackman-Harris, harmonic_limit 128, 48 kHz, yin = 1, amplitude 0.8) found
-52.54 dBc at 9.5 kHz and -57.63 dBc at 10 kHz: a 5 dB sawtooth that the
official gate does not resolve, and the whole-sweep worst point at 44.1 kHz /
11 kHz is -49.70 dBc.

What this module measures instead
---------------------------------
* A 4-term Blackman-Harris window (periodic form, matching the reference
  maths in the exploration scratch /tmp/yinyeng-bins/alias_truth.py). The
  window has -92 dB sidelobes that fall away fast, so a fractional-cycle body
  no longer paints a leakage skirt that reads as alias floor.
* Every folded component of orders 2..harmonic_limit (default 128; this scan
  refuses anything below 64, the repo floor) is scored as a max-peak search
  inside +/- guard_hz around its predicted folded frequency, so an order that
  lands between bins is still counted.
* Two levels per point, and they are not the same metric:

  - alias_sum_dbc: energy sum over the predicted folded components, relative
    to the measured fundamental. This is the number the single-bin gate is
    trying to report; it is only valid for an odd-only (yin) render, whose
    products are the odd orders.
  - max_spur_dbc: the strongest single component anywhere outside the
    harmonic grid, the DC/DC-bleed band, and the top band, including
    frequencies the fold model does not predict. An even-product render
    (yang) folds onto the even harmonics of f0, which the fold model treats as
    legitimate in-band content, so alias_sum_dbc on a yang render
    under-reports. Use max_spur_dbc for those rows.

The official gate is left untouched. This module proposes a threshold
(PROPOSED_THRESHOLD_DBC) that a quality-tooling owner must approve before
anything enforces it (AGENTS.md, CODE_REVIEW.md 5.5 and 6.4).

Usage:
    /usr/local/bin/python3 quality/alias_scan.py \
        --renderer /tmp/q-gate/YinYengQualityRender \
        --json quality/alias_scan/reference/q-gate-2026-10-24.json \
        --markdown quality/alias_scan/reference/q-gate-2026-10-24.md
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
import math
from pathlib import Path
import statistics
import sys
import tempfile

import numpy as np


QUALITY_DIR = Path(__file__).resolve().parent
if str(QUALITY_DIR) not in sys.path:
    sys.path.insert(0, str(QUALITY_DIR))

# The renderer wrapper and the WAV reader already live in sound_review.py, and
# a second invocation pattern would drift from the one the gates use.
from sound_review import _read_mono, _render, analyse_alias  # noqa: E402


TIER_NAMES = ("Eco", "Normal", "High")

#: Host rates the official gate claims to cover (yinyeng_adapter.py declares
#: 44.1 / 48 / 96 / 192 kHz).
HOST_RATES = (44_100, 48_000, 96_000)

#: The working range the 2026-10-24 sweep was built for. 0.5 kHz steps.
SCAN_FREQUENCIES_HZ = tuple(8500.0 + 500.0 * step for step in range(7))  # 8.5..11.5 kHz

#: (label, yin, yang). The two voicings the assignment cares about: the
#: yin-hot floor that owns the worst case, and the shipped default mix.
SCAN_VOICINGS = (
    ("yin-hot", 1.0, 0.0),
    ("balanced", 0.7, 0.5),
)

SCAN_AMPLITUDES = (0.8, 0.4)

#: The official gate's harmonic truncation, kept only so the scan can measure
#: the gap between it and an untruncated view.
OFFICIAL_HARMONIC_LIMIT = 32

#: Truncation floor required of the scan (CODE_REVIEW.md 5.5: the alias metric
#: must not silently drop folded components above the official limit).
MIN_HARMONIC_LIMIT = 64
DEFAULT_HARMONIC_LIMIT = 128

#: Half-width of the peak search around each predicted frequency. Resolves the
#: Blackman-Harris main lobe (4 bins, about 45 Hz on a 1 s body at 44.1 kHz)
#: while staying inside the smallest legitimate harmonic spacing in the sweep.
DEFAULT_GUARD_HZ = 60.0

#: Anything numerically silent is clamped here so a dBc value serialises as a
#: finite double (json allow_nan=False).
DB_FLOOR = -300.0

#: Analysis body/warmup in seconds. The window is specified in time, not in
#: samples, so a 96 kHz render is not measured over half the musical time of a
#: 48 kHz render.
BODY_SECONDS = 1.0
WARMUP_SECONDS = 0.5


class AliasScanError(ValueError):
    """Raised when a scan cannot be run or a measured result is malformed."""


# ---------------------------------------------------------------------------
# Window and spectrum
# ---------------------------------------------------------------------------

def blackman_harris(length: int) -> np.ndarray:
    """4-term Blackman-Harris, periodic form (the reference maths' form).

    theta = 2*pi*k/max(n - 1, 1), keeping the reference guard so a one-sample
    body still evaluates instead of dividing by zero.
    """
    if length <= 0:
        raise AliasScanError("window length must be positive")
    index = np.arange(length, dtype=np.float64)
    theta = 2.0 * np.pi * index / max(length - 1, 1)
    return (
        0.35875
        - 0.48829 * np.cos(theta)
        + 0.14128 * np.cos(2.0 * theta)
        - 0.01168 * np.cos(3.0 * theta)
    )


def amplitude_spectrum(signal: np.ndarray, sample_rate: float) -> tuple[np.ndarray, np.ndarray]:
    """(magnitudes, freqs) of the windowed body, normalised to sine amplitude.

    The 2 / (n * mean(w)) factor makes a pure sine of amplitude A read back as
    A at its peak bin, which is what lets every reported level be divided by
    the measured H1 and come out as dBc.
    """
    body = np.asarray(signal, dtype=np.float64)
    if body.ndim != 1 or body.size < 2:
        raise AliasScanError("analysis body must be a 1-D array of at least two samples")
    if not math.isfinite(sample_rate) or sample_rate <= 0.0:
        raise AliasScanError("sample rate must be positive")
    window = blackman_harris(body.size)
    coherent_gain = float(window.mean())
    if coherent_gain <= 0.0:
        raise AliasScanError("window coherent gain must be positive")
    magnitudes = np.abs(np.fft.rfft(body * window)) * (2.0 / (body.size * coherent_gain))
    freqs = np.fft.rfftfreq(body.size, 1.0 / sample_rate)
    return magnitudes, freqs


def peak_near(
    magnitudes: np.ndarray,
    freqs: np.ndarray,
    frequency_hz: float,
    half_hz: float = DEFAULT_GUARD_HZ,
) -> tuple[float, float]:
    """Largest bin magnitude within +/- half_hz; (0.0, frequency_hz) if empty."""
    if half_hz < 0.0:
        raise AliasScanError("guard width must be non-negative")
    low = int(np.searchsorted(freqs, frequency_hz - half_hz))
    high = int(np.searchsorted(freqs, frequency_hz + half_hz))
    low = max(low, 0)
    high = min(high, int(magnitudes.size))
    if high <= low:
        return 0.0, float(frequency_hz)
    best = low + int(np.argmax(magnitudes[low:high]))
    return float(magnitudes[best]), float(freqs[best])


def folded_frequency(harmonic_hz: float, sample_rate: float) -> float:
    """Frequency an above-Nyquist component folds to (never negative)."""
    if sample_rate <= 0.0:
        raise AliasScanError("sample rate must be positive")
    folded = abs(harmonic_hz) % sample_rate
    return sample_rate - folded if folded > sample_rate * 0.5 else folded


def predicted_alias_folds(
    sample_rate: float,
    frequency_hz: float,
    *,
    harmonic_limit: int = DEFAULT_HARMONIC_LIMIT,
    guard_hz: float = DEFAULT_GUARD_HZ,
    audible_high_hz: float = 20_000.0,
) -> list[dict[str, object]]:
    """The (order, folded Hz) pairs the fold model scores, exclusions applied.

    Excluded on purpose:
      * folds outside the audible band (below 20 Hz, or above
        min(20 kHz, Nyquist - 1 Hz));
      * folds within max(1 Hz, guard_hz / 2) of a legitimate harmonic of the
        probe, which cannot be told apart from that harmonic inside the guard.
        This includes folds onto H1 (see the note in the loop).
    """
    if frequency_hz <= 0.0 or frequency_hz >= sample_rate * 0.5:
        raise AliasScanError("fundamental must be between zero and Nyquist")
    if harmonic_limit < 2:
        raise AliasScanError("harmonic limit must be at least 2")
    audible_high = min(audible_high_hz, sample_rate * 0.5 - 1.0)
    tolerance = max(1.0, guard_hz * 0.5)
    folds: list[dict[str, object]] = []
    seen: set[float] = set()
    for order in range(2, harmonic_limit + 1):
        harmonic_hz = order * frequency_hz
        if harmonic_hz <= sample_rate * 0.5:
            continue
        fold = folded_frequency(harmonic_hz, sample_rate)
        if fold < 20.0 or fold > audible_high:
            continue
        # Odd-only assumption: a component that folds onto H2, H4, ... is
        # indistinguishable from a legitimate even harmonic of the probe for a
        # yin render, which is the voicing this metric is specified for. Rows
        # with yang content are read from max_spur_dbc instead.
        #
        # A fold onto H1 is excluded too, and that is a real blind spot: the
        # component is inaudible (it lands on the tone itself) but it still
        # raises the single-bin gate's number. Keeping it would make the sum
        # meaningless - inside the +/-guard window every bin reported within
        # guard_hz of the fundamental, i.e. 0.00 dBc rather than "the
        # fundamental leaked", which is how an earlier revision of this file
        # produced a table full of 0.00.
        nearest_harmonic = round(fold / frequency_hz)
        if nearest_harmonic >= 1 and abs(fold - nearest_harmonic * frequency_hz) < tolerance:
            continue
        key = round(fold, 3)
        if key in seen:
            continue
        seen.add(key)
        folds.append({"order": order, "fold_hz": fold})
    return folds


#: The harmonic mask is built with one vectorised pass per order, so it must
#: stop somewhere. It stops well above any harmonic still audible at 8.5 kHz
#: (H3 is already 25.5 kHz); a wider cap only wastes passes on empty bands.
_MASK_ORDER_CAP = 32


def spur_band_mask(
    freqs: np.ndarray,
    sample_rate: float,
    fundamental_hz: float,
    *,
    guard_hz: float = DEFAULT_GUARD_HZ,
    audible_high_hz: float = 20_000.0,
) -> np.ndarray:
    """True where a bin may hold an audible alias/spur (NOT legitimate content).

    sample_rate is passed in rather than inferred from freqs[-1]: the last rfft
    bin sits one bin spacing below Nyquist, so inferring it puts the "above the
    audible band" cut just under 20 kHz and every harmonic from 19 kHz up stops
    being masked. A mis-masked fundamental then wins the max-spur search and
    every row reports 0.00 dBc (a silent, plausible-looking failure).
    """
    freqs = np.asarray(freqs, dtype=np.float64)
    if freqs.size == 0:
        return np.zeros(0, dtype=bool)
    if not math.isfinite(sample_rate) or sample_rate <= 0.0:
        raise AliasScanError("sample rate must be positive")
    # In-band means "a listener could hear it". Out-of-band bins (below 20 Hz
    # and above the audible cut) are NOT spur candidates: nothing above 20 kHz
    # is audible, and the reference maths (alias_truth.py) masks them the same
    # way. An earlier revision set them True as well, which made the
    # ultrasonic tail of the Blackman-Harris skirt the largest "spur" and every
    # max_spur_dbc column read about -242 dBc instead of the planted level.
    in_band = (freqs >= 20.0) & (freqs <= audible_high_hz)
    mask = in_band.copy()
    # Harmonics that are still below Nyquist are legitimate in-band content and
    # are cleared; harmonics above Nyquist fold back to real alias floor and
    # stay masked. H1 and H2 are cleared explicitly, and that the fundamental
    # is not a spur is the invariant the tests pin: an earlier revision masked
    # it here and every row silently reported a 0.00 dBc spur at H1.
    for harmonic in (1, 2):
        mask[np.abs(freqs - harmonic * fundamental_hz) <= guard_hz] = False
    order = 3
    while order * fundamental_hz < sample_rate * 0.5:
        mask[np.abs(freqs - order * fundamental_hz) <= guard_hz] = False
        order += 1
    return mask


def dbc(level: float, reference: float) -> float:
    """dB relative to reference, clamped to DB_FLOOR instead of -inf."""
    if reference <= 0.0 or level <= 0.0:
        return DB_FLOOR
    return max(DB_FLOOR, 20.0 * math.log10(level / reference))


def dbfs(level: float) -> float:
    if level <= 0.0:
        return DB_FLOOR
    return max(DB_FLOOR, 20.0 * math.log10(level))


# ---------------------------------------------------------------------------
# Analysis
# ---------------------------------------------------------------------------

def analyse_scan_body(
    body: np.ndarray,
    sample_rate: float,
    frequency_hz: float,
    *,
    harmonic_limit: int = DEFAULT_HARMONIC_LIMIT,
    guard_hz: float = DEFAULT_GUARD_HZ,
) -> dict[str, object]:
    """One analysis of one rendered body at one probe frequency."""
    if harmonic_limit < MIN_HARMONIC_LIMIT:
        raise AliasScanError(
            f"harmonic_limit must be >= {MIN_HARMONIC_LIMIT} for the alias scan "
            f"({harmonic_limit} drops folded components the official gate already misses)"
        )
    magnitudes, freqs = amplitude_spectrum(body, sample_rate)
    h1, h1_hz = peak_near(magnitudes, freqs, frequency_hz, guard_hz)

    folds = predicted_alias_folds(
        sample_rate,
        frequency_hz,
        harmonic_limit=harmonic_limit,
        guard_hz=guard_hz,
    )
    alias_energy = 0.0
    detail: list[dict[str, object]] = []
    for fold in folds:
        magnitude, at_hz = peak_near(magnitudes, freqs, float(fold["fold_hz"]), guard_hz)
        alias_energy += magnitude * magnitude
        detail.append(
            {
                "order": fold["order"],
                "fold_hz": round(float(fold["fold_hz"]), 3),
                "peak_hz": round(at_hz, 3),
                "level_dbc": round(dbc(magnitude, h1), 2),
            }
        )
    detail.sort(key=lambda item: float(item["level_dbc"]), reverse=True)
    alias_sum = math.sqrt(alias_energy)

    mask = spur_band_mask(freqs, float(sample_rate), frequency_hz, guard_hz=guard_hz)
    spur_indices = np.flatnonzero(mask)
    if spur_indices.size:
        best = int(spur_indices[int(np.argmax(magnitudes[spur_indices]))])
        spur_abs, spur_hz = float(magnitudes[best]), float(freqs[best])
    else:
        spur_abs, spur_hz = 0.0, 0.0

    # The official single-bin metric run on the same body, for comparison. It
    # truncates at order 32 and samples one bin per fold, so the difference
    # between its number and alias_sum_dbc is the blind spot this scan exists
    # to expose. It is a report column, never a pass/fail input.
    official = analyse_alias(
        [float(value) for value in np.asarray(body, dtype=np.float64)],
        float(sample_rate),
        float(frequency_hz),
        harmonic_limit=OFFICIAL_HARMONIC_LIMIT,
    )
    scan_level = dbc(alias_sum, h1)

    return {
        "h1_dbfs": round(dbfs(h1), 2),
        "h1_hz": round(h1_hz, 3),
        "bw_hz": round(float(sample_rate) / max(np.asarray(body).size, 1), 3),
        "alias_sum_dbc": round(scan_level, 2),
        "max_spur_dbc": round(dbc(spur_abs, h1), 2),
        "max_spur_hz": round(spur_hz, 3),
        "official_alias_db": round(float(official["alias_db"]), 2),
        "official_minus_scan_db": round(float(official["alias_db"]) - scan_level, 2),
        "alias_components": detail[:6],
    }


def analysis_window(
    sample_rate: int,
    body_seconds: float = BODY_SECONDS,
    warmup_seconds: float = WARMUP_SECONDS,
) -> tuple[int, int]:
    """(warmup, body) sample counts for a window specified in seconds."""
    if sample_rate <= 0:
        raise AliasScanError("sample rate must be positive")
    if body_seconds <= 0.0 or warmup_seconds < 0.0:
        raise AliasScanError("body must be positive and warmup non-negative")
    return int(round(sample_rate * warmup_seconds)), int(round(sample_rate * body_seconds))




# ---------------------------------------------------------------------------
# Sweep
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class ScanPoint:
    label: str
    yin: float
    yang: float
    amplitude: float
    frequency_hz: float
    quality: int
    sample_rate: int


def build_points(
    *,
    frequencies_hz: tuple[float, ...] = SCAN_FREQUENCIES_HZ,
    sample_rates: tuple[int, ...] = HOST_RATES,
    amplitudes: tuple[float, ...] = SCAN_AMPLITUDES,
    tiers: tuple[int, ...] = (0, 1, 2),
    voicings: tuple[tuple[str, float, float], ...] = SCAN_VOICINGS,
) -> list[ScanPoint]:
    """The sweep in a deterministic order (voicing, amp, rate, tier, frequency)."""
    points: list[ScanPoint] = []
    for label, yin, yang in voicings:
        for amplitude in amplitudes:
            for rate in sample_rates:
                for quality in tiers:
                    for frequency_hz in frequencies_hz:
                        points.append(
                            ScanPoint(label, yin, yang, amplitude, frequency_hz, quality, rate)
                        )
    return points


def render_and_measure(
    renderer: Path,
    point: ScanPoint,
    workdir: Path,
    *,
    harmonic_limit: int = DEFAULT_HARMONIC_LIMIT,
    guard_hz: float = DEFAULT_GUARD_HZ,
) -> dict[str, object]:
    """Render one sweep point and return its row."""
    warmup, body = analysis_window(point.sample_rate)
    output = workdir / (
        f"{point.label}-a{point.amplitude:g}-{point.sample_rate}"
        f"-q{point.quality}-f{int(round(point.frequency_hz))}.wav"
    )
    _render(
        renderer,
        output,
        "sine",
        sample_rate=point.sample_rate,
        duration_samples=warmup + body,
        frequency_hz=point.frequency_hz,
        amplitude=point.amplitude,
        yin=point.yin,
        yang=point.yang,
        quality=point.quality,
    )
    try:
        measured_rate, signal = _read_mono(output)
    finally:
        output.unlink(missing_ok=True)
    if int(measured_rate) != point.sample_rate:
        raise AliasScanError(
            f"renderer returned {measured_rate} Hz for a {point.sample_rate} Hz request"
        )
    segment = np.asarray(signal[warmup:warmup + body], dtype=np.float64)
    if segment.size < 2:
        raise AliasScanError("render is shorter than the warmup plus body")
    row: dict[str, object] = {
        "voicing": point.label,
        "yin": point.yin,
        "yang": point.yang,
        "amplitude": point.amplitude,
        "frequency_hz": point.frequency_hz,
        "quality": point.quality,
        "tier": TIER_NAMES[point.quality],
        "sample_rate": point.sample_rate,
    }
    row.update(
        analyse_scan_body(
            segment,
            float(measured_rate),
            point.frequency_hz,
            harmonic_limit=harmonic_limit,
            guard_hz=guard_hz,
        )
    )
    return row


def measure_scan(
    renderer: Path,
    *,
    points: list[ScanPoint] | None = None,
    harmonic_limit: int = DEFAULT_HARMONIC_LIMIT,
    guard_hz: float = DEFAULT_GUARD_HZ,
    progress: bool = False,
) -> list[dict[str, object]]:
    """Render and measure every point; returns one row per point."""
    renderer = Path(renderer)
    if not renderer.is_file():
        raise AliasScanError(f"renderer is missing: {renderer}")
    if harmonic_limit < MIN_HARMONIC_LIMIT:
        raise AliasScanError(f"harmonic_limit must be >= {MIN_HARMONIC_LIMIT}")
    selected = list(points) if points is not None else build_points()
    rows: list[dict[str, object]] = []
    with tempfile.TemporaryDirectory(prefix="yinyeng-alias-scan-") as temporary:
        workdir = Path(temporary)
        for index, point in enumerate(selected, start=1):
            row = render_and_measure(
                renderer,
                point,
                workdir,
                harmonic_limit=harmonic_limit,
                guard_hz=guard_hz,
            )
            rows.append(row)
            if progress:
                print(
                    f"[{index:4d}/{len(selected)}] {row['voicing']:9s} a{row['amplitude']}"
                    f" {row['sample_rate']} q{row['quality']}"
                    f" {row['frequency_hz'] / 1000:4.1f} kHz"
                    f"  alias {row['alias_sum_dbc']:8.2f}"
                    f"  spur {row['max_spur_dbc']:8.2f}",
                    file=sys.stderr,
                    flush=True,
                )
    return rows


# ---------------------------------------------------------------------------
# Statistics and the proposed threshold
# ---------------------------------------------------------------------------

#: PROPOSED, NOT ENFORCED. See the rationale in
#: docs/validation/2026-10-24-alias-frequency-scan/REPORT.md.
#:
#: The official gate never fails on alias absolute level except through the
#: yin-hot floor (quality_order.py YIN_HOT_TARGET_DB = -60.0, measured at the
#: single 10 kHz probe). The 2026-10-24 ground truth shows the 10 kHz point is
#: not the worst point: -52.54 dBc at 48 kHz / 9.5 kHz and -49.70 dBc at
#: 44.1 kHz / 11 kHz. A frequency-scan gate added later has to sit at or below
#: that floor, or it would pass a build that is worse than today's.
#: PROPOSED_THRESHOLD_DBC is therefore the current worst point minus 1 dB of
#: regression headroom on the rate that carries it.
PROPOSED_WORST_REFERENCE_DBC = -49.7
THRESHOLD_HEADROOM_DB = 1.0
PROPOSED_THRESHOLD_DBC = PROPOSED_WORST_REFERENCE_DBC - THRESHOLD_HEADROOM_DB  # -50.7
PROPOSED_THRESHOLD_METRIC = "alias_sum_dbc"
PROPOSED_THRESHOLD_APPROVAL = (
    "quality-tooling owner (CODEOWNERS /quality/ @seeeungha) per AGENTS.md and "
    "CODE_REVIEW.md 5.5 + 6.4 - thresholds cannot change without that approval"
)


def worst_row(
    rows: list[dict[str, object]], metric: str = PROPOSED_THRESHOLD_METRIC
) -> dict[str, object]:
    """The row with the highest (least negative) value of metric."""
    if not rows:
        raise AliasScanError("no rows to rank")
    if any(metric not in row for row in rows):
        raise AliasScanError(f"metric {metric!r} missing from the measured rows")
    # More negative is cleaner, so the worst row is the maximum.
    return max(rows, key=lambda row: float(row[metric]))


def median_statistic(
    rows: list[dict[str, object]], metric: str = PROPOSED_THRESHOLD_METRIC
) -> dict[str, object]:
    """Median of metric in its own structure, never mixed with the worst row."""
    if not rows:
        raise AliasScanError("no rows to summarise")
    values = [float(row[metric]) for row in rows]
    return {
        "metric": metric,
        "count": len(values),
        "median_db": round(statistics.median(values), 2),
        "min_db": round(min(values), 2),
        "max_db": round(max(values), 2),
    }


def threshold_verdict(
    rows: list[dict[str, object]],
    threshold_db: float = PROPOSED_THRESHOLD_DBC,
    metric: str = PROPOSED_THRESHOLD_METRIC,
) -> dict[str, object]:
    """Advisory-only evaluation; the caller decides whether to enforce it.

    A row violates when its level is ABOVE the bar (closer to 0 dBc). The
    comparison is materialised with bool() on purpose: inside a loop that is
    easy to read past, and the direction is the whole meaning of the verdict.
    """
    violations = [row for row in rows if bool(float(row[metric]) > threshold_db)]
    return {
        "threshold_dbc": threshold_db,
        "metric": metric,
        # Explicitly false: this report-only builder may not gate anything.
        "enforced": False,
        "violations": len(violations),
        "passed": not violations,
        "approval_required": PROPOSED_THRESHOLD_APPROVAL,
    }


def sweep_sawtooth(
    rows: list[dict[str, object]],
    *,
    sample_rate: int,
    amplitude: float,
    voicing: str,
    quality: int | None = None,
    metric: str = PROPOSED_THRESHOLD_METRIC,
) -> dict[str, object]:
    """Peak-to-peak swing of metric across the frequency sweep.

    This is the effect a single 10 kHz probe cannot resolve: choosing one probe
    frequency reports one point of this swing as if it were the floor.
    """
    series: dict[float, list[float]] = {}
    for row in rows:
        if (
            int(row["sample_rate"]) == sample_rate
            and float(row["amplitude"]) == amplitude
            and str(row["voicing"]) == voicing
            and (quality is None or int(row["quality"]) == quality)
        ):
            series.setdefault(float(row["frequency_hz"]), []).append(float(row[metric]))
    if not series:
        raise AliasScanError("no rows matched the sweep selector")
    aggregated = {frequency: statistics.median(values) for frequency, values in series.items()}
    worst_hz = max(aggregated, key=lambda frequency: aggregated[frequency])
    best_hz = min(aggregated, key=lambda frequency: aggregated[frequency])
    return {
        "sample_rate": sample_rate,
        "amplitude": amplitude,
        "voicing": voicing,
        "quality": quality,
        "worst_hz": worst_hz,
        "worst_db": round(aggregated[worst_hz], 2),
        "best_hz": best_hz,
        "best_db": round(aggregated[best_hz], 2),
        "swing_db": round(aggregated[worst_hz] - aggregated[best_hz], 2),
    }


WORST_FIELDS = (
    "voicing",
    "yin",
    "yang",
    "amplitude",
    "frequency_hz",
    "quality",
    "tier",
    "sample_rate",
    "alias_sum_dbc",
    "max_spur_dbc",
    "max_spur_hz",
    "official_alias_db",
    "official_minus_scan_db",
    "h1_dbfs",
)


def summarise(
    rows: list[dict[str, object]],
    *,
    threshold_db: float = PROPOSED_THRESHOLD_DBC,
    harmonic_limit: int = DEFAULT_HARMONIC_LIMIT,
    guard_hz: float = DEFAULT_GUARD_HZ,
    frequencies_hz: tuple[float, ...] = SCAN_FREQUENCIES_HZ,
    sample_rates: tuple[int, ...] = HOST_RATES,
    amplitudes: tuple[float, ...] = SCAN_AMPLITUDES,
    voicings: tuple[tuple[str, float, float], ...] = SCAN_VOICINGS,
) -> dict[str, object]:
    """The JSON payload: rows plus separately-kept statistics."""
    worst = worst_row(rows)
    spur_worst = worst_row(rows, "max_spur_dbc")
    return {
        "generated_by": "quality/alias_scan.py",
        "report_only": True,
        "harmonic_limit": harmonic_limit,
        "official_harmonic_limit": OFFICIAL_HARMONIC_LIMIT,
        "guard_hz": guard_hz,
        "body_seconds": BODY_SECONDS,
        "warmup_seconds": WARMUP_SECONDS,
        "frequencies_hz": list(frequencies_hz),
        "sample_rates": list(sample_rates),
        "amplitudes": list(amplitudes),
        "voicings": {label: [yin, yang] for label, yin, yang in voicings},
        "tiers": {str(index): name for index, name in enumerate(TIER_NAMES)},
        "median": median_statistic(rows),
        "worst": {key: worst[key] for key in WORST_FIELDS},
        "worst_spur": {key: spur_worst[key] for key in WORST_FIELDS},
        "sawtooth": [
            entry
            for entry in (
                _sawtooth_or_none(rows, rate) for rate in sample_rates
            )
            if entry is not None
        ],
        "proposed_threshold": threshold_verdict(rows, threshold_db),
        "rows": rows,
    }


def _sawtooth_or_none(rows: list[dict[str, object]], rate: int) -> dict[str, object] | None:
    """yin-hot / amp 0.8 / High swing for one rate, or None if unswept.

    A partial sweep (one tier, one amplitude) is a legitimate invocation, and
    the summary must not invent or crash on the missing series.
    """
    try:
        return sweep_sawtooth(rows, sample_rate=rate, amplitude=0.8, voicing="yin-hot", quality=2)
    except AliasScanError:
        return None


def write_json(payload: dict[str, object], path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(
        json.dumps(payload, indent=2, sort_keys=True, allow_nan=False) + "\n",
        encoding="utf-8",
    )


# ---------------------------------------------------------------------------
# Markdown
# ---------------------------------------------------------------------------

def _cell(row: dict[str, object], metric: str) -> str:
    return f"{float(row[metric]):.2f}"


def format_markdown(payload: dict[str, object], *, title: str | None = None) -> str:
    """Human-readable report: one section per (voicing, amplitude, rate)."""
    rows = payload["rows"]
    assert isinstance(rows, list)
    worst = payload["worst"]
    spur_worst = payload["worst_spur"]
    median = payload["median"]
    proposed = payload["proposed_threshold"]
    assert isinstance(worst, dict) and isinstance(median, dict)
    assert isinstance(proposed, dict) and isinstance(spur_worst, dict)
    lines: list[str] = []
    lines.append(f"# {title or 'Alias 주파수 스캔 (report-only)'}")
    lines.append("")
    lines.append(
        "4-term Blackman-Harris 창, harmonic_limit "
        f"{payload['harmonic_limit']} (공식 게이트는 {payload['official_harmonic_limit']}), "
        f"guard +/-{payload['guard_hz']:g} Hz. 값은 H1 대비 dBc이며 음수가 더 깨끗하다."
    )
    lines.append("")
    lines.append("## 요약")
    lines.append("")
    lines.append(
        f"- 최악 1점 (alias_sum_dbc): {worst['voicing']} / amp {worst['amplitude']} / "
        f"{worst['frequency_hz'] / 1000:g} kHz / {worst['sample_rate']} Hz / {worst['tier']} "
        f"-> **{worst['alias_sum_dbc']:.2f} dBc** "
        f"(max_spur {worst['max_spur_dbc']:.2f} dBc)"
    )
    lines.append(
        f"- 최악 1점 (max_spur_dbc, 짝수 산물 포함): {spur_worst['voicing']} / "
        f"amp {spur_worst['amplitude']} / {spur_worst['frequency_hz'] / 1000:g} kHz / "
        f"{spur_worst['sample_rate']} Hz / {spur_worst['tier']} -> "
        f"**{spur_worst['max_spur_dbc']:.2f} dBc** @ {spur_worst['max_spur_hz']:.0f} Hz"
    )
    lines.append(
        f"- 중앙값 (별도 통계, 최악값과 같은 표에 섞지 않음): {median['median_db']:.2f} dBc, "
        f"범위 {median['max_db']:.2f} ~ {median['min_db']:.2f} dBc, n={median['count']}"
    )
    lines.append(
        f"- 제안 임계값 {proposed['threshold_dbc']:.1f} dBc ({proposed['metric']}) - "
        f"**강제 아님(report-only)**, 위반 {proposed['violations']}건, "
        "품질 툴링 오너 승인 필요"
    )
    lines.append("")
    lines.append("## 주파수 스윕 톱니 (yin-hot, amp 0.8, High)")
    lines.append("")
    lines.append("| 호스트 레이트 | 최악 주파수 | 최악 dBc | 최선 주파수 | 최선 dBc | 스윙 |")
    lines.append("|---:|---:|---:|---:|---:|---:|")
    for entry in payload["sawtooth"]:
        assert isinstance(entry, dict)
        lines.append(
            f"| {entry['sample_rate']} | {entry['worst_hz'] / 1000:g} kHz "
            f"| {entry['worst_db']:.2f} | {entry['best_hz'] / 1000:g} kHz "
            f"| {entry['best_db']:.2f} | {entry['swing_db']:.2f} dB |"
        )
    lines.append("")
    for voicing in sorted({str(row["voicing"]) for row in rows}):
        for amplitude in sorted({float(row["amplitude"]) for row in rows}, reverse=True):
            for rate in sorted({int(row["sample_rate"]) for row in rows}):
                subset = [
                    row
                    for row in rows
                    if str(row["voicing"]) == voicing
                    and float(row["amplitude"]) == amplitude
                    and int(row["sample_rate"]) == rate
                ]
                if not subset:
                    continue
                lines.append(f"### {voicing} / amp {amplitude} / {rate} Hz")
                lines.append("")
                frequencies = sorted({float(row["frequency_hz"]) for row in subset})
                header = "| tier | " + " | ".join(f"{hz / 1000:g} kHz" for hz in frequencies) + " |"
                divider = "|---|" + "---:|" * len(frequencies)
                lines.append(header)
                lines.append(divider)
                for quality, tier in enumerate(TIER_NAMES):
                    alias_cells = []
                    spur_cells = []
                    for frequency in frequencies:
                        match = [
                            row
                            for row in subset
                            if int(row["quality"]) == quality
                            and float(row["frequency_hz"]) == frequency
                        ]
                        alias_cells.append(_cell(match[0], "alias_sum_dbc") if match else "-")
                        spur_cells.append(_cell(match[0], "max_spur_dbc") if match else "-")
                    lines.append(f"| {tier} | " + " | ".join(alias_cells) + " |")
                    lines.append(f"| {tier} (max_spur) | " + " | ".join(spur_cells) + " |")
                lines.append("")
    return "\n".join(lines).rstrip() + "\n"


# ---------------------------------------------------------------------------
# CLI
# ---------------------------------------------------------------------------

def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--renderer", required=True, type=Path)
    parser.add_argument("--json", type=Path, help="write the JSON payload here")
    parser.add_argument("--markdown", type=Path, help="write the Markdown report here")
    parser.add_argument("--harmonic-limit", type=int, default=DEFAULT_HARMONIC_LIMIT)
    parser.add_argument("--guard-hz", type=float, default=DEFAULT_GUARD_HZ)
    parser.add_argument(
        "--rates",
        default=",".join(str(rate) for rate in HOST_RATES),
        help="comma-separated host sample rates",
    )
    parser.add_argument(
        "--frequencies",
        default=None,
        help="comma-separated probe frequencies in Hz (default 8.5..11.5 kHz)",
    )
    parser.add_argument("--amps", default=",".join(f"{amp:g}" for amp in SCAN_AMPLITUDES))
    parser.add_argument(
        "--threshold-db",
        type=float,
        default=PROPOSED_THRESHOLD_DBC,
        help="advisory only; never fails the run",
    )
    parser.add_argument("--progress", action="store_true")
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    renderer = args.renderer.expanduser().resolve()
    frequencies = (
        tuple(float(value) for value in args.frequencies.split(","))
        if args.frequencies
        else SCAN_FREQUENCIES_HZ
    )
    rates = tuple(int(value) for value in args.rates.split(","))
    amplitudes = tuple(float(value) for value in args.amps.split(","))
    points = build_points(
        frequencies_hz=frequencies,
        sample_rates=rates,
        amplitudes=amplitudes,
    )
    try:
        rows = measure_scan(
            renderer,
            points=points,
            harmonic_limit=args.harmonic_limit,
            guard_hz=args.guard_hz,
            progress=args.progress,
        )
    except AliasScanError as error:
        print(f"alias_scan: {error}", file=sys.stderr)
        return 2
    payload = summarise(
        rows,
        threshold_db=args.threshold_db,
        harmonic_limit=args.harmonic_limit,
        guard_hz=args.guard_hz,
        frequencies_hz=frequencies,
        sample_rates=rates,
        amplitudes=amplitudes,
    )
    if args.json:
        write_json(payload, args.json.expanduser())
    if args.markdown:
        markdown = args.markdown.expanduser()
        markdown.parent.mkdir(parents=True, exist_ok=True)
        markdown.write_text(format_markdown(payload), encoding="utf-8")
    if not args.json and not args.markdown:
        print(format_markdown(payload))
    # Report-only: a threshold violation is data for the owner's decision, not
    # a failure of this tool. The exit status reports only tool errors.
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
