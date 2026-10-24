#!/usr/bin/env python3
"""T9 tier-transition swell at other host rates and block sizes.

Same harness and signal as docs/validation/2026-10-24-session-gates/evidence/t9_analyze.py:
max 1 ms block RMS over the fade plus 8 ms, relative to the 8 ms before the switch.
Windows scale with the host rate; the plugin fade is round(sampleRate * 0.015).
The harness applies the switch on a block boundary, so the switch is aligned first.
"""
from __future__ import annotations

import hashlib
import json
import math
import pathlib
import subprocess

import numpy as np

HARNESS = pathlib.Path("/tmp/t9-click-harness")
ROOT = pathlib.Path("/tmp/t9-rate-sweep")
RATES = (44_100, 48_000, 96_000, 192_000)
BLOCKS = (32, 128, 512, 1024)
FREQ = 10_000
BLOCK = 64


def rms(x: np.ndarray) -> float:
    return math.sqrt(float(np.mean(x ** 2))) if x.size else 0.0


def aligned(value: int, block: int) -> int:
    return (value // block) * block


def render(path: pathlib.Path, rate: int, block: int, samples: int, switch: int,
           from_q: int, to_q: int) -> np.ndarray:
    subprocess.run([
        str(HARNESS), "--output", str(path), "--sample-rate", str(rate),
        "--frequency", str(FREQ), "--amplitude", "1.0", "--samples", str(samples),
        "--block", str(block), "--switch", str(switch),
        "--quality", str(from_q), "--from-quality", str(from_q),
        "--to-quality", str(to_q), "--layout", "mono",
        "--yin", "1.0", "--yang", "0.0", "--mix", "1.0",
    ], check=True, capture_output=True, text=True)
    return np.fromfile(path, dtype="<f4").astype(np.float64)


def swell(x: np.ndarray, rate: int, switch: int, slack: int = 0) -> dict[str, float]:
    win = rate // 1000
    fade = round(rate * 0.015)
    assert x.size > switch + fade + 8 * win + slack, "render too short"
    reference = rms(x[switch - 8 * win:switch])
    during = x[switch:switch + fade + 8 * win + slack]
    levels = [rms(during[i:i + win]) for i in range(0, during.size - win + 1, win)]
    return {
        "swell_db": round(20 * math.log10(max(levels) / reference), 3),
        "peak_dbfs": round(20 * math.log10(float(np.max(np.abs(x)))), 3),
        "pre_rms_dbfs": round(20 * math.log10(reference), 3),
        "fade_samples": fade,
        "switch_sample": switch,
        "block": 0,
    }


def main() -> None:
    ROOT.mkdir(exist_ok=True)
    results = {"harness_sha256": hashlib.sha256(HARNESS.read_bytes()).hexdigest(),
               "frequency_hz": FREQ, "fade_ms": 15.0, "rates": {}, "blocks": {}}
    for rate in RATES:
        samples = rate * 2
        switch = aligned(samples // 2, BLOCK)
        for from_q, to_q in ((2, 0), (0, 2), (1, 2)):
            tag = f"{rate}-q{from_q}q{to_q}"
            x = render(ROOT / f"{tag}.raw", rate, BLOCK, samples, switch, from_q, to_q)
            assert np.all(np.isfinite(x)), tag
            entry = swell(x, rate, switch)
            entry["block"] = BLOCK
            results["rates"][tag] = entry
            print(rate, f"q{from_q}->q{to_q}", entry["swell_db"], entry["switch_sample"])
    for block in BLOCKS:
        rate, samples = 48_000, 96_000
        switch = 48_128  # multiple of 32/128/512/1024 so every block switches at one point
        tag = f"block{block}-q2q0"
        x = render(ROOT / f"{tag}.raw", rate, block, samples, switch, 2, 0)
        assert np.all(np.isfinite(x)), tag
        entry = swell(x, rate, switch, slack=2 * block)
        entry["block"] = block
        entry["slack_samples"] = 2 * block
        results["blocks"][tag] = entry
        print(block, entry["swell_db"], entry["switch_sample"])
    (ROOT / "results.json").write_text(json.dumps(results, indent=1), encoding="utf-8")


main()
