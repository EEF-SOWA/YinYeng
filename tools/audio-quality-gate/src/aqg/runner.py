from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime, timezone
import hashlib
import os
from pathlib import Path
import platform
import shutil
import subprocess
import tempfile
from typing import Any

from . import __version__
from .analysis import analyze_case
from .config import ProjectConfig, expand_argv, resolve_suite
from .errors import AnalysisError, ProtocolError
from .gates import evaluate_rule, overall_status
from .protocol import contained_path, read_json, require_protocol, write_json
from .reporting import write_reports


def _clear_directory(path: Path) -> None:
    """Remove all files and subdirectories inside path, but keep path itself."""
    if not path.is_dir():
        return
    for child in path.iterdir():
        if child.is_dir():
            _clear_directory(child)
            child.rmdir()
        else:
            child.unlink()


@dataclass(frozen=True)
class CommandResult:
    status: str
    returncode: int | None
    stdout: str
    stderr: str
    reason: str = ""


def build_tokens(config: ProjectConfig, build_dir: str | Path) -> dict[str, str]:
    return {
        "project_root": str(config.project_root),
        "build_dir": str(Path(build_dir).expanduser().resolve()),
    }


def compile_plan(config: ProjectConfig, suite_id: str, run_id: str) -> dict[str, Any]:
    suite = resolve_suite(config, suite_id)
    selected = set(suite["required"] + suite["advisory"])
    rules = {rule["id"]: rule for rule in config.data.get("rules", [])}
    needed_cases: list[str] = []
    for check_id in suite["required"] + suite["advisory"]:
        rule = rules.get(check_id)
        if not rule:
            continue
        refs = [rule["case"]] if "case" in rule else list(rule.get("case_group", []))
        for case_id in refs:
            if case_id not in needed_cases:
                needed_cases.append(case_id)
    cases = [case for case in config.data.get("cases", []) if case["id"] in needed_cases]
    return {
        "protocol_version": 1,
        "run_id": run_id,
        "project_id": config.project_id,
        "suite": suite,
        "checks": sorted(selected),
        "cases": cases,
    }


def doctor(config: ProjectConfig, build_dir: str | Path) -> dict[str, Any]:
    tokens = build_tokens(config, build_dir)
    command = expand_argv(config.data["adapter"]["command"], tokens)
    checks = [
        {
            "name": "config",
            "status": "PASS",
            "detail": f"schema v{config.data['schema_version']} {config.project_id}",
        }
    ]
    executable = command[0]
    found = Path(executable).exists() if os.path.isabs(executable) else shutil.which(executable) is not None
    checks.append(
        {
            "name": "adapter-command",
            "status": "PASS" if found else "BLOCKED",
            "detail": executable,
        }
    )
    if not found:
        return {"status": "INCOMPLETE", "checks": checks}

    with tempfile.TemporaryDirectory(prefix="aqg-doctor-") as temp:
        descriptor = Path(temp) / "descriptor.json"
        result = run_command(
            command + ["describe", "--output", str(descriptor)],
            cwd=config.project_root,
            timeout=int(config.data["adapter"].get("timeout_seconds", 60)),
        )
        if result.status != "PASS":
            checks.append({"name": "adapter-describe", "status": result.status, "detail": result.reason})
        else:
            try:
                value = read_json(descriptor)
                require_protocol(value, "adapter descriptor")
                ready = value.get("ready", True)
                checks.append({
                    "name": "adapter-describe",
                    "status": "PASS" if ready else "BLOCKED",
                    "detail": str(value.get("adapter_id", "unknown"))
                    if ready else str(value.get("blocker", "adapter is not ready")),
                })
            except ProtocolError as exc:
                checks.append({"name": "adapter-describe", "status": "ERROR", "detail": str(exc)})
    status = "PASSED" if all(item["status"] == "PASS" for item in checks) else "INCOMPLETE"
    return {"status": status, "checks": checks}


