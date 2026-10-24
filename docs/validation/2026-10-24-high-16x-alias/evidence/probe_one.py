#!/usr/bin/env python3
"""One probe against several renderers, scored with the H32 gate, H128 scan and
the broadband audible residual."""

from __future__ import annotations

import json
import math
import pathlib
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import measure_alias_floor as m  # noqa: E402


def run(renderer: pathlib.Path, rate: int, freq: float, quality: int, yin: float, yang: float, amp: float) -> dict:
    settle, body = m.window(rate, freq)
    out = m.WORK / f"probe-{renderer.parent.name}-{rate}-{int(freq)}-q{quality}-{yin}-{yang}-{amp}.wav"
    m.WORK.mkdir(parents=True, exist_ok=True)
    m._render(
        renderer,
        out,
        "sine",
        sample_rate=rate,
        duration_samples=settle + body,
        frequency_hz=freq,
        amplitude=amp,
        yin=yin,
        yang=yang,
        quality=quality,
    )
    measured_rate, signal = m._read_mono(out)
    section = np.asarray(signal[settle : settle + body], dtype=np.float64)
    out.unlink()
    fundamental = m.tone_magnitude(section, measured_rate, freq)
    full, audible, peaks = m.residual_db(section, measured_rate, freq)
    return {
        "h32": round(20 * math.log10(max(math.sqrt(m.alias_energy(section, measured_rate, freq, range(2, 33))) / max(fundamental, 1e-12), 1e-12)), 2),
        "h256": round(20 * math.log10(max(math.sqrt(m.alias_energy(section, measured_rate, freq, range(2, 257))) / max(fundamental, 1e-12), 1e-12)), 2),
        "res20k": round(audible, 2),
        "full": round(full, 2),
        "peak": round(float(np.max(np.abs(section))), 4),
        "peaks": peaks,
    }


def main() -> None:
    rate, freq, amp = int(sys.argv[1]), float(sys.argv[2]), float(sys.argv[3])
    yin, yang = float(sys.argv[4]), float(sys.argv[5])
    qualities = [int(q) for q in sys.argv[6].split(",")]
    renderers = [item.split("=", 1) for item in sys.argv[7:]]
    results: dict[str, dict] = {}
    for name, path in renderers:
        for quality in qualities:
            row = run(pathlib.Path(path), rate, freq, quality, yin, yang, amp)
            results[f"{name}-q{quality}"] = row
            print(
                f"{name:5s} {rate:6d} {int(freq):5d} q{quality}  h32={row['h32']:7.2f} "
                f"h256={row['h256']:7.2f} res20k={row['res20k']:7.2f} peak={row['peak']:.3f} "
                f"{row['peaks'][:2]}",
                flush=True,
            )
    tag = "-".join(str(q) for q in qualities)
    pathlib.Path(f"/tmp/probe-{rate}-{int(freq)}-{tag}-{amp}.json").write_text(json.dumps(results, indent=1))


if __name__ == "__main__":
    main()
