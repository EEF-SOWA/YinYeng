#!/usr/bin/env python3
"""Verify the T7 v2 JSON against its artifacts and the earlier T7 run."""

from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path


BASE = Path(__file__).resolve().parent
V2_PATH = BASE / "t7-auto-gain-v2.json"
V1_PATH = BASE / "t7-auto-gain.json"
THRESHOLD_DB = 0.3


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def main() -> int:
    payload = json.loads(V2_PATH.read_text())
    legacy = json.loads(V1_PATH.read_text())
    errors: list[str] = []
    float_count = 0
    referenced: set[Path] = set()

    def walk(value: object, location: str) -> None:
        nonlocal float_count
        if isinstance(value, dict):
            path_value = value.get("path")
            expected = value.get("sha256")
            if isinstance(path_value, str) and isinstance(expected, str):
                path = Path(path_value)
                referenced.add(path)
                if not path.is_file():
                    errors.append(f"missing artifact {location}: {path}")
                elif sha256(path) != expected:
                    errors.append(f"hash mismatch {location}: {path}")
            for key, child in value.items():
                if isinstance(child, str) and key.endswith("_wav"):
                    path = Path(child)
                    referenced.add(path)
                    if not path.is_file():
                        errors.append(f"missing artifact {location}.{key}: {path}")
                    sha_key = key[:-4] + "_sha256"
                    expected = value.get(sha_key)
                    if isinstance(expected, str) and path.is_file():
                        if sha256(path) != expected:
                            errors.append(f"hash mismatch {location}.{key}: {path}")
                walk(child, f"{location}.{key}")
        elif isinstance(value, list):
            for index, child in enumerate(value):
                walk(child, f"{location}[{index}]")
        elif isinstance(value, float):
            float_count += 1
            if not math.isfinite(value):
                errors.append(f"non-finite float at {location}: {value}")

    walk(payload, "$")

    renderer = Path(payload["renderer"])
    if not renderer.is_file():
        errors.append(f"missing renderer: {renderer}")
    elif sha256(renderer) != payload["renderer_sha256"]:
        errors.append("renderer hash does not match JSON")

    formal = payload["t7_60hz"]
    checks = {
        "hot": formal["hot"]["on"]["primary_100ms"]["range_db"],
        "mid": formal["mid"]["on"]["primary_100ms"]["range_db"],
        "dual-linked": formal["dual_mono"]["on"]["linked_100ms"]["range_db"],
    }
    for label, range_db in checks.items():
        if range_db > THRESHOLD_DB:
            errors.append(f"T7 threshold exceeded for {label}: {range_db}")
    if formal["pass"] is not True:
        errors.append("formal T7 verdict is not PASS")

    for name in ("hot", "mid"):
        old = legacy["cases"][name]
        new = formal[name]
        for suffix in ("on_sha256", "off_sha256"):
            old_key = "auto_gain_" + suffix
            new_key = "auto_gain_" + suffix
            if old[old_key] != new[new_key]:
                errors.append(f"legacy mismatch for {name}.{suffix}")
        for metric in ("count", "min_db", "max_db", "range_db", "median_db",
                       "max_abs_deviation_db"):
            if old["on"]["primary_100ms"][metric] != new["on"]["primary_100ms"][metric]:
                errors.append(f"legacy envelope mismatch for {name}.on.{metric}")
    for legacy_key, new_key in (("dual_mono", "dual_mono"), ("step_response", "step_response")):
        for suffix in ("on_sha256", "off_sha256"):
            old_key = "auto_gain_" + suffix
            if legacy[legacy_key][old_key] != formal[new_key][old_key]:
                errors.append(f"legacy mismatch for {legacy_key}.{suffix}")

    if errors:
        for error in errors:
            print(f"FAIL: {error}")
        return 1

    print(f"OK: {float_count} finite floats")
    print(f"OK: {len(referenced)} unique WAV paths present; all recorded hashes matched")
    print(f"OK: renderer SHA256 {payload['renderer_sha256']}")
    print("OK: formal T7 hot/mid/dual-linked <= 0.3 dB")
    print("OK: formal T7 WAVs and envelope numbers match the earlier run exactly")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