def run_quality(
    config: ProjectConfig,
    suite_id: str,
    build_dir: str | Path,
    report_dir: str | Path,
) -> dict[str, Any]:
    target = Path(report_dir).expanduser().resolve()
    target.mkdir(parents=True, exist_ok=True)
    _clear_directory(target)
    (target / "logs").mkdir(exist_ok=True)
    adapter_output = target / "adapter"
    adapter_output.mkdir(exist_ok=True)

    now = datetime.now(timezone.utc)
    run_id = now.strftime("%Y-%m-%dT%H%M%SZ")
    suite = resolve_suite(config, suite_id)
    plan = compile_plan(config, suite_id, run_id)
    plan_path = target / "adapter-plan.json"
    write_json(plan_path, plan)

    checks: list[dict[str, Any]] = []
    metrics_by_case: dict[str, dict[str, Any]] = {}
    tokens = build_tokens(config, build_dir)
    adapter_command = expand_argv(config.data["adapter"]["command"], tokens)
    adapter_timeout = int(config.data["adapter"].get("timeout_seconds", 120))

    descriptor_path = target / "adapter-descriptor.json"
    describe_result = run_command(
        adapter_command + ["describe", "--output", str(descriptor_path)],
        cwd=config.project_root,
        timeout=adapter_timeout,
        log_path=target / "logs" / "adapter-describe.log",
    )
    adapter_ready = describe_result.status == "PASS"
    if adapter_ready:
        try:
            descriptor = read_json(descriptor_path)
            require_protocol(descriptor, "adapter descriptor")
            if descriptor.get("ready", True):
                checks.append(_infrastructure_check("adapter.protocol", "PASS"))
            else:
                adapter_ready = False
                checks.append(_infrastructure_check(
                    "adapter.protocol", "BLOCKED", str(descriptor.get("blocker", "adapter is not ready"))
                ))
        except ProtocolError as exc:
            adapter_ready = False
            checks.append(_infrastructure_check("adapter.protocol", "ERROR", str(exc)))
    else:
        checks.append(
            _infrastructure_check("adapter.protocol", describe_result.status, describe_result.reason)
        )

    if adapter_ready:
        adapter_result = run_command(
            adapter_command
            + ["run", "--plan", str(plan_path), "--output-dir", str(adapter_output)],
            cwd=config.project_root,
            timeout=adapter_timeout,
            log_path=target / "logs" / "adapter-run.log",
        )
        if adapter_result.status != "PASS":
            adapter_status = "ERROR" if adapter_result.status == "FAIL" else adapter_result.status
            checks.append(
                _infrastructure_check("adapter.run", adapter_status, adapter_result.reason)
            )
        else:
            try:
                result = read_json(adapter_output / "adapter-result.json")
                require_protocol(result, "adapter result")
                rendered = {item["id"]: item for item in result.get("cases", [])}
                for case in plan["cases"]:
                    item = rendered.get(case["id"])
                    if not item or item.get("status") != "rendered":
                        continue
                    wav_path = contained_path(adapter_output, str(item["output_audio"]))
                    metrics_by_case[case["id"]] = analyze_case(case, wav_path)
                checks.append(_infrastructure_check("adapter.run", "PASS"))
            except (ProtocolError, AnalysisError, KeyError, TypeError) as exc:
                checks.append(_infrastructure_check("adapter.run", "ERROR", str(exc)))

    selected_severity = {
        check_id: "required" for check_id in suite["required"]
    } | {check_id: "advisory" for check_id in suite["advisory"]}

    if "native.ctest" in selected_severity:
        checks.append(
            _run_native_check(config, tokens, target, selected_severity["native.ctest"])
        )

    rules = {rule["id"]: rule for rule in config.data.get("rules", [])}
    adapter_failed = any(
        check["check_id"].startswith("adapter.") and check["status"] != "PASS" for check in checks
    )
    for check_id in suite["required"] + suite["advisory"]:
        if check_id.startswith("native."):
            continue
        if adapter_failed:
            checks.append(
                {
                    "check_id": check_id,
                    "tier": rules[check_id].get("tier", "Q1"),
                    "severity": selected_severity[check_id],
                    "status": "NOT_RUN",
                    "reason": "adapter did not produce a complete render set",
                    "measurements": [],
                }
            )
        else:
            checks.append(evaluate_rule(rules[check_id], metrics_by_case, selected_severity[check_id]))

    revision, dirty = _git_state(config.project_root)
    report = {
        "schema_version": 1,
        "run_id": run_id,
        "created_at": now.isoformat(),
        "tool": {"name": "aqg", "version": __version__},
        "project": {
            "id": config.project_id,
            "revision": revision,
            "dirty": dirty,
            "config_sha256": hashlib.sha256(config.path.read_bytes()).hexdigest(),
        },
        "environment": {
            "platform": platform.platform(),
            "machine": platform.machine(),
            "python": platform.python_version(),
        },
        "suite": suite_id,
        "checks": checks,
        "metrics": metrics_by_case,
    }
    report["overall_status"] = overall_status(checks)
    write_reports(target, report)
    return report


