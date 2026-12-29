from __future__ import annotations

import argparse
import json
from pathlib import Path
import sys

from . import __version__
from .config import load_config
from .errors import AQGError
from .protocol import read_json
from .reporting import junit_report, markdown_report
from .runner import compile_plan, doctor, run_quality


def parser() -> argparse.ArgumentParser:
    root = argparse.ArgumentParser(prog="aqg", description="Audio Quality Gate")
    root.add_argument("--version", action="version", version=f"aqg {__version__}")
    commands = root.add_subparsers(dest="command", required=True)

    doctor_parser = commands.add_parser("doctor", help="check config and adapter availability")
    _project_args(doctor_parser, suite=False)

    plan_parser = commands.add_parser("plan", help="compile and print an immutable adapter plan")
    _project_args(plan_parser, suite=True)

    run_parser = commands.add_parser("run", help="render, analyze, gate, and report")
    _project_args(run_parser, suite=True)
    run_parser.add_argument("--report-dir", required=True, help="new directory for this run")

    report_parser = commands.add_parser("report", help="project a canonical report")
    report_parser.add_argument("--input", required=True)
    report_parser.add_argument("--format", choices=("json", "markdown", "junit"), required=True)
    report_parser.add_argument("--output")
    return root


def _project_args(command: argparse.ArgumentParser, suite: bool) -> None:
    command.add_argument("--config", default="quality/aqg.toml")
    command.add_argument("--build-dir", required=True)
    if suite:
        command.add_argument("--suite", default="core")


def main(argv: list[str] | None = None) -> int:
    args = parser().parse_args(argv)
    try:
        if args.command == "report":
            report = read_json(args.input)
            rendered = {
                "json": lambda: json.dumps(report, indent=2, sort_keys=True) + "\n",
                "markdown": lambda: markdown_report(report),
                "junit": lambda: junit_report(report),
            }[args.format]()
            if args.output:
                Path(args.output).write_text(rendered, encoding="utf-8")
            else:
                print(rendered, end="")
            return 0

        config = load_config(args.config)
        if args.command == "doctor":
            result = doctor(config, args.build_dir)
            for check in result["checks"]:
                print(f"{check['status']:10} {check['name']}: {check['detail']}")
            return 0 if result["status"] == "PASSED" else 2
        if args.command == "plan":
            print(json.dumps(compile_plan(config, args.suite, "preview"), indent=2, sort_keys=True))
            return 0
        if args.command == "run":
            report = run_quality(config, args.suite, args.build_dir, args.report_dir)
            print(f"AQG {report['overall_status']}: {Path(args.report_dir).resolve() / 'report.md'}")
            return {"PASSED": 0, "FAILED": 1, "INCOMPLETE": 2}[report["overall_status"]]
    except AQGError as exc:
        print(f"aqg: {exc}", file=sys.stderr)
        return 3
    except Exception as exc:  # Keep unexpected infrastructure failures distinct.
        print(f"aqg internal error: {exc}", file=sys.stderr)
        return 4
    return 3
