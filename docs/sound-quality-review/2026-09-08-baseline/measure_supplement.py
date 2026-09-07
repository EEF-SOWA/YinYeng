#!/usr/bin/env python3
"""Supplementary baseline measurements for the personal-use VST plan (step 2).

Measures macro interaction, DC-offset response, and offline throughput with the
same renderer used for the 2026-09-08 baseline review pack.
"""
from __future__ import annotations

import json
import hashlib
import math
import subprocess
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
RENDERER = ROOT / "build" / "YinYengQualityRender"
WORK = HERE / ".work-supplement"


def render(name: str, **options: object) -> Path:
    output = WORK / name
    command = [str(RENDERER), "--output", str(output)]
    mapping = {
        "fixture": "--fixture",
        "sample_rate": "--sample-rate",
        "duration_samples": "--duration-samples",
        "frequency_hz": "--frequency-hz",
        "amplitude": "--amplitude",
        "input": "--input",
        "block_pattern": "--block-pattern",
        "yin": "--yin",
        "yang": "--yang",
        "quality": "--quality",
        "auto_gain": "--auto-gain",
        "mix": "--mix",
    }
    for key, flag in mapping.items():
        if key in options:
            value = options[key]
            if key == "block_pattern" and isinstance(value, (list, tuple)):
                value = ",".join(str(item) for item in value)
            command += [flag, str(value)]
    if "--block-pattern" not in command:
        command += ["--block-pattern", "256"]
    subprocess.run(command, check=True, capture_output=True, timeout=120)
    return output


def read_mono(path: Path) -> tuple[int, list[float]]:
    import sys

    sys.path.insert(0, str(ROOT / "tools" / "audio-quality-gate" / "src"))
    from aqg.wavfile import read_float32_wav

    wav = read_float32_wav(path)
    channel = wav.samples[0]
    return wav.sample_rate, list(channel)


def goertzel(signal: list[float], rate: int, frequency: float) -> float:
    n = len(signal)
    k = round(n * frequency / rate)
    if k == 0:
        return 0.0
    omega = 2.0 * math.pi * k / n
    coeff = 2.0 * math.cos(omega)
    s1 = s2 = 0.0
    for value in signal:
        s0 = value + coeff * s1 - s2
        s2 = s1
        s1 = s0
    return math.sqrt(max(s1 * s1 + s2 * s2 - coeff * s1 * s2, 0.0)) * 2.0 / n


def db(amplitude: float) -> float:
    return 20.0 * math.log10(max(amplitude, 1.0e-12))


def main() -> int:
    # Historical evidence must not be overwritten with a later candidate.
    expected = "12ffc824e5858f711dec0c8becfd4af68ea9d26bf4c2a5eb2da3dcd7588bf880"
    if hashlib.sha256(RENDERER.read_bytes()).hexdigest() != expected:
        raise RuntimeError("Historical renderer changed; use quality/personal_compare.py with preserved binaries.")
    WORK.mkdir(parents=True, exist_ok=True)
    results: dict[str, object] = {}

    # 1) Macro interaction: harmonic levels of single vs both macros.
    renders = {
        "yin": render("inter-yin.wav", fixture="sine", frequency_hz=375.0,
                      amplitude=0.3, duration_samples=16384, yin=1.0, yang=0.0, quality=2),
        "yang": render("inter-yang.wav", fixture="sine", frequency_hz=375.0,
                       amplitude=0.3, duration_samples=16384, yin=0.0, yang=1.0, quality=2),
        "both": render("inter-both.wav", fixture="sine", frequency_hz=375.0,
                       amplitude=0.3, duration_samples=16384, yin=1.0, yang=1.0, quality=2),
    }
    spectra = {}
    for label, path in renders.items():
        rate, signal = read_mono(path)
        analysed = signal[4096:]
        spectra[label] = {
            h: goertzel(analysed, rate, 375.0 * h) for h in range(2, 6)
        }
    interaction = {}
    for h in range(2, 6):
        single_best_db = max(db(spectra["yin"][h]), db(spectra["yang"][h]))
        both_db = db(spectra["both"][h])
        interaction[f"h{h}_boost_over_single_db"] = round(both_db - single_best_db, 3)
    results["macro_interaction_375hz"] = {
        "harmonic_levels_db": {
            label: {f"h{h}": round(db(level), 2) for h, level in levels.items()}
            for label, levels in spectra.items()
        },
        "both_over_best_single_db": interaction,
    }

    # 2) DC offset response.
    dc_input = Path("/tmp/yinyeng-measure/dc-input.wav")
    dry = render("dc-dry.wav", input=str(dc_input), block_pattern=[256], yin=0.0, yang=0.0)
    wet = render("dc-wet.wav", input=str(dc_input), block_pattern=[256],
                 yin=0.7, yang=0.5, quality=2)
    _, dry_signal = read_mono(dry)
    _, wet_signal = read_mono(wet)
    dry_dc = sum(dry_signal) / len(dry_signal)
    wet_dc = sum(wet_signal) / len(wet_signal)
    results["dc_response"] = {
        "input_dc": 0.5,
        "dry_output_dc": round(dry_dc, 6),
        "wet_output_dc": round(wet_dc, 6),
        "wet_dc_db": round(db(abs(wet_dc)), 2),
        "wet_peak": round(max(abs(v) for v in wet_signal), 4),
    }

    # 3) Offline throughput (real-time multiplier), 10 s render.
    durations = []
    for index in range(3):
        started = time.perf_counter()
        render(f"cpu-{index}.wav", fixture="sine", frequency_hz=1000.0, amplitude=0.3,
               duration_samples=480_000, yin=0.7, yang=0.5, quality=2)
        durations.append(time.perf_counter() - started)
    best = min(durations)
    results["throughput_quality2"] = {
        "render_seconds": [round(value, 4) for value in durations],
        "audio_seconds": 10.0,
        "realtime_multiplier": round(10.0 / best, 1),
    }

    (HERE / "SUPPLEMENT.json").write_text(
        json.dumps(results, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )
    print(json.dumps(results, indent=2, sort_keys=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
