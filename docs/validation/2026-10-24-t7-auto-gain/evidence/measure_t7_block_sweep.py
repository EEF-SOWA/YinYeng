#!/usr/bin/env python3
"""T7 block-size sweep: does the 60 Hz contract depend on the host block size?

The T7 evidence so far was rendered at one block size (512). A level matcher
that accumulated per block rather than per sample would move the envelope
range when the block size changes, so this sweep checks that design property.
The 512 results must reproduce the canonical t7-auto-gain-v2.json numbers
exactly, which pins the sweep to the already-verified evidence.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import subprocess
import sys


ROOT = Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng")
OUT = Path("/tmp/yinyeng-t7-autogain-20261024/block-sweep")
RENDERER = Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
EXPECTED_SHA = "9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d"
CANONICAL = ROOT / "docs/validation/2026-10-24-t7-auto-gain/evidence/t7-auto-gain-v2.json"
SR = 48_000
QUALITY = 2
MACROS = {"yin": 0.7, "yang": 0.9, "mix": 1.0, "inputDb": 0.0, "outputDb": 0.0}
THRESHOLD_DB = 0.3
PRIMARY_WINDOW = 0.100
ANALYSIS_START = 2.0
ANALYSIS_SECONDS = 10.0
BLOCK_SIZES = (32, 64, 128, 256, 512, 1024, 2048)

sys.path.insert(0, str(ROOT / "tools" / "audio-quality-gate" / "src"))
from aqg.wavfile import read_float32_wav  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def render(name: str, *, block: int, frequency_hz: float, amplitude: float,
           auto_gain: bool, duration_seconds: float = 12.0) -> dict:
    # The block size belongs in the file name. Without it each sweep step
    # overwrote the previous render and only the last WAV survived, so the
    # hashes recorded in the JSON could not be re-checked against the files.
    output = OUT / f"{name}-b{block:04d}.wav"
    cmd = [
        str(RENDERER), "--output", str(output), "--sample-rate", str(SR),
        "--block-pattern", str(block), "--yin", str(MACROS["yin"]),
        "--yang", str(MACROS["yang"]), "--input-db", str(MACROS["inputDb"]),
        "--mix", str(MACROS["mix"]), "--output-db", str(MACROS["outputDb"]),
        "--auto-gain", "true" if auto_gain else "false", "--bypass", "false",
        "--quality", str(QUALITY), "--fixture", "sine",
        "--duration-samples", str(round(duration_seconds * SR)),
        "--frequency-hz", str(frequency_hz), "--amplitude", str(amplitude),
    ]
    result = subprocess.run(cmd, cwd=ROOT, text=True, capture_output=True, timeout=300)
    if result.returncode != 0:
        raise RuntimeError(f"{name} failed ({result.returncode}): {result.stderr.strip()}")
    wav = read_float32_wav(output)
    if wav.sample_rate != SR or wav.channels != 1:
        raise AssertionError(f"{name}: unexpected WAV layout {(wav.sample_rate, wav.channels)}")
    samples = wav.samples[0]
    if not all(math.isfinite(value) for value in samples):
        raise AssertionError(f"{name}: non-finite output sample")
    return {"name": name, "path": str(output), "sha256": sha256(output),
            "block": block, "samples": samples, "command": cmd}


def envelope(samples: tuple[float, ...]) -> list[float]:
    start = round(ANALYSIS_START * SR)
    window = round(PRIMARY_WINDOW * SR)
    total = round(ANALYSIS_SECONDS * SR)
    count = total // window
    if count * window != total:
        raise AssertionError("envelope duration is not an integer number of windows")
    values = []
    for index in range(count):
        offset = start + index * window
        power = math.fsum(value * value for value in samples[offset:offset + window]) / window
        values.append(10.0 * math.log10(max(power, 1.0e-30)))
    return values


def envelope_stats(values: list[float]) -> dict:
    low, high = min(values), max(values)
    return {"window_count": len(values), "min_db": low, "max_db": high,
            "range_db": high - low}


def max_change(values: list[float], span_s: float) -> dict:
    span = round(span_s / PRIMARY_WINDOW)
    best = {"max_abs_change_db": 0.0, "from_s": 0.0, "to_s": 0.0}
    for index in range(len(values) - span):
        change = values[index + span] - values[index]
        if abs(change) > best["max_abs_change_db"]:
            best = {
                "max_abs_change_db": abs(change),
                "from_s": ANALYSIS_START + index * PRIMARY_WINDOW,
                "to_s": ANALYSIS_START + (index + span) * PRIMARY_WINDOW,
            }
    return best


def measurement(name: str, block: int, frequency_hz: float, amplitude: float) -> dict:
    on = render(f"{name}-ag-on", block=block, frequency_hz=frequency_hz,
                amplitude=amplitude, auto_gain=True)
    off = render(f"{name}-ag-off", block=block, frequency_hz=frequency_hz,
                 amplitude=amplitude, auto_gain=False)
    on_env = envelope(on["samples"])
    off_env = envelope(off["samples"])
    delta = [a - b for a, b in zip(on_env, off_env)]
    ordered = sorted(delta)
    median = (ordered[len(delta) // 2 - 1] + ordered[len(delta) // 2]) / 2.0
    on_stats = envelope_stats(on_env)
    return {
        "name": name,
        "block": block,
        "frequency_hz": frequency_hz,
        "amplitude": amplitude,
        "on_sha256": on["sha256"],
        "off_sha256": off["sha256"],
        "on": on_stats,
        "off": envelope_stats(off_env),
        "compensation": {
            "range_db": max(delta) - min(delta),
            "median_db": median,
            "max_abs_change_500ms": max_change(delta, 0.5),
        },
        "pass": on_stats["range_db"] <= THRESHOLD_DB,
        "command_on": on["command"],
        "command_off": off["command"],
    }


def canonical_check(rows: list[dict]) -> dict:
    canonical = json.loads(CANONICAL.read_text(encoding="utf-8"))
    expected = {
        ("t7-60hz-hot", 512): canonical["t7_60hz"]["hot"]["on"]["primary_100ms"]["range_db"],
        ("t7-60hz-mid", 512): canonical["t7_60hz"]["mid"]["on"]["primary_100ms"]["range_db"],
    }
    checks = []
    for (name, block), value in expected.items():
        match = next((row for row in rows if row["name"] == name and row["block"] == block), None)
        if match is None:
            raise AssertionError(f"missing sweep row {name} @ {block}")
        actual = match["on"]["range_db"]
        checks.append({
            "name": name,
            "block": block,
            "canonical_db": value,
            "sweep_db": actual,
            "match": actual == value,
        })
    return {"checks": checks, "all_match": all(check["match"] for check in checks)}


def main() -> None:
    if sha256(RENDERER) != EXPECTED_SHA:
        raise SystemExit(f"renderer SHA mismatch: {sha256(RENDERER)}")
    OUT.mkdir(parents=True, exist_ok=True)

    rows = []
    for block in BLOCK_SIZES:
        rows.append(measurement("t7-60hz-hot", block, 60.0, 0.8))
        rows.append(measurement("t7-60hz-mid", block, 60.0, 0.3))
        rows.append(measurement("t7-1khz-hot", block, 1000.0, 0.8))

    canonical = canonical_check(rows)
    hot_rows = [row for row in rows if row["name"] == "t7-60hz-hot"]
    mid_rows = [row for row in rows if row["name"] == "t7-60hz-mid"]
    khz_rows = [row for row in rows if row["name"] == "t7-1khz-hot"]
    worst = max(hot_rows + mid_rows, key=lambda row: row["on"]["range_db"])
    document = {
        "schema": "yinyeng.t7.block-sweep/1",
        "renderer": str(RENDERER),
        "renderer_sha256": sha256(RENDERER),
        "canonical_source": str(CANONICAL),
        "sample_rate": SR,
        "quality": QUALITY,
        "quality_label": "High",
        "macros": MACROS,
        "protocol": {
            "analysis_start_s": ANALYSIS_START,
            "analysis_duration_s": ANALYSIS_SECONDS,
            "primary_window_s": PRIMARY_WINDOW,
            "window_type": "non-overlapping rectangular RMS",
            "metric": "max window dB - min window dB",
            "threshold_db": THRESHOLD_DB,
        },
        "block_sizes": list(BLOCK_SIZES),
        "rows": [{key: value for key, value in row.items() if key != "samples"} for row in rows],
        "canonical_reproduction": canonical,
        "summary": {
            "hot_range_db_min": min(row["on"]["range_db"] for row in hot_rows),
            "hot_range_db_max": max(row["on"]["range_db"] for row in hot_rows),
            "mid_range_db_min": min(row["on"]["range_db"] for row in mid_rows),
            "mid_range_db_max": max(row["on"]["range_db"] for row in mid_rows),
            "khz_compensation_range_db_max": max(
                row["compensation"]["range_db"] for row in khz_rows),
            "worst_row": {"name": worst["name"], "block": worst["block"],
                          "range_db": worst["on"]["range_db"]},
            "all_t7_pass": all(row["pass"] for row in hot_rows + mid_rows),
            # One distinct hash per stimulus means every block size wrote a
            # byte-identical WAV, not merely a numerically equal envelope.
            "distinct_wav_hashes": {
                stimulus: {
                    "on": len({row["on_sha256"] for row in rows if row["name"] == stimulus}),
                    "off": len({row["off_sha256"] for row in rows if row["name"] == stimulus}),
                }
                for stimulus in ("t7-60hz-hot", "t7-60hz-mid", "t7-1khz-hot")
            },
        },
    }
    document["verdict"] = {
        "t7_60hz_all_block_sizes": "pass" if document["summary"]["all_t7_pass"] else "fail",
        "canonical_512_reproduced": canonical["all_match"],
        "not_claimed": [
            "listening or real-program material at any block size",
            "DAW host block scheduling, CPU, or reported latency",
            "true 1-channel host bus routing",
        ],
    }

    json_path = ROOT / "docs/validation/2026-10-24-t7-auto-gain/evidence/t7-block-sweep.json"
    json_path.write_text(json.dumps(document, indent=2, ensure_ascii=False) + "\n",
                         encoding="utf-8")

    print(f"{'stimulus':<14}{'block':>6}{'on range dB':>14}{'off range dB':>14}"
          f"{'comp range dB':>15}{'pass':>6}")
    for row in rows:
        print(f"{row['name']:<14}{row['block']:>6}{row['on']['range_db']:>14.6e}"
              f"{row['off']['range_db']:>14.6e}{row['compensation']['range_db']:>15.6e}"
              f"{str(row['pass']):>6}")
    print()
    for check in canonical["checks"]:
        print(f"canonical {check['name']} @512: sweep {check['sweep_db']:.12e} "
              f"vs {check['canonical_db']:.12e} -> "
              f"{'match' if check['match'] else 'MISMATCH'}")
    print(f"worst T7 range: {worst['on']['range_db']:.6e} dB at block {worst['block']}")
    print(f"canonical 512 reproduced: {canonical['all_match']}")
    print(f"all T7 pass: {document['summary']['all_t7_pass']}")
    print(f"written {json_path}")
    if not document["summary"]["all_t7_pass"] or not canonical["all_match"]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
