#!/usr/bin/env python3
from __future__ import annotations

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import time

PROTOCOL_VERSION = 1
MAX_PLAN_BYTES = 16 * 1024 * 1024
SAFE_CASE_ID = re.compile(r"^[A-Za-z0-9_.-]+$")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(prog="yinyeng-aqg-adapter")
    parser.add_argument("--renderer", required=True)
    commands = parser.add_subparsers(dest="command", required=True)
    describe = commands.add_parser("describe")
    describe.add_argument("--output", required=True)
    run = commands.add_parser("run")
    run.add_argument("--plan", required=True)
    run.add_argument("--output-dir", required=True)
    return parser.parse_args()


def write_json(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, indent=2, sort_keys=True, allow_nan=False) + "\n", encoding="utf-8")


def descriptor(renderer: Path) -> dict:
    ready = renderer.is_file()
    result = {
        "protocol_version": PROTOCOL_VERSION,
        "adapter_id": "com.eonaudio.yinyeng.core",
        "adapter_version": "0.1.0",
        "product_kind": "effect",
        "capabilities": ["audio.render", "parameters", "reset"],
        "channel_layouts": ["stereo"],
        "sample_rates": [44100, 48000, 96000, 192000],
        "renderer": str(renderer.resolve()),
        "ready": ready,
    }
    if not ready:
        result["blocker"] = f"renderer is not built: {renderer}"
    return result


def load_plan(path: Path) -> dict:
    if path.stat().st_size > MAX_PLAN_BYTES:
        raise ValueError("adapter plan is too large")
    plan = json.loads(path.read_text(encoding="utf-8"))
    if plan.get("protocol_version") != PROTOCOL_VERSION:
        raise ValueError(f"protocol_version must be {PROTOCOL_VERSION}")
    if not isinstance(plan.get("cases"), list):
        raise ValueError("plan cases must be an array")
    return plan


def render_case(renderer: Path, case: dict, output_root: Path) -> dict:
    case_id = case.get("id")
    if not isinstance(case_id, str) or not SAFE_CASE_ID.fullmatch(case_id):
        raise ValueError(f"unsafe case id: {case_id!r}")
    relative = Path("audio") / f"{case_id}.wav"
    output = (output_root / relative).resolve()
    if not output.is_relative_to(output_root):
        raise ValueError(f"case output escapes root: {case_id}")
    parameters = case.get("parameters", {})
    block_pattern = case.get("block_pattern")
    if not isinstance(block_pattern, list) or not block_pattern:
        raise ValueError(f"case {case_id} has no block pattern")

    command = [
        str(renderer),
        "--output", str(output),
        "--fixture", str(case["fixture"]),
        "--sample-rate", str(case["sample_rate"]),
        "--duration-samples", str(case["duration_samples"]),
        "--block-pattern", ",".join(str(value) for value in block_pattern),
        "--frequency-hz", str(case.get("frequency_hz", 0.0)),
        "--frequency2-hz", str(case.get("frequency2_hz", 0.0)),
        "--amplitude", str(case.get("amplitude", 1.0)),
        "--decay-per-duration", str(case.get("decay_per_duration", 3.0)),
        "--yin", str(parameters.get("yin", 0.0)),
        "--yang", str(parameters.get("yang", 0.0)),
        "--input-db", str(parameters.get("inputDb", 0.0)),
        "--mix", str(parameters.get("mix", 1.0)),
        "--output-db", str(parameters.get("outputDb", 0.0)),
        "--auto-gain", "true" if parameters.get("autoGain", False) else "false",
        "--bypass", "true" if parameters.get("bypass", False) else "false",
        "--quality", str(parameters.get("quality", 1)),
    ]
    started = time.perf_counter_ns()
    completed = subprocess.run(command, text=True, capture_output=True, timeout=30, check=False)
    elapsed = time.perf_counter_ns() - started
    if completed.returncode != 0:
        return {
            "id": case_id,
            "status": "failed",
            "elapsed_ns": elapsed,
            "diagnostics": [
                f"renderer exited {completed.returncode}",
                completed.stderr.strip()[:2000],
            ],
        }
    return {
        "id": case_id,
        "status": "rendered",
        "output_audio": relative.as_posix(),
        "elapsed_ns": elapsed,
        "diagnostics": [],
    }


def main() -> int:
    args = parse_args()
    renderer = Path(args.renderer).expanduser().resolve()
    try:
        if args.command == "describe":
            write_json(Path(args.output), descriptor(renderer))
            return 0

        if not renderer.is_file():
            raise FileNotFoundError(f"renderer is not built: {renderer}")
        plan = load_plan(Path(args.plan))
        output_root = Path(args.output_dir).expanduser().resolve()
        output_root.mkdir(parents=True, exist_ok=True)
        results = []
        failed = False
        for case in plan["cases"]:
            try:
                result = render_case(renderer, case, output_root)
            except (KeyError, TypeError, ValueError, OSError, subprocess.TimeoutExpired) as exc:
                result = {
                    "id": str(case.get("id", "unknown")),
                    "status": "failed",
                    "diagnostics": [str(exc)],
                }
            failed = failed or result["status"] != "rendered"
            results.append(result)
        write_json(
            output_root / "adapter-result.json",
            {
                "protocol_version": PROTOCOL_VERSION,
                "adapter_id": "com.eonaudio.yinyeng.core",
                "cases": results,
            },
        )
        return 4 if failed else 0
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"yinyeng-aqg-adapter: {exc}", file=sys.stderr)
        return 5


if __name__ == "__main__":
    raise SystemExit(main())
