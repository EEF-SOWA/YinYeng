#!/usr/bin/env python3
"""Checks the block-size sweep JSON against the T7 contract and the canonical run.

The WAVs live in /tmp and are not part of the repository. When they still exist
their hashes are re-checked; when /tmp has been cleared the script reports the
skip and keeps validating everything the JSON itself can prove.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path


ROOT = Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng")
EVIDENCE = ROOT / "docs/validation/2026-10-24-t7-auto-gain/evidence"
SWEEP = EVIDENCE / "t7-block-sweep.json"
CANONICAL = EVIDENCE / "t7-auto-gain-v2.json"
RENDERER = Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
EXPECTED_SHA = "9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d"
BLOCK_SIZES = (32, 64, 128, 256, 512, 1024, 2048)
STIMULI = ("t7-60hz-hot", "t7-60hz-mid", "t7-1khz-hot")
THRESHOLD_DB = 0.3


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main() -> None:
    document = json.loads(SWEEP.read_text(encoding="utf-8"))
    canonical = json.loads(CANONICAL.read_text(encoding="utf-8"))
    failures: list[str] = []
    checks = 0

    def check(condition: bool, message: str) -> None:
        nonlocal checks
        checks += 1
        if not condition:
            failures.append(message)

    check(document["schema"] == "yinyeng.t7.block-sweep/1", "unexpected schema")
    check(tuple(document["block_sizes"]) == BLOCK_SIZES, "block sizes changed")
    check(document["renderer_sha256"] == EXPECTED_SHA, "renderer SHA changed in JSON")
    check(document["sample_rate"] == 48_000, "sample rate is not 48 kHz")
    check(document["quality"] == 2, "quality tier is not High")

    rows = document["rows"]
    check(len(rows) == len(BLOCK_SIZES) * len(STIMULI),
          f"expected {len(BLOCK_SIZES) * len(STIMULI)} rows, got {len(rows)}")
    covered = {(row["name"], row["block"]) for row in rows}
    for stimulus in STIMULI:
        for block in BLOCK_SIZES:
            check((stimulus, block) in covered, f"missing row {stimulus} @ {block}")

    for row in rows:
        label = f"{row['name']} @ {row['block']}"
        values = [row["on"]["min_db"], row["on"]["max_db"], row["on"]["range_db"],
                  row["off"]["min_db"], row["off"]["max_db"], row["off"]["range_db"],
                  row["compensation"]["range_db"], row["compensation"]["median_db"],
                  row["compensation"]["max_abs_change_500ms"]["max_abs_change_db"]]
        check(all(math.isfinite(value) for value in values), f"{label}: non-finite statistic")
        check(row["on"]["range_db"] >= 0.0, f"{label}: negative envelope range")
        check(row["on"]["window_count"] == 100, f"{label}: expected 100 windows")
        if row["name"].startswith("t7-60hz"):
            check(row["on"]["range_db"] <= THRESHOLD_DB,
                  f"{label}: {row['on']['range_db']} dB exceeds {THRESHOLD_DB} dB")
            check(row["pass"] is True, f"{label}: row not marked pass")

    # The 512 step must reproduce the canonical, already-verified numbers.
    for name, canonical_value in (
        ("t7-60hz-hot", canonical["t7_60hz"]["hot"]["on"]["primary_100ms"]["range_db"]),
        ("t7-60hz-mid", canonical["t7_60hz"]["mid"]["on"]["primary_100ms"]["range_db"]),
    ):
        row = next(item for item in rows if item["name"] == name and item["block"] == 512)
        check(row["on"]["range_db"] == canonical_value,
              f"{name} @ 512 does not reproduce the canonical range")

    # ... and the same render, byte for byte, not just the statistic.
    for name, key in (("t7-60hz-hot", "hot"), ("t7-60hz-mid", "mid")):
        row = next(item for item in rows if item["name"] == name and item["block"] == 512)
        entry = canonical["t7_60hz"][key]
        check(row["on_sha256"] == entry["auto_gain_on_sha256"],
              f"{name} @ 512 AG-on WAV differs from the canonical render")
        check(row["off_sha256"] == entry["auto_gain_off_sha256"],
              f"{name} @ 512 AG-off WAV differs from the canonical render")

    # Block-size independence at the file level, not just in the statistics.
    for stimulus in STIMULI:
        on_hashes = {row["on_sha256"] for row in rows if row["name"] == stimulus}
        off_hashes = {row["off_sha256"] for row in rows if row["name"] == stimulus}
        check(len(on_hashes) == 1,
              f"{stimulus}: {len(on_hashes)} distinct AG-on WAV hashes across block sizes")
        check(len(off_hashes) == 1,
              f"{stimulus}: {len(off_hashes)} distinct AG-off WAV hashes across block sizes")
        check(document["summary"]["distinct_wav_hashes"][stimulus]
              == {"on": len(on_hashes), "off": len(off_hashes)},
              f"{stimulus}: summary hash counts disagree with the rows")

    if RENDERER.exists():
        check(sha256(RENDERER) == EXPECTED_SHA, "renderer binary SHA changed")
    else:
        print(f"skip: renderer binary absent ({RENDERER})")

    missing = 0
    for row in rows:
        for key, hash_key in (("on_sha256", "on"), ("off_sha256", "off")):
            name = f"{row['name']}-ag-{hash_key}-b{row['block']:04d}.wav"
            path = Path("/tmp/yinyeng-t7-autogain-20261024/block-sweep") / name
            if not path.exists():
                missing += 1
                continue
            check(sha256(path) == row[key], f"{name}: WAV hash differs from JSON")
    if missing:
        print(f"skip: {missing} sweep WAV(s) absent under /tmp (expected after cleanup)")

    print(f"{checks} checks, {len(failures)} failure(s)")
    for failure in failures:
        print(f"  FAIL {failure}")
    if failures:
        raise SystemExit(1)
    print("PASS: T7 60 Hz contract holds at every swept block size, "
          "and every block size wrote byte-identical audio")


if __name__ == "__main__":
    main()
