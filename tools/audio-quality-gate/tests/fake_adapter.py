from __future__ import annotations

import argparse
import json
import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "src"))
from aqg.wavfile import write_float32_wav


def main() -> int:
    parser = argparse.ArgumentParser()
    commands = parser.add_subparsers(dest="command", required=True)
    describe = commands.add_parser("describe")
    describe.add_argument("--output", required=True)
    run = commands.add_parser("run")
    run.add_argument("--plan", required=True)
    run.add_argument("--output-dir", required=True)
    args = parser.parse_args()

    if args.command == "describe":
        Path(args.output).write_text(
            json.dumps({"protocol_version": 1, "adapter_id": "test.fake"}), encoding="utf-8"
        )
        return 0

    plan = json.loads(Path(args.plan).read_text(encoding="utf-8"))
    output = Path(args.output_dir)
    audio_dir = output / "audio"
    audio_dir.mkdir(parents=True, exist_ok=True)
    results = []
    for case in plan["cases"]:
        frames = case["duration_samples"]
        rate = case["sample_rate"]
        frequency = case.get("frequency_hz", 0.0)
        amplitude = case.get("amplitude", 1.0)
        samples = [
            amplitude * math.sin(2.0 * math.pi * frequency * index / rate)
            for index in range(frames)
        ]
        relative = f"audio/{case['id']}.wav"
        write_float32_wav(output / relative, rate, [samples])
        results.append({"id": case["id"], "status": "rendered", "output_audio": relative})
    (output / "adapter-result.json").write_text(
        json.dumps({"protocol_version": 1, "adapter_id": "test.fake", "cases": results}),
        encoding="utf-8",
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
