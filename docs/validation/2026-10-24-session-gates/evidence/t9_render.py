#!/usr/bin/env python3
"""Render the T9 click matrix with the current 16x harness.

Every render is recorded with its exact argv and SHA256 so the analysis can be
reproduced without relying on a shell history. All files stay under /tmp.
"""

from __future__ import annotations

import hashlib
import json
import pathlib
import subprocess

HARNESS = pathlib.Path("/tmp/t9-click-harness")
LIBRARY = pathlib.Path("/tmp/yinyeng-16x-build/libYinYengDSP.a")
PRODUCT = pathlib.Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
ROOT = pathlib.Path("/tmp/t9-click-20261024/data")

RATE = 48_000
SAMPLES = 65_536
BLOCK = 64
SWITCH = 32_768
FREQUENCIES = (5_000, 7_400, 10_000)
TIERS = (0, 1, 2)


def digest(path: pathlib.Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def render(case: str, layout: str, frequency: int, amplitude: float,
           quality: int, from_quality: int, to_quality: int,
           extra: list[str] | None = None) -> dict[str, object]:
    output = ROOT / f"{case}.raw"
    right = ROOT / f"{case}-R.raw" if layout == "stereo" else None
    command = [
        str(HARNESS),
        "--output", str(output),
        "--sample-rate", str(RATE),
        "--frequency", str(frequency),
        "--amplitude", str(amplitude),
        "--samples", str(SAMPLES),
        "--block", str(BLOCK),
        "--switch", str(SWITCH),
        "--quality", str(quality),
        "--from-quality", str(from_quality),
        "--to-quality", str(to_quality),
        "--layout", layout,
    ]
    if right is not None:
        command += ["--right-output", str(right)]
    command += extra or []
    subprocess.run(command, check=True, capture_output=True, text=True)
    entry: dict[str, object] = {
        "case": case,
        "layout": layout,
        "frequency_hz": frequency,
        "amplitude": amplitude,
        "quality": quality,
        "from_quality": from_quality,
        "to_quality": to_quality,
        "command": command,
        "output_sha256": digest(output),
        "output_bytes": output.stat().st_size,
    }
    if right is not None:
        entry["right_output"] = str(right)
        entry["right_sha256"] = digest(right)
    return entry


def main() -> None:
    ROOT.mkdir(parents=True, exist_ok=True)
    cases: list[dict[str, object]] = []

    for frequency in FREQUENCIES:
        for layout in ("mono", "stereo"):
            prefix = f"{layout}-tier"
            for quality in TIERS:
                cases.append(render(f"{prefix}-ctl-q{quality}-{frequency}", layout,
                                    frequency, 1.0, quality, quality, quality))
            for source in TIERS:
                for target in TIERS:
                    if source == target:
                        continue
                    cases.append(render(f"{prefix}-q{source}-q{target}-{frequency}",
                                        layout, frequency, 1.0, source, source, target))

        for direction, enabled in (("0-1", 0), ("1-0", 1)):
            cases.append(render(f"mono-bypass-{direction}-{frequency}", "mono",
                                frequency, 0.5, 2, 2, 2,
                                ["--bypass", str(enabled), "--switch-bypass", "1"]))
        for state in (0, 1):
            cases.append(render(f"mono-bypass-ctl-{state}-{frequency}", "mono",
                                frequency, 0.5, 2, 2, 2,
                                ["--bypass", str(state)]))

        for direction, start, end in (("0-1", 0.0, 1.0), ("1-0", 1.0, 0.0)):
            cases.append(render(f"mono-mix-{direction}-{frequency}", "mono",
                                frequency, 0.5, 2, 2, 2,
                                ["--from-mix", str(start), "--to-mix", str(end)]))
        for state in (0.0, 1.0):
            cases.append(render(f"mono-mix-ctl-{int(state)}-{frequency}", "mono",
                                frequency, 0.5, 2, 2, 2,
                                ["--from-mix", str(state), "--to-mix", str(state)]))

    frequency = 1_000
    for layout in ("mono", "stereo"):
        for direction, enabled in (("0-1", 0), ("1-0", 1)):
            cases.append(render(f"{layout}-bypass-{direction}-{frequency}", layout,
                                frequency, 0.5, 2, 2, 2,
                                ["--bypass", str(enabled), "--switch-bypass", "1"]))
        for state in (0, 1):
            cases.append(render(f"{layout}-bypass-ctl-{state}-{frequency}", layout,
                                frequency, 0.5, 2, 2, 2,
                                ["--bypass", str(state)]))
        for direction, start, end in (("0-1", 0.0, 1.0), ("1-0", 1.0, 0.0)):
            cases.append(render(f"{layout}-mix-{direction}-{frequency}", layout,
                                frequency, 0.5, 2, 2, 2,
                                ["--from-mix", str(start), "--to-mix", str(end)]))
        for state in (0.0, 1.0):
            cases.append(render(f"{layout}-mix-ctl-{int(state)}-{frequency}", layout,
                                frequency, 0.5, 2, 2, 2,
                                ["--from-mix", str(state), "--to-mix", str(state)]))

    manifest = {
        "harness": str(HARNESS),
        "harness_sha256": digest(HARNESS),
        "library": str(LIBRARY),
        "library_sha256": digest(LIBRARY),
        "product_renderer": str(PRODUCT),
        "product_renderer_sha256": digest(PRODUCT),
        "sample_rate": RATE,
        "samples": SAMPLES,
        "block": BLOCK,
        "switch_sample": SWITCH,
        "cases": cases,
    }
    path = pathlib.Path("/tmp/t9-click-20261024/manifest.json")
    path.write_text(json.dumps(manifest, indent=1))
    print(f"rendered {len(cases)} cases; manifest={path}")


if __name__ == "__main__":
    main()
