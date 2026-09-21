"""Compare folded-alias performance of one or more YinYeng renderers.

The quality-order gate drives a 10 kHz sine, where the oversampling filters
dominate the alias floor and the antialias path's own conditioning is barely
visible. This probe drives the shaper near Nyquist instead, so the residual's
antiderivative-ADAA window turns around inside a single sample interval, and
reports the folded-alias level per quality level for each renderer given.

Use it to A/B a change to the antialias path against a previously built
renderer binary.

    python3 quality/alias_probe.py \\
        --renderer /path/to/old/YinYengQualityRender \\
        --renderer /path/to/new/YinYengQualityRender \\
        --frequency-hz 15000
"""

from __future__ import annotations

import argparse
from pathlib import Path
import statistics
import tempfile

from sound_review import _read_mono, _render, analyse_alias


CASES = (
    ("yin", 1.0, 0.0),
    ("yang", 0.0, 1.0),
    ("balanced", 0.7, 0.5),
)
WARMUP_SAMPLES = 4_096
DURATION_SAMPLES = 16_384
SAMPLE_RATE = 48_000


def probe(renderer: Path, frequency_hz: float, amplitude: float, quality: int) -> float:
    with tempfile.TemporaryDirectory(prefix="yinyeng-alias-probe-") as temporary:
        measured: list[float] = []
        for label, yin, yang in CASES:
            output = Path(temporary) / f"{label}-q{quality}.wav"
            _render(
                renderer,
                output,
                "sine",
                sample_rate=SAMPLE_RATE,
                duration_samples=DURATION_SAMPLES,
                frequency_hz=frequency_hz,
                amplitude=amplitude,
                yin=yin,
                yang=yang,
                quality=quality,
            )
            sample_rate, signal = _read_mono(output)
            measured.append(
                analyse_alias(signal[WARMUP_SAMPLES:], sample_rate, frequency_hz)["alias_db"]
            )
        return statistics.median(measured)


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--renderer",
        required=True,
        type=Path,
        action="append",
        help="renderer to probe; repeat to compare several builds",
    )
    parser.add_argument("--frequency-hz", type=float, default=15_000.0)
    parser.add_argument("--amplitude", type=float, default=0.8)
    parser.add_argument("--quality", type=int, default=2)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    for renderer in args.renderer:
        resolved = renderer.expanduser().resolve()
        if not resolved.is_file():
            raise ValueError(f"renderer is missing: {resolved}")
        value = probe(resolved, args.frequency_hz, args.amplitude, args.quality)
        print(
            f"{resolved}\n"
            f"  drive {args.frequency_hz:.0f} Hz, amp {args.amplitude}, quality {args.quality}: "
            f"median alias {value:.2f} dB"
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
