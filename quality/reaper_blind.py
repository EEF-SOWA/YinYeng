"""Anonymous, immutable listening packs and fail-closed preference scoring.

Input stems must already be time-aligned and level-matched. This module copies
PCM samples without descriptive WAV chunks; it never changes audio gain.
"""
from __future__ import annotations

import csv
import hashlib
import json
import math
import random
import re
import shutil
import uuid
import wave
from dataclasses import dataclass
from pathlib import Path

SETTINGS = {"yin", "yang", "balanced"}
HEADER = ("trial", "choice", "confidence", "note")
CONTROLLER = Path(__file__).resolve().parents[1] / "reaper/Scripts/EON/yinyeng_blind_ab.lua"


@dataclass(frozen=True)
class BlindTrial:
    source: str
    setting: str
    baseline: Path
    candidate: Path
    rms_delta_db: float
    loudness_delta_lu: float


@dataclass(frozen=True)
class BlindSession:
    root: Path
    public_json: Path
    private_key: Path
    trial_ids: tuple[str, ...]


@dataclass(frozen=True)
class PreferenceResult:
    candidate_wins: int
    baseline_wins: int
    ties: int
    regressions: int
    accepted: bool


def digest(path: Path) -> str:
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def _pcm_info(path: Path) -> tuple:
    with wave.open(str(path), "rb") as audio:
        info = (audio.getnchannels(), audio.getsampwidth(),
                audio.getframerate(), audio.getnframes())
        if info[0] not in (1, 2) or info[1] not in (2, 3, 4) or info[3] == 0:
            raise ValueError("requires nonempty mono/stereo 16/24/32-bit PCM WAV")
        raw = audio.readframes(info[3])
        if len(raw) != info[0] * info[1] * info[3]:
            raise ValueError("truncated WAV")
    return info


def _anonymous_copy(source: Path, destination: Path) -> None:
    with wave.open(str(source), "rb") as src, wave.open(str(destination), "wb") as dst:
        dst.setparams(src.getparams())
        while data := src.readframes(65536):
            dst.writeframesraw(data)


