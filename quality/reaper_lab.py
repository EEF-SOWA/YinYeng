"""Candidate configuration contract for the YinYeng REAPER DSP lab.

The lab stores every tuning experiment as a strictly validated JSON
document.  Nothing in this module touches audio; it only guarantees that
a candidate file is complete, finite, and safe before it is staged into
REAPER or promoted into the production C++ DSP.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import math
import re
import sys
from dataclasses import dataclass, fields
from pathlib import Path


IDENTIFIER_PATTERN = re.compile(r"^[a-z0-9][a-z0-9-]{2,63}$")


@dataclass(frozen=True)
class Candidate:
    schema_version: int
    identifier: str
    lowpass_cutoff_hz: float
    low_band_gain: float
    harmonic_drive_lowpass_hz: float
    transient_attack_ms: float
    transient_release_ms: float
    attack_attenuation: float
    engine_attack_ms: float
    engine_release_ms: float
    drive_per_macro: float
    program_weight_floor: float
    program_weight_scale: float
    program_envelope_scale: float
    odd3_weight: float
    odd5_weight: float
    even2_weight: float
    even4_weight: float
    even_normalisation: float
    circuit_blend: float
    residual_gain: float


def _require_float(payload: dict, key: str) -> float:
    value = payload[key]
    if not isinstance(value, (int, float)) or isinstance(value, bool):
        raise ValueError(f"candidate field {key!r} must be a number")
    value = float(value)
    if not math.isfinite(value):
        raise ValueError(f"candidate field {key!r} must be finite")
    return value


def parse_candidate(payload: object) -> Candidate:
    if not isinstance(payload, dict):
        raise ValueError("candidate payload must be a JSON object")
    numeric_fields = {f.name for f in fields(Candidate)} - {"identifier", "schema_version"}
    expected = numeric_fields | {"id", "schema_version"}
    unknown = set(payload) - expected
    if unknown:
        raise ValueError(f"unknown candidate field(s): {sorted(unknown)}")
    missing = expected - set(payload)
    if missing:
        raise ValueError(f"missing candidate field(s): {sorted(missing)}")
    identifier = payload["id"]
    if not isinstance(identifier, str) or not IDENTIFIER_PATTERN.match(identifier):
        raise ValueError("candidate id must match [a-z0-9][a-z0-9-]{2,63}")
    schema_version = payload["schema_version"]
    if not isinstance(schema_version, int) or isinstance(schema_version, bool):
        raise ValueError("schema_version must be an integer")
    if schema_version != 1:
        raise ValueError("unsupported candidate schema_version")
    values = {key: _require_float(payload, key) for key in numeric_fields}

    ranges = {
        "lowpass_cutoff_hz": (20.0, 20000.0),
        "low_band_gain": (0.0, 4.0),
        "harmonic_drive_lowpass_hz": (2000.0, 24000.0),
        "transient_attack_ms": (0.1, 50.0),
        "transient_release_ms": (5.0, 500.0),
        "attack_attenuation": (0.0, 1.0),
        "engine_attack_ms": (0.1, 50.0),
        "engine_release_ms": (5.0, 500.0),
        "drive_per_macro": (0.0, 5.0),
        "program_weight_floor": (0.0, 1.0),
        "program_weight_scale": (0.0, 1.5),
        "program_envelope_scale": (0.0, 10.0),
        "even_normalisation": (0.0, 2.0),
        "circuit_blend": (0.0, 1.0),
        "residual_gain": (0.0, 2.0),
    }
    for key, (low, high) in ranges.items():
        if not low <= values[key] <= high:
            raise ValueError(f"candidate field {key!r}={values[key]} outside safe range [{low}, {high}]")
    if abs(values["odd3_weight"] + values["odd5_weight"] - 1.0) > 1e-9:
        raise ValueError("odd weights must sum to one")
    if abs(values["even2_weight"] + values["even4_weight"] - 1.0) > 1e-9:
        raise ValueError("even weights must sum to one")
    return Candidate(identifier=identifier, schema_version=schema_version, **values)


def sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(65536), b""):
            digest.update(chunk)
    return digest.hexdigest()


def load_candidate(path: Path) -> Candidate:
    with path.open("r", encoding="utf-8") as handle:
        return parse_candidate(json.load(handle))


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="YinYeng REAPER DSP lab candidate tool")
    subparsers = parser.add_subparsers(dest="command", required=True)
    validate = subparsers.add_parser("validate", help="validate a candidate JSON file")
    validate.add_argument("candidate", type=Path)
    args = parser.parse_args(argv)
    if args.command == "validate":
        candidate = load_candidate(args.candidate)
        print(f"OK {candidate.identifier}")
        return 0
    print(f"command not implemented yet: {args.command}", file=sys.stderr)
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
