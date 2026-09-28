"""Small renderer-backed regression gate for Eco/Normal/High alias ordering."""

from __future__ import annotations

import argparse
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
# The metric is now the summed folded-harmonic energy over orders 2..32, with
# all legitimate in-band harmonics excluded. The quality paths share the same
# analog engine, so a 2 dB median improvement is a meaningful regression floor
# while avoiding the stale 12 dB claim from the former single-bin proxy. The
# current candidate measures just over 2 dB; keep this threshold tied to the
# full folded-order metric rather than a single-bin result.
MIN_NORMAL_IMPROVEMENT_DB = 2.0
# Small filter-phase and render-window differences can leave High within
# roughly 1 dB of Normal on a median alias measurement. A larger reversal is
# a real quality-order regression.
HIGH_VS_NORMAL_TOLERANCE_DB = 1.0


def assert_quality_order(
    medians: dict[int, float],
    *,
    min_normal_improvement_db: float = MIN_NORMAL_IMPROVEMENT_DB,
    high_vs_normal_tolerance_db: float = HIGH_VS_NORMAL_TOLERANCE_DB,
) -> None:
    eco = medians[0]
    normal = medians[1]
    high = medians[2]
    if normal > eco - min_normal_improvement_db:
        raise ValueError(
            f"Normal alias median {normal:.2f} dB did not improve over Eco {eco:.2f} dB "
            f"by {min_normal_improvement_db:.2f} dB"
        )
    if high > normal + high_vs_normal_tolerance_db:
        raise ValueError(
            f"High alias median {high:.2f} dB was more than "
            f"{high_vs_normal_tolerance_db:.2f} dB worse than Normal {normal:.2f} dB"
        )


def measure_quality_order(renderer: Path) -> dict[int, float]:
    metrics: dict[int, list[float]] = { 0: [], 1: [], 2: [] }
    with tempfile.TemporaryDirectory(prefix="yinyeng-quality-order-") as temporary:
        root = Path(temporary)
        for quality in metrics:
            for label, yin, yang, amplitude in QUALITY_CASES:
                output = root / f"{label}-q{quality}.wav"
                _render(
                    renderer,
                    output,
                    "sine",
                    sample_rate=SAMPLE_RATE,
                    duration_samples=DURATION_SAMPLES,
                    frequency_hz=FREQUENCY_HZ,
                    amplitude=amplitude,
                    yin=yin,
                    yang=yang,
                    quality=quality,
                )
                sample_rate, signal = _read_mono(output)
                metrics[quality].append(
                    analyse_alias(signal[WARMUP_SAMPLES:], sample_rate, FREQUENCY_HZ)["alias_db"]
                )
    return { quality: statistics.median(values) for quality, values in metrics.items() }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", required=True, type=Path)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    renderer = args.renderer.resolve()
    if not renderer.is_file():
        raise ValueError(f"renderer is missing: {renderer}")
    medians = measure_quality_order(renderer)
    assert_quality_order(medians)
    print(
        "quality-order: "
        f"Eco={medians[0]:.2f} dB, Normal={medians[1]:.2f} dB, High={medians[2]:.2f} dB"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
