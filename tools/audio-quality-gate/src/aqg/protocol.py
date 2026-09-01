from __future__ import annotations

import json
from pathlib import Path
from typing import Any

from .errors import ProtocolError

PROTOCOL_VERSION = 1
MAX_JSON_BYTES = 16 * 1024 * 1024


def read_json(path: str | Path) -> dict[str, Any]:
    source = Path(path)
    try:
        if source.stat().st_size > MAX_JSON_BYTES:
            raise ProtocolError(f"JSON exceeds {MAX_JSON_BYTES} bytes: {source}")
        value = json.loads(source.read_text(encoding="utf-8"))
    except ProtocolError:
        raise
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as exc:
        raise ProtocolError(f"cannot read JSON {source}: {exc}") from exc
    if not isinstance(value, dict):
        raise ProtocolError(f"JSON root must be an object: {source}")
    return value


def write_json(path: str | Path, value: dict[str, Any]) -> None:
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(
        json.dumps(value, indent=2, sort_keys=True, allow_nan=False) + "\n",
        encoding="utf-8",
    )


def require_protocol(value: dict[str, Any], label: str) -> None:
    if value.get("protocol_version") != PROTOCOL_VERSION:
        raise ProtocolError(f"{label} protocol_version must be {PROTOCOL_VERSION}")


def contained_path(root: str | Path, relative: str) -> Path:
    base = Path(root).resolve()
    candidate = (base / relative).resolve()
    if not candidate.is_relative_to(base):
        raise ProtocolError(f"adapter output escapes its root: {relative}")
    return candidate