def run_command(
    argv: list[str],
    cwd: str | Path,
    timeout: int,
    log_path: str | Path | None = None,
) -> CommandResult:
    try:
        completed = subprocess.run(
            argv,
            cwd=cwd,
            text=True,
            capture_output=True,
            timeout=timeout,
            check=False,
        )
        result = CommandResult(
            status="PASS" if completed.returncode == 0 else "FAIL",
            returncode=completed.returncode,
            stdout=completed.stdout,
            stderr=completed.stderr,
            reason="" if completed.returncode == 0 else f"command exited {completed.returncode}",
        )
    except FileNotFoundError as exc:
        result = CommandResult("BLOCKED", None, "", "", f"executable not found: {exc.filename}")
    except subprocess.TimeoutExpired as exc:
        result = CommandResult(
            "ERROR",
            None,
            exc.stdout or "",
            exc.stderr or "",
            f"command timed out after {timeout}s",
        )
    except OSError as exc:
        result = CommandResult("ERROR", None, "", "", f"cannot run command: {exc}")
    if log_path is not None:
        target = Path(log_path)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_text(
            "argv: " + repr(argv) + "\n"
            + "status: " + result.status + "\n"
            + "reason: " + result.reason + "\n"
            + "stdout:\n" + result.stdout + "\n"
            + "stderr:\n" + result.stderr + "\n",
            encoding="utf-8",
        )
    return result


def _run_native_check(
    config: ProjectConfig,
    tokens: dict[str, str],
    report_dir: Path,
    severity: str,
) -> dict[str, Any]:
    native = config.data.get("native", {}).get("ctest")
    if not native or "command" not in native:
        return {
            "check_id": "native.ctest",
            "tier": "Q0",
            "severity": severity,
            "status": "BLOCKED",
            "reason": "native.ctest command is not configured",
            "measurements": [],
        }
    command = expand_argv(native["command"], tokens)
    result = run_command(
        command,
        cwd=config.project_root,
        timeout=int(native.get("timeout_seconds", 300)),
        log_path=report_dir / "logs" / "native.ctest.log",
    )
    return {
        "check_id": "native.ctest",
        "tier": "Q0",
        "severity": severity,
        "status": result.status,
        "reason": result.reason,
        "returncode": result.returncode,
        "measurements": [],
    }


def _infrastructure_check(check_id: str, status: str, reason: str = "") -> dict[str, Any]:
    return {
        "check_id": check_id,
        "tier": "Q1",
        "severity": "required",
        "status": status,
        "reason": reason,
        "measurements": [],
    }


def _git_state(project_root: Path) -> tuple[str, bool]:
    revision = "unknown"
    dirty = False
    try:
        rev = subprocess.run(
            ["git", "rev-parse", "--short=12", "HEAD"],
            cwd=project_root,
            text=True,
            capture_output=True,
            timeout=5,
            check=False,
        )
        if rev.returncode == 0:
            revision = rev.stdout.strip()
        status = subprocess.run(
            ["git", "status", "--porcelain"],
            cwd=project_root,
            text=True,
            capture_output=True,
            timeout=5,
            check=False,
        )
        dirty = status.returncode == 0 and bool(status.stdout.strip())
    except (OSError, subprocess.TimeoutExpired):
        pass
    return revision, dirty
