"""Small renderer-backed regression gate for Eco/Normal/High alias ordering."""

from __future__ import annotations

import argparse
import json
import sys
from math import gcd
from pathlib import Path
import statistics
import tempfile

from sound_review import _read_mono, _render, analyse_alias


QUALITY_CASES = (
    ("yin-medium", 1.0, 0.0, 0.4),
    ("yin-hot", 1.0, 0.0, 0.8),
    ("yang-medium", 0.0, 1.0, 0.4),
    ("yang-hot", 0.0, 1.0, 0.8),
    ("balanced-medium", 0.7, 0.5, 0.4),
    ("balanced-hot", 0.7, 0.5, 0.8),
)
FREQUENCY_HZ = 10_000.0
SAMPLE_RATE = 48_000
DURATION_SAMPLES = 16_384
WARMUP_SAMPLES = 4_096
# Fold orders scanned by the default gate. Every measurement before
# 2026-10-24 used 32, which is a *lower bound* on the audible alias floor, not
# the floor: a 44.1 kHz 16x path samples at 705.6 kHz, so a 10 kHz tone's H69
# folds to 15.6 kHz and H33-H69 carry real energy that this scan never looks
# at. Measured 2026-10-24: 44.1 kHz High read -99.24 dB at 32 orders and
# -65.27 dB at 256, while a broadband residual agreed with 256.
#
# 256 is where the sum converges (128 and 512 differ by <= 0.15 dB on the
# swept cases). The default stays at the historic 32 so the committed
# regression floors still describe the numbers they were measured with;
# switching it is a re-baselining decision for the quality-tooling owner.
HARMONIC_LIMIT = 32
CONVERGED_HARMONIC_LIMIT = 256
# Body length used when the caller asks for a settled measurement. The
# historical window starts 4096 samples in, which is still inside the 16x
# path's startup transient: at 44.1 kHz the analysed body holds an H1 skirt at
# -33.6 dBc and the tier ordering inverts (High reads 18 dB worse than it does
# once the path settles). See docs/validation/2026-10-24-high-16x-alias.
SETTLED_BODY_SECONDS = 0.25
# `analyse_alias` measures single bins with no window function, so the analysed
# body must hold a whole number of fundamental cycles. A fractional cycle count
# leaks the fundamental into its neighbours as a symmetric skirt that the alias
# scan happily counts. At 48 kHz the 12288-sample body is exactly 2560 cycles,
# so this gate was correct by luck; at 44.1 kHz the same body is 2786.395
# cycles and every one of the six cases collapsed to the same -50.2 dB,
# destroying both the absolute value and the tier ordering. Snap the body down
# to a whole number of periods instead. The snapping depends on the probe tone,
# so the tone cannot be a module constant here: a 10 kHz window used for a 5 kHz
# probe is off by 2560 cycles and its leakage looks exactly like alias.
def analysis_window(
    sample_rate: int,
    duration_samples: int,
    warmup_samples: int,
    frequency_hz: float = FREQUENCY_HZ,
    settle_seconds: float | None = None,
) -> tuple[int, int]:
    """(warmup, body) with a body that holds whole fundamental cycles."""
    if sample_rate <= 0:
        raise ValueError("sample rate must be positive")
    if settle_seconds is not None:
        if settle_seconds < 0.0:
            raise ValueError("settle time must not be negative")
        warmup_samples = int(round(sample_rate * settle_seconds))
        duration_samples = warmup_samples + int(round(sample_rate * SETTLED_BODY_SECONDS))
    if warmup_samples < 0 or duration_samples <= warmup_samples:
        raise ValueError("analysis window is empty")
    rate = int(round(sample_rate))
    tone = int(round(frequency_hz))
    if tone <= 0:
        raise ValueError("probe frequency must be positive")
    period = rate // gcd(rate, tone)
    body = duration_samples - warmup_samples
    snapped = (body // period) * period
    if snapped <= 0:
        raise ValueError(
            f"{body} samples hold less than one {tone} Hz period at {rate} Hz"
        )
    return warmup_samples, snapped
# The metric is the summed folded-harmonic energy over orders 2..32, with all
# legitimate in-band harmonics excluded. Eco and Normal now share 4x internal
# processing; their intended distinction is the Eco filter bank's lower CPU
# cost, not a large alias gap. Keep the accepted median envelope bounded while
# retaining a strict High-vs-Normal regression guard.
#
# Two different contracts live here and they must not be merged:
#   * MIN_NORMAL_IMPROVEMENT_DB is the original one: Normal has to be at least
#     this much cleaner than Eco, because the whole point of the higher tier is
#     a better render. `normal > eco - 2.0` fails.
#   * MAX_NORMAL_REGRESSION_DB is the looser envelope the 2026-10-23 round
#     adopted after Eco and Normal came to share 4x internal processing: the
#     tier distinction is CPU, not alias, so only a large reversal is a bug.
#     `normal > eco + 1.0` fails.
# The gate applies the stricter of whichever the caller asks for.
MIN_NORMAL_IMPROVEMENT_DB = 2.0
MAX_NORMAL_REGRESSION_DB = 1.0
HIGH_VS_NORMAL_TOLERANCE_DB = 1.0

# The six-case median above answers "is the middle of the working range clean".
# It does not answer "how bad is the product at its worst", and yin-hot sits
# 16 dB below the median at every host rate, so a median-only gate cannot see
# the floor regress. TOP-TIER-SOUND-PROGRAM.md T3 makes the worst case its own
# criterion; measure it on the same protocol so the two numbers stay
# comparable (same probe, same sample rate, same window).
#
# Absolute bar, not a baseline: -60 dB is the T3 target agreed for the release
# claim. Measured 2026-10-23 at 48 kHz: Eco -57.29 / Normal -57.27 /
# High -59.92. So this gate is RED today by design - it records the gap T3
# describes instead of hiding it inside a median.
YIN_HOT_CASE = "yin-hot"
YIN_HOT_TARGET_DB = -60.0

# Regression bar: yin-hot must not get worse than the measured baseline, and
# both the baseline and the tier that carries it are per host rate. The floor
# does not follow the median - it gets *worse* as the rate rises while the
# six-case median gets better, because the folded components are high-order
# harmonics landing under an oversampling Nyquist that does not move with the
# host rate (docs/validation/2026-10-23-yin-hot-experiments/).
#
# The bound applies to the worst tier at that rate, which is what ships in the
# default (Eco) profile, plus 1 dB of headroom. Measured 2026-10-23:
#
#   rate     Eco      Normal   High     worst    bound
#   44100   -57.16   -57.16   -62.79   -57.16   -56.1
#   48000   -57.29   -57.27   -59.92   -57.27   -56.2
#   96000   -55.01   -55.61   -54.10   -54.10   -53.0
#   192000  -61.44   -61.44   -61.44   -61.44   -60.4   (tiers converge)
#
# Alias values are negative and more negative is cleaner, so "worse" means a
# value above the bound.
YIN_HOT_REGRESSION_DB_BY_RATE: dict[int, float] = {
    44_100: -56.1,
    48_000: -56.2,
    96_000: -53.0,
    192_000: -60.4,
}
# Rates outside the swept set fall back to the loosest bound rather than
# guessing an interpolation the sweep never justified.
YIN_HOT_REGRESSION_DB = -53.0


def assert_quality_order(
    medians: dict[int, float],
    *,
    max_normal_regression_db: float = MAX_NORMAL_REGRESSION_DB,
    high_vs_normal_tolerance_db: float = HIGH_VS_NORMAL_TOLERANCE_DB,
    require_normal_improvement: bool = False,
    min_normal_improvement_db: float = MIN_NORMAL_IMPROVEMENT_DB,
) -> None:
    """Tier ordering guard.

    Two Normal-vs-Eco contracts apply depending on what the caller is asking:

    * default (regression mode) - the 2026-10-23 envelope. Eco and Normal share
      4x internal processing, so their intended difference is CPU cost, not
      alias. Fail only when Normal is materially worse: ``normal > eco + 1.0``.
    * ``require_normal_improvement=True`` - the original contract, still the
      right check when the question is "does the tier ladder deliver a cleaner
      render": ``normal > eco - 2.0`` fails.

    Alias values are negative and more negative is cleaner, so these are plain
    dB comparisons. Do not reach for abs(): -79.9 dB is 1.9 dB *worse* than
    -78.0 dB even though its magnitude is larger.
    """
    eco = medians[0]
    normal = medians[1]
    high = medians[2]
    if require_normal_improvement:
        if normal > eco - min_normal_improvement_db:
            raise ValueError(
                f"Normal alias median {normal:.2f} dB did not improve over Eco "
                f"{eco:.2f} dB by {min_normal_improvement_db:.2f} dB"
            )
    elif normal > eco + max_normal_regression_db:
        raise ValueError(
            f"Normal alias median {normal:.2f} dB regressed from Eco {eco:.2f} dB "
            f"by more than {max_normal_regression_db:.2f} dB"
        )
    if high > normal + high_vs_normal_tolerance_db:
        raise ValueError(
            f"High alias median {high:.2f} dB was more than "
            f"{high_vs_normal_tolerance_db:.2f} dB worse than Normal {normal:.2f} dB"
        )


def measure_quality_cases(
    renderer: Path,
    sample_rate: int = SAMPLE_RATE,
    max_alias_hz: float | None = None,
    harmonic_limit: int = HARMONIC_LIMIT,
    settle_seconds: float | None = None,
) -> list[dict[str, object]]:
    """One row per (case, tier): the raw alias measurement, unaggregated.

    The median and the worst case are two statistics of the same rows. Keeping
    the rows lets both gates read the same run, so a tier can never look fine
    by one statistic and broken by the other due to a re-measure.
    """
    warmup, body = analysis_window(
        sample_rate, DURATION_SAMPLES, WARMUP_SAMPLES, settle_seconds=settle_seconds
    )
    rows: list[dict[str, object]] = []
    with tempfile.TemporaryDirectory(prefix="yinyeng-quality-order-") as temporary:
        root = Path(temporary)
        for quality in (0, 1, 2):
            for label, yin, yang, amplitude in QUALITY_CASES:
                output = root / f"{label}-q{quality}.wav"
                _render(
                    renderer,
                    output,
                    "sine",
                    sample_rate=sample_rate,
                    duration_samples=warmup + body,
                    frequency_hz=FREQUENCY_HZ,
                    amplitude=amplitude,
                    yin=yin,
                    yang=yang,
                    quality=quality,
                )
                measured_rate, signal = _read_mono(output)
                rows.append(
                    {
                        "case": label,
                        "quality": quality,
                        "alias_db": analyse_alias(
                            signal[warmup:warmup + body],
                            measured_rate,
                            FREQUENCY_HZ,
                            max_alias_hz=max_alias_hz,
                            harmonic_limit=harmonic_limit,
                        )["alias_db"],
                    }
                )
    return rows


def medians_from_rows(rows: list[dict[str, object]]) -> dict[int, float]:
    grouped: dict[int, list[float]] = {0: [], 1: [], 2: []}
    for row in rows:
        grouped[int(row["quality"])].append(float(row["alias_db"]))
    return {quality: statistics.median(values) for quality, values in grouped.items()}


def worst_from_rows(rows: list[dict[str, object]]) -> dict[str, object]:
    """The single worst case over every case and tier, with its provenance.

    Reported separately from the medians on purpose: the program document's
    measurement rules forbid putting a median and a worst value in one table
    because that is how the 2026-10-23 handoff invented a sample-rate trend.
    """
    # More negative is cleaner, so the worst case is the largest alias value.
    worst = max(rows, key=lambda row: float(row["alias_db"]))
    return {
        "case": worst["case"],
        "quality": worst["quality"],
        "alias_db": float(worst["alias_db"]),
    }


def yin_hot_from_rows(rows: list[dict[str, object]]) -> dict[int, float]:
    return {
        int(row["quality"]): float(row["alias_db"])
        for row in rows
        if row["case"] == YIN_HOT_CASE
    }


def measure_quality_order(
    renderer: Path,
    sample_rate: int = SAMPLE_RATE,
    max_alias_hz: float | None = None,
    harmonic_limit: int = HARMONIC_LIMIT,
    settle_seconds: float | None = None,
) -> dict[int, float]:
    return medians_from_rows(
        measure_quality_cases(
            renderer, sample_rate, max_alias_hz, harmonic_limit, settle_seconds
        )
    )


def yin_hot_regression_bound(sample_rate: int) -> float:
    """The yin-hot regression bound for a host rate."""
    return YIN_HOT_REGRESSION_DB_BY_RATE.get(int(round(sample_rate)), YIN_HOT_REGRESSION_DB)


def assert_yin_hot_floor(
    by_quality: dict[int, float],
    *,
    target_db: float = YIN_HOT_TARGET_DB,
    regression_db: float = YIN_HOT_REGRESSION_DB,
    sample_rate: int | None = None,
) -> None:
    """Guard the product floor, which the median cannot see.

    Two checks with different jobs:

    * ``regression_db`` is a hard failure. Dropping below it means this build
      made yin-hot worse than the sound review baseline, which is a defect
      regardless of where the release claim stands.
    * ``target_db`` is the T3 target. It is reported, and when ``--enforce-target``
      is passed it also fails. The default leaves it advisory so the shared
      CTest entry keeps testing the exact same thing it did before this gate
      existed while the program document's T3 work is still open.
    """
    if sample_rate is not None:
        regression_db = yin_hot_regression_bound(sample_rate)
    missing = sorted(set((0, 1, 2)) - set(by_quality))
    if missing:
        raise ValueError(f"yin-hot measurement missing for quality tiers {missing}")
    # More negative is cleaner, so "worst" is the largest value, not the smallest.
    worst_quality = max(by_quality, key=lambda quality: by_quality[quality])
    worst_db = by_quality[worst_quality]
    if worst_db > regression_db:
        raise ValueError(
            f"yin-hot alias {worst_db:.2f} dB (quality {worst_quality}"
            + (f", {sample_rate} Hz" if sample_rate is not None else "")
            + f") is worse than the {regression_db:.2f} dB floor of the "
            f"2026-10-23 baseline"
        )


def yin_hot_target_met(
    by_quality: dict[int, float], *, target_db: float = YIN_HOT_TARGET_DB
) -> bool:
    return all(value <= target_db for value in by_quality.values())


def format_report(
    rows: list[dict[str, object]],
    sample_rate: int,
    max_alias_hz: float | None = None,
    harmonic_limit: int = HARMONIC_LIMIT,
    settle_seconds: float | None = None,
) -> str:
    medians = medians_from_rows(rows)
    worst = worst_from_rows(rows)
    yin_hot = yin_hot_from_rows(rows)
    band = f"below {max_alias_hz / 1000:g} kHz" if max_alias_hz is not None else "to host Nyquist"
    window = f", settled {settle_seconds:g} s" if settle_seconds is not None else ""
    lines = [
        f"quality-order @ {sample_rate} Hz "
        f"(alias of a {FREQUENCY_HZ / 1000:g} kHz tone {band}, "
        f"H2-H{harmonic_limit}{window}, more negative is cleaner)",
        "",
        "median over the six cases",
        f"  Eco    {medians[0]:8.2f} dB",
        f"  Normal {medians[1]:8.2f} dB",
        f"  High   {medians[2]:8.2f} dB",
        "",
        "worst single case (reported separately, never mixed into the medians)",
        f"  {worst['case']} q{worst['quality']}   {worst['alias_db']:8.2f} dB",
        "",
        f"{YIN_HOT_CASE} floor, target {YIN_HOT_TARGET_DB:.1f} dB",
    ]
    for quality, value in sorted(yin_hot.items()):
        mark = "met" if value <= YIN_HOT_TARGET_DB else "MISS"
        lines.append(f"  q{quality}     {value:8.2f} dB  {mark}")
    return "\n".join(lines)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", required=True, type=Path)
    parser.add_argument("--sample-rate", type=int, default=SAMPLE_RATE,
                        help="host sample rate (default 48000)")
    parser.add_argument("--json", action="store_true",
                        help="emit the measurements as JSON instead of text")
    parser.add_argument("--enforce-target", action="store_true",
                        help="also fail when the yin-hot floor misses the T3 target "
                             "(off by default while T3 is an open program item)")
    parser.add_argument("--max-alias-hz", type=float, default=None,
                        help="count only folds below this frequency; the audible-band "
                             "T3 readout uses 20000. Full-band numbers keep the default")
    parser.add_argument("--harmonic-limit", type=int, default=HARMONIC_LIMIT,
                        help=f"highest folded harmonic order to scan (default {HARMONIC_LIMIT}). "
                             f"The scan is a lower bound: oversampled paths fold orders far "
                             f"above 32, so {CONVERGED_HARMONIC_LIMIT} is the converged readout")
    parser.add_argument("--settle-seconds", type=float, default=None,
                        help="measure after this much lead-in instead of the historical "
                             "4096-sample warm-up, which is still inside the 16x startup "
                             "transient. T3-style sustained readings use 2.0")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    renderer = args.renderer.resolve()
    if not renderer.is_file():
        raise ValueError(f"renderer is missing: {renderer}")
    if args.harmonic_limit < 2:
        raise ValueError("harmonic limit must be at least 2")
    rows = measure_quality_cases(
        renderer,
        args.sample_rate,
        args.max_alias_hz,
        args.harmonic_limit,
        args.settle_seconds,
    )
    medians = medians_from_rows(rows)
    yin_hot = yin_hot_from_rows(rows)
    target_met = yin_hot_target_met(yin_hot)
    # Print first, assert after: when a gate fails the numbers are exactly what
    # the reviewer needs, and losing them to a traceback wastes the render.
    if args.json:
        print(json.dumps(
            {
                "sample_rate": args.sample_rate,
                "frequency_hz": FREQUENCY_HZ,
                "max_alias_hz": args.max_alias_hz,
                "harmonic_limit": args.harmonic_limit,
                "settle_seconds": args.settle_seconds,
                "medians_db": {str(k): v for k, v in medians.items()},
                "worst": worst_from_rows(rows),
                "yin_hot_db": {str(k): v for k, v in yin_hot.items()},
                "yin_hot_target_db": YIN_HOT_TARGET_DB,
                "yin_hot_target_met": target_met,
            },
            indent=2,
            sort_keys=True,
        ))
    else:
        print(format_report(
            rows, args.sample_rate, args.max_alias_hz, args.harmonic_limit, args.settle_seconds
        ))
    sys.stdout.flush()
    # Tier ordering first: a broken ordering makes the floor numbers suspect.
    # Report both failures as gate output rather than a traceback, so the exit
    # status alone tells CI what happened and the numbers above stay readable.
    failures: list[str] = []
    checks = [lambda: assert_quality_order(medians)]
    # The per-rate regression bound was measured to full Nyquist. Applying it
    # to a capped band would compare two different quantities.
    if args.max_alias_hz is None:
        checks.append(lambda: assert_yin_hot_floor(yin_hot, sample_rate=args.sample_rate))
    for check in checks:
        try:
            check()
        except ValueError as error:
            failures.append(str(error))
    if failures:
        for failure in failures:
            print(f"\nFAIL: {failure}", file=sys.stderr)
        return 1
    if args.enforce_target and not target_met:
        print(
            f"\nFAIL: yin-hot floor missed the {YIN_HOT_TARGET_DB:.1f} dB T3 target: "
            + ", ".join(f"q{q}={v:.2f}" for q, v in sorted(yin_hot.items())),
            file=sys.stderr,
        )
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
