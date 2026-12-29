from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import re
import tomllib
from typing import Any

from .errors import ConfigError

MAX_CONFIG_BYTES = 1024 * 1024
TOKEN_PATTERN = re.compile(r"\{[A-Za-z0-9_.:-]+\}")
KNOWN_NATIVE_CHECKS = frozenset({"native.ctest"})


@dataclass(frozen=True)
class ProjectConfig:
    path: Path
    project_root: Path
    data: dict[str, Any]

    @property
    def project_id(self) -> str:
        return str(self.data["project_id"])


def load_config(path: str | Path) -> ProjectConfig:
    config_path = Path(path).expanduser().resolve()
    try:
        size = config_path.stat().st_size
    except OSError as exc:
        raise ConfigError(f"cannot read config: {config_path}: {exc}") from exc
    if size > MAX_CONFIG_BYTES:
        raise ConfigError(f"config exceeds {MAX_CONFIG_BYTES} bytes: {config_path}")

    try:
        with config_path.open("rb") as handle:
            data = tomllib.load(handle)
    except (OSError, tomllib.TOMLDecodeError) as exc:
        raise ConfigError(f"invalid TOML config: {config_path}: {exc}") from exc

    if data.get("schema_version") != 1:
        raise ConfigError("project config schema_version must be 1")
    for key in ("project_id", "kind", "adapter"):
        if key not in data:
            raise ConfigError(f"project config is missing {key!r}")
    if not isinstance(data["project_id"], str) or not data["project_id"].strip():
        raise ConfigError("project_id must be a non-empty string")
    adapter = data["adapter"]
    if not isinstance(adapter, dict) or adapter.get("protocol") != 1:
        raise ConfigError("adapter protocol must be 1")
    expand_argv(adapter.get("command", []), {"project_root": "x", "build_dir": "y"})
    if not isinstance(data.get("cases", []), list):
        raise ConfigError("cases must be an array of tables")
    if not isinstance(data.get("rules", []), list):
        raise ConfigError("rules must be an array of tables")
    if not isinstance(data.get("suites", []), list):
        raise ConfigError("suites must be an array of tables")

    root_value = data.get("project_root")
    project_root = (
        (config_path.parent / root_value).resolve()
        if isinstance(root_value, str)
        else config_path.parent.parent.resolve()
    )
    config = ProjectConfig(path=config_path, project_root=project_root, data=data)
    validate_references(config)
    return config


def validate_references(config: ProjectConfig) -> None:
    data = config.data
    case_ids = _unique_ids(data.get("cases", []), "case")
    rule_ids = _unique_ids(data.get("rules", []), "rule")
    suite_ids = _unique_ids(data.get("suites", []), "suite")
    for rule in data.get("rules", []):
        if "metric" not in rule or "operator" not in rule:
            raise ConfigError(f"rule {rule.get('id')!r} needs metric and operator")
        refs = []
        if "case" in rule:
            refs.append(rule["case"])
        refs.extend(rule.get("case_group", []))
        missing = [item for item in refs if item not in case_ids]
        if missing:
            raise ConfigError(f"rule {rule['id']!r} references missing cases: {missing}")
    for case in data.get("cases", []):
        for field in ("fixture", "sample_rate", "duration_samples", "block_pattern"):
            if field not in case:
                raise ConfigError(f"case {case['id']!r} is missing {field!r}")
        duration = case["duration_samples"]
        warmup = case.get("warmup_samples", 0)
        if not isinstance(duration, int) or isinstance(duration, bool) or duration <= 0:
            raise ConfigError(f"case {case['id']!r} duration_samples must be a positive integer")
        if not isinstance(warmup, int) or isinstance(warmup, bool) or not 0 <= warmup < duration:
            raise ConfigError(f"case {case['id']!r} warmup_samples must be in [0, duration_samples)")
    for suite in data.get("suites", []):
        parent = suite.get("extends")
        if parent is not None and parent not in suite_ids:
            raise ConfigError(f"suite {suite['id']!r} extends missing suite {parent!r}")
        for check_id in suite.get("required", []) + suite.get("advisory", []):
            if check_id.startswith("native."):
                if check_id not in KNOWN_NATIVE_CHECKS:
                    raise ConfigError(f"suite {suite['id']!r} references unknown native check {check_id!r}")
                continue
            if check_id not in rule_ids:
                raise ConfigError(f"suite {suite['id']!r} references missing rule {check_id!r}")


def _unique_ids(items: list[dict[str, Any]], kind: str) -> set[str]:
    result: set[str] = set()
    for item in items:
        value = item.get("id")
        if not isinstance(value, str) or not value:
            raise ConfigError(f"{kind} is missing a non-empty id")
        if value in result:
            raise ConfigError(f"duplicate {kind} id: {value}")
        result.add(value)
    return result


def resolve_suite(config: ProjectConfig, suite_id: str) -> dict[str, Any]:
    suites = {item["id"]: item for item in config.data.get("suites", [])}
    if suite_id not in suites:
        raise ConfigError(f"unknown suite: {suite_id}")

    visiting: set[str] = set()

    def merge(current_id: str) -> dict[str, list[str]]:
        if current_id in visiting:
            raise ConfigError(f"suite inheritance cycle at {current_id}")
        visiting.add(current_id)
        current = suites[current_id]
        result = {"required": [], "advisory": []}
        parent = current.get("extends")
        if parent:
            result = merge(parent)
        for field in ("required", "advisory"):
            for check_id in current.get(field, []):
                if check_id in result["required"]:
                    # required in parent stays required regardless of child field
                    continue
                if check_id in result["advisory"] and field == "required":
                    # promote advisory to required
                    result["advisory"].remove(check_id)
                    result["required"].append(check_id)
                elif check_id not in result[field]:
                    result[field].append(check_id)
        visiting.remove(current_id)
        return result

    merged = merge(suite_id)
    return {"id": suite_id, **merged}


def expand_argv(argv: list[str], tokens: dict[str, str]) -> list[str]:
    if not isinstance(argv, list) or not argv or not all(isinstance(v, str) for v in argv):
        raise ConfigError("command must be a non-empty argv array")
    expanded: list[str] = []
    for item in argv:
        value = item
        for token, replacement in tokens.items():
            value = value.replace("{" + token + "}", replacement)
        unresolved = TOKEN_PATTERN.findall(value)
        if unresolved:
            raise ConfigError(f"command contains unresolved tokens: {unresolved}")
        expanded.append(value)
    return expanded
