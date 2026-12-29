"""Report shaper metrics for one or more YinYeng renderers.

The quality-order gate covers a single metric (a 10 kHz folded-alias proxy)
because that is what the ordering contract needs. Tuning YANG's harmonic
character needs the whole set at once, because the knobs trade against each
other:

  alias10   folded alias of a 10 kHz drive, the ordering-gate proxy
  alias19   folded alias of a 19 kHz drive, near-Nyquist antialias conditioning
  yang_thd  in-band THD (to Nyquist or H64) of a 1 kHz YANG drive
  shorter   Shorter-weighted THD (n^2/4) of the same drive, harshness proxy
  imd       60 Hz + 7 kHz intermodulation products, the two-tone proxy

Every value is a median over the macro cases below, at 48 kHz, so two builds
can be compared directly. Repeat --renderer (optionally with --label) to
compare a whole sweep in one run.

    python3 quality/shaper_probe.py \\
        --renderer /path/to/blend-025 --label 0.25 \\
        --renderer /path/to/blend-035 --label 0.35
"""

from __future__ import annotations

import argparse
from pathlib import Path
import statistics
import tempfile

from sound_review import _read_mono, _render, analyse_alias, analyse_imd, analyse_tone


SAMPLE_RATE = 48_000
WARMUP_SAMPLES = 4_096
DURATION_SAMPLES = 16_384

ALIAS_DRIVE_HZ = 10_000.0
ALIAS_DRIVE_HF_HZ = 19_000.0
TONE_HZ = 1_000.0
TONE_AMPLITUDE = 0.4
IMD_FREQUENCY_1_HZ = 60.0
IMD_FREQUENCY_2_HZ = 7_000.0
IMD_AMPLITUDE = 0.5

ALIAS_CASES = (
    ("yin", 1.0, 0.0, 0.4),
    ("yin-hot", 1.0, 0.0, 0.8),
    ("yang", 0.0, 1.0, 0.4),
    ("yang-hot", 0.0, 1.0, 0.8),
    ("balanced", 0.7, 0.5, 0.4),
    ("balanced-hot", 0.7, 0.5, 0.8),
)
MACRO_CASES = (("yang", 0.0, 1.0), ("balanced", 0.7, 0.5))


def _one(root: Path, renderer: Path, quality: int, name: str, fixture: str, **render_kwargs):
    output = root / f"{name}-q{quality}.wav"
    _render(renderer, output, fixture, sample_rate=SAMPLE_RATE,
            duration_samples=DURATION_SAMPLES, quality=quality, **render_kwargs)
    sample_rate, signal = _read_mono(output)
    return sample_rate, signal[WARMUP_SAMPLES:]


def probe(renderer: Path, quality: int) -> dict[str, float]:
    with tempfile.TemporaryDirectory(prefix="yinyeng-shaper-probe-") as temporary:
        root = Path(temporary)

        alias10: list[float] = []
        alias19: list[float] = []
        for label, yin, yang, amplitude in ALIAS_CASES:
            for drive, into in ((ALIAS_DRIVE_HZ, alias10), (ALIAS_DRIVE_HF_HZ, alias19)):
                sample_rate, signal = _one(
                    root, renderer, quality, f"alias{int(drive)}-{label}", "sine",
                    frequency_hz=drive, amplitude=amplitude, yin=yin, yang=yang)
                into.append(analyse_alias(signal, sample_rate, drive)["alias_db"])

        thd: list[float] = []
        shorter: list[float] = []
        imd: list[float] = []
        for label, yin, yang in MACRO_CASES:
            sample_rate, signal = _one(
                root, renderer, quality, f"thd-{label}", "sine",
                frequency_hz=TONE_HZ, amplitude=TONE_AMPLITUDE, yin=yin, yang=yang)
            tone = analyse_tone(signal, sample_rate, TONE_HZ)
            thd.append(tone["thd_db"])
            shorter.append(tone["shorter_thd_db"])

            sample_rate, signal = _one(
                root, renderer, quality, f"imd-{label}", "two_tone",
                frequency_hz=IMD_FREQUENCY_1_HZ, frequency2_hz=IMD_FREQUENCY_2_HZ,
                amplitude=IMD_AMPLITUDE, yin=yin, yang=yang)
            imd.append(analyse_imd(
                signal, sample_rate, IMD_FREQUENCY_1_HZ, IMD_FREQUENCY_2_HZ)["imd_db"])

        return {
            "alias10": statistics.median(alias10),
            "alias19": statistics.median(alias19),
            "yang_thd": statistics.median(thd),
            "shorter": statistics.median(shorter),
            "imd": statistics.median(imd),
        }


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", required=True, type=Path, action="append",
                        help="renderer to probe; repeat to compare several builds")
    parser.add_argument("--label", action="append", default=None,
                        help="label for the matching --renderer")
    parser.add_argument("--quality", type=int, action="append", default=None,
                        help="quality to probe (0 Eco, 1 Normal, 2 High); default all")
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    labels = args.label or []
    qualities = args.quality if args.quality is not None else [0, 1, 2]

    print(f"{'label':<16}{'q':>2}  {'alias10':>9}{'alias19':>9}{'yang_thd':>10}{'shorter':>9}{'imd':>9}")
    for index, renderer in enumerate(args.renderer):
        resolved = renderer.expanduser().resolve()
        if not resolved.is_file():
            raise ValueError(f"renderer is missing: {resolved}")
        label = labels[index] if index < len(labels) else resolved.name
        for quality in qualities:
            metrics = probe(resolved, quality)
            print(
                f"{label:<16}{quality:>2}  "
                f"{metrics['alias10']:>9.2f}{metrics['alias19']:>9.2f}"
                f"{metrics['yang_thd']:>10.2f}{metrics['shorter']:>9.2f}{metrics['imd']:>9.2f}"
            )
    print("\nAll values in dB. alias/THD/IMD are medians over the macro cases "
          "listed in the module docstring.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
