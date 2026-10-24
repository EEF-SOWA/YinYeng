#!/usr/bin/env python3
"""Render the YANG-active T9 2x2 fade/priming matrix."""

from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess

ROOT = pathlib.Path(__file__).resolve().parent
DATA = ROOT / "data"
HARNESS_MAIN = pathlib.Path("/tmp/t9-click-harness-yang.cpp")
RATE = 48_000
SAMPLES = 65_536
BLOCK = 64
SWITCH = 32_768
FREQUENCIES = (5_000, 7_400, 10_000, 1_000)
TIERS = (0, 1, 2)
VARIANTS = {
    "baseline": ROOT / "harness-baseline",
    "linear-only": ROOT / "harness-linear-only",
    "prime-only": ROOT / "harness-prime-only",
    "both": ROOT / "harness-both",
}


def digest(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def render(variant: str, harness: pathlib.Path, case: str, frequency: int,
           quality: int, from_quality: int, to_quality: int) -> dict[str, object]:
    output = DATA / f"{variant}-{case}.raw"
    right = DATA / f"{variant}-{case}-R.raw"
    command = [
        str(harness),
        "--output", str(output),
        "--sample-rate", str(RATE),
        "--frequency", str(frequency),
        "--amplitude", "1.0",
        "--samples", str(SAMPLES),
        "--block", str(BLOCK),
        "--switch", str(SWITCH),
        "--quality", str(quality),
        "--from-quality", str(from_quality),
        "--to-quality", str(to_quality),
        "--layout", "stereo",
        "--yin", "0.0",
        "--yang", "1.0",
        "--mix", "1.0",
        "--right-output", str(right),
    ]
    subprocess.run(command, check=True, capture_output=True, text=True)
    return {
        "variant": variant,
        "case": case,
        "frequency_hz": frequency,
        "quality": quality,
        "from_quality": from_quality,
        "to_quality": to_quality,
        "command": command,
        "output": str(output),
        "output_sha256": digest(output),
        "output_bytes": output.stat().st_size,
        "right_output": str(right),
        "right_sha256": digest(right),
        "right_output_bytes": right.stat().st_size,
    }


def main() -> None:
    DATA.mkdir(parents=True, exist_ok=True)
    cases: list[dict[str, object]] = []
    for variant, harness in VARIANTS.items():
        for frequency in FREQUENCIES:
            for quality in TIERS:
                case = f"yang-stereo-ctl-q{quality}-{frequency}"
                cases.append(render(variant, harness, case, frequency, quality, quality, quality))
            for source in TIERS:
                for target in TIERS:
                    if source == target:
                        continue
                    case = f"yang-stereo-q{source}-q{target}-{frequency}"
                    cases.append(render(variant, harness, case, frequency,
                                        source, source, target))
    manifest = {
        "harness_main": str(HARNESS_MAIN),
        "harness_main_sha256": digest(HARNESS_MAIN),
        "sample_rate": RATE,
        "samples": SAMPLES,
        "block": BLOCK,
        "switch_sample": SWITCH,
        "layout": "stereo",
        "yin": 0.0,
        "yang": 1.0,
        "amplitude": 1.0,
        "mix": 1.0,
        "variants": {
            name: {
                "harness": str(harness),
                "harness_sha256": digest(harness),
                "source": str(ROOT / "src" / f"PluginProcessor-{name}.cpp"),
                "source_sha256": digest(ROOT / "src" / f"PluginProcessor-{name}.cpp"),
            }
            for name, harness in VARIANTS.items()
        },
        "cases": cases,
    }
    (ROOT / "manifest.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"rendered {len(cases)} files across {len(VARIANTS)} variants")


if __name__ == "__main__":
    main()