def make_blind_session(
    trials: list[BlindTrial], out_root: Path, *, seed: int | None = None,
    objective_passed: bool = False, purpose: str = "confirmation",
) -> BlindSession:
    """Seed is a test hook, stored privately. Destination must not exist."""
    if purpose not in {"confirmation", "disposable"}:
        raise ValueError("invalid purpose")
    if not trials:
        raise ValueError("empty trial set")
    pairs = [(t.source, t.setting) for t in trials]
    if len(set(pairs)) != len(pairs):
        raise ValueError("duplicate source/setting")
    if any(not t.source or t.setting not in SETTINGS for t in trials):
        raise ValueError("invalid source/setting")
    if purpose == "confirmation" and (
        len(trials) != 12 or len({t.source for t in trials}) != 4
    ):
        raise ValueError("confirmation requires four sources x three settings")
    for t in trials:
        for value, bound in ((t.rms_delta_db, 0.05), (t.loudness_delta_lu, 0.2)):
            if not math.isfinite(value) or abs(value) > bound:
                raise ValueError("level mismatch exceeds listening contract")
        if _pcm_info(t.baseline) != _pcm_info(t.candidate):
            raise ValueError("WAV format or frame count mismatch")

    root = out_root.resolve()
    root.mkdir(parents=True, exist_ok=False)
    private = root / "private"
    private.mkdir(mode=0o700)
    (root / "audio").mkdir()
    actual_seed = seed if seed is not None else random.SystemRandom().getrandbits(128)
    rng = random.Random(actual_seed)
    order = list(trials)
    rng.shuffle(order)
    slots = ["A"] * (len(trials) // 2) + ["B"] * (len(trials) - len(trials) // 2)
    rng.shuffle(slots)
    public_rows, key_rows = [], []
    for index, (trial, slot) in enumerate(zip(order, slots), 1):
        trial_id = f"t{index:02d}"
        files = {"A": trial.candidate if slot == "A" else trial.baseline,
                 "B": trial.baseline if slot == "A" else trial.candidate}
        row = {"trial": trial_id}
        for side, src in files.items():
            name = f"audio/{trial_id}-{side}.wav"
            _anonymous_copy(src, root / name)
            row[side] = name
        public_rows.append(row)
        key_rows.append({
            "trial": trial_id, "source": trial.source, "setting": trial.setting,
            "candidate_slot": slot, "rms_delta_db": trial.rms_delta_db,
            "loudness_delta_lu": trial.loudness_delta_lu,
            "baseline_sha256": digest(trial.baseline),
            "candidate_sha256": digest(trial.candidate),
            "A_sha256": digest(root / row["A"]), "B_sha256": digest(root / row["B"]),
        })
    public = {"run_id": uuid.uuid4().hex, "trials": public_rows}
    public_json = root / "session.json"
    public_json.write_text(json.dumps(public, indent=2) + "\n")
    private_key = private / "key.json"
    private_key.write_text(json.dumps({
        "run_id": public["run_id"], "seed": actual_seed, "purpose": purpose,
        "objective_passed": objective_passed is True, "trials": key_rows,
        "session_sha256": digest(public_json),
    }, indent=2) + "\n")
    private_key.chmod(0o600)
    with (root / "trials.tsv").open("w", newline="") as handle:
        writer = csv.writer(handle, delimiter="\t", lineterminator="\n")
        writer.writerow(("trial", "A", "B"))
        writer.writerows((r["trial"], r["A"], r["B"]) for r in public_rows)
    (root / "votes.tsv").write_text("\t".join(HEADER) + "\n")
    shutil.copyfile(CONTROLLER, root / "listen.lua")
    return BlindSession(root, public_json, private_key,
                        tuple(row["trial"] for row in public_rows))


def _validate_votes(rows: list[dict], choices: set[str],
                    expected_trials: set[str] | None = None) -> list[dict]:
    seen, result = set(), []
    for row in rows:
        if set(row) != set(HEADER):
            raise ValueError("invalid vote columns")
        trial = row["trial"]
        if not isinstance(trial, str) or not re.fullmatch(r"t[0-9]{2,}", trial):
            raise ValueError("invalid trial ID")
        if trial in seen:
            raise ValueError("duplicate trial")
        seen.add(trial)
        if row["choice"] not in choices:
            raise ValueError("invalid choice")
        if str(row["confidence"]) not in {"1", "2", "3"}:
            raise ValueError("confidence must be 1, 2 or 3")
        note = row["note"]
        if not isinstance(note, str) or any(c in note for c in "\t\r\n"):
            raise ValueError("note must be one line")
        result.append({**row, "confidence": int(row["confidence"])})
    if expected_trials is not None and seen != expected_trials:
        raise ValueError("incomplete or unknown trials")
    return result


def parse_votes(path: Path, *, expected_trials: set[str] | None = None) -> list[dict]:
    with path.open(newline="") as handle:
        reader = csv.DictReader(handle, delimiter="\t")
        if reader.fieldnames != list(HEADER):
            raise ValueError("invalid vote header")
        rows = list(reader)
    return _validate_votes(rows, {"A", "B", "tie"}, expected_trials)


def score_preferences(votes: list[dict], *, objective_passed: bool = False) -> PreferenceResult:
    rows = _validate_votes(votes, {"candidate", "baseline", "tie"})
    if len(rows) != 12:
        raise ValueError("incomplete confirmation: exactly 12 votes required")
    wins = sum(r["choice"] == "candidate" for r in rows)
    losses = sum(r["choice"] == "baseline" for r in rows)
    regressions = sum(r["choice"] == "baseline" and r["confidence"] == 3 for r in rows)
    return PreferenceResult(wins, losses, 12 - wins - losses, regressions,
                            objective_passed is True and wins >= 8 and regressions <= 1)


def score_session(root: Path) -> PreferenceResult:
    """Reveal only a complete, closed session; preserve the original vote hash."""
    root = root.resolve()
    public = json.loads((root / "session.json").read_text())
    expected = {r["trial"] for r in public["trials"]}
    votes = parse_votes(root / "votes.tsv", expected_trials=expected)
    if not (root / "closed").is_file():
        raise ValueError("session must be closed before reveal")
    key = json.loads((root / "private/key.json").read_text())
    if key["run_id"] != public["run_id"] or key["session_sha256"] != digest(root / "session.json"):
        raise ValueError("session identity mismatch")
    if key["purpose"] != "confirmation":
        raise ValueError("disposable session cannot qualify a candidate")
    mapping = {r["trial"]: r for r in key["trials"]}
    if set(mapping) != expected or len(key["trials"]) != len(expected):
        raise ValueError("private mapping mismatch")
    decoded = []
    for vote in votes:
        row = mapping[vote["trial"]]
        for side in ("A", "B"):
            if digest(root / f"audio/{vote['trial']}-{side}.wav") != row[f"{side}_sha256"]:
                raise ValueError("listening audio changed")
        choice = vote["choice"]
        decoded.append({**vote, "choice": "tie" if choice == "tie" else (
            "candidate" if choice == row["candidate_slot"] else "baseline")})
    result = score_preferences(decoded, objective_passed=key["objective_passed"])
    lock = root / "private/vote-lock.json"
    checksum = digest(root / "votes.tsv")
    if lock.exists():
        if json.loads(lock.read_text())["sha256"] != checksum:
            raise ValueError("votes changed after reveal")
    else:
        with lock.open("x") as handle:
            json.dump({"sha256": checksum, "votes": votes}, handle, indent=2)
    return result
