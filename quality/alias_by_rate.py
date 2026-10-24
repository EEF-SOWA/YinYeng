"""Host-rate alias sweep for the Eco/Normal/High tiers.

`quality_order.py` fixes the host rate at 48 kHz and compares tiers. This
script fixes the *tone and the tier* and sweeps the host rate, because the
2026-10-23 quality-order run showed the alias floor collapsing from about
-71 dB at 48 kHz to about -56 dB at 96 kHz. Same algorithm, same drive
cutoff, different decimation chain - so the question is which stage is
responsible.

The analysis window is specified in seconds, not samples, so a 96 kHz render
is not measured over half the musical time of a 48 kHz render.

Usage:
    python3 quality/alias_by_rate.py --renderer build/YinYengQualityRender
    python3 quality/alias_by_rate.py --renderer build/YinYengQualityRender --verbose
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path
import tempfile

from sound_review import _read_mono, _render, _tone_magnitude, analyse_alias, fold_frequency

HOST_RATES = (44_100, 48_000, 96_000, 192_000)
TIER_NAMES = ("Eco", "Normal", "High")
FREQUENCY_HZ = 10_000.0
# The analysis window must contain a whole number of fundamental cycles.
# `_tone_magnitude` is a single-bin DFT with no window function, so a
# fractional cycle count leaks the fundamental into its neighbours as a
# symmetric skirt. At 44.1 kHz a 0.34 s window is 3400.0 cycles but the
# post-warm-up remainder is 2549.66, which produced a -52 dB skirt that looked
# exactly like an alias floor 22 dB worse than 48 kHz. Choose the body length
# as a whole number of periods instead of a fixed duration.
WARMUP_SECONDS = 0.085
BODY_SECONDS = 0.25
HARMONIC_LIMIT = 32


def _period_samples(sample_rate: int, frequency_hz: float) -> int:
    """Smallest sample count holding a whole number of fundamental cycles."""
    from math import gcd

    rate = int(round(sample_rate))
    tone = int(round(frequency_hz))
    return rate // gcd(rate, tone)


def _window(sample_rate: int) -> tuple[int, int]:
    """(warmup, body) sample counts with a leakage-free body."""
    unit = _period_samples(sample_rate, FREQUENCY_HZ)
    body = max(unit, (int(sample_rate * BODY_SECONDS) // unit) * unit)
    return int(sample_rate * WARMUP_SECONDS), body


def _alias_bins(sample_rate: int, frequency_hz: float) -> list[tuple[int, float]]:
    """(harmonic order, folded frequency) pairs the metric actually scores."""
    in_band = set()
    order = 1
    while frequency_hz * order < sample_rate * 0.5:
        in_band.add(round(frequency_hz * order, 6))
        order += 1

    bins: list[tuple[int, float]] = []
    measured: set[float] = set()
    for order in range(2, HARMONIC_LIMIT + 1):
        harmonic_hz = frequency_hz * order
        if harmonic_hz <= sample_rate * 0.5:
            continue
        alias_hz = fold_frequency(harmonic_hz, sample_rate)
        if alias_hz <= 0.0 or alias_hz >= sample_rate * 0.5:
            continue
        key = round(alias_hz, 6)
        if key in measured or any(abs(alias_hz - candidate) < 1.0 for candidate in in_band):
            continue
        measured.add(key)
        bins.append((order, alias_hz))
    return bins


def measure(renderer: Path, verbose: bool) -> dict[tuple[int, int], float]:
    results: dict[tuple[int, int], float] = {}
    with tempfile.TemporaryDirectory(prefix="yinyeng-alias-rate-") as temporary:
        root = Path(temporary)
        for rate in HOST_RATES:
            warmup, body_samples = _window(rate)
            duration = warmup + body_samples
            for quality, tier in enumerate(TIER_NAMES):
                output = root / f"q{quality}-{rate}.wav"
                _render(
                    renderer,
                    output,
                    "sine",
                    sample_rate=rate,
                    duration_samples=duration,
                    frequency_hz=FREQUENCY_HZ,
                    amplitude=0.4,
                    yin=1.0,
                    yang=1.0,
                    quality=quality,
                )
                sample_rate, signal = _read_mono(output)
                body = signal[warmup:]
                metrics = analyse_alias(body, sample_rate, FREQUENCY_HZ)
                results[(rate, quality)] = metrics["alias_db"]

                if verbose:
                    fundamental = metrics["fundamental"]
                    ranked = sorted(
                        (
                            (
                                _tone_magnitude(body, sample_rate, alias_hz),
                                order,
                                alias_hz,
                            )
                            for order, alias_hz in _alias_bins(int(sample_rate), FREQUENCY_HZ)
                        ),
                        reverse=True,
                    )
                    print(f"  {tier} @ {rate} Hz  alias={metrics['alias_db']:.2f} dB")
                    for magnitude, order, alias_hz in ranked[:5]:
                        level = 20.0 * math.log10(max(magnitude / max(fundamental, 1e-12), 1e-12))
                        print(
                            f"      H{order:<3d} -> {alias_hz:8.1f} Hz   "
                            f"{level:8.2f} dB re H1"
                        )
    return results


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", required=True, type=Path)
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    renderer = args.renderer.resolve()
    if not renderer.is_file():
        raise SystemExit(f"renderer is missing: {renderer}")

    results = measure(renderer, args.verbose)

    header = "tier   " + "".join(f"{rate:>12d}" for rate in HOST_RATES)
    print()
    print("Folded-harmonic level, 10 kHz tone, amplitude 0.4, yin=yang=1, mix=1, AG off")
    print("(dB relative to the fundamental; more negative is cleaner)")
    print(header)
    for quality, tier in enumerate(TIER_NAMES):
        row = f"{tier:<6s} "
        for rate in HOST_RATES:
            row += f"{results[(rate, quality)]:>12.2f}"
        print(row)

    print()
    print("Spread within a host rate (High minus Eco):")
    for rate in HOST_RATES:
        spread = results[(rate, 2)] - results[(rate, 0)]
        print(f"  {rate:>6d} Hz  {spread:+.2f} dB")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
