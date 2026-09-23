"""Build and score YinYeng Ableton Live listening packs.

The anonymous audio/session contract is shared with the REAPER lab.  Ableton
packs deliberately omit the REAPER ``listen.lua`` controller; the companion
Max for Live source consumes the same public session files and vote contract.
"""

from __future__ import annotations

import argparse
from dataclasses import asdict
import json
from pathlib import Path

try:
    from .reaper_blind import BlindTrial, make_blind_session, score_session
except ImportError:
    from reaper_blind import BlindTrial, make_blind_session, score_session


PROJECT_ROOT = Path(__file__).resolve().parents[1]
ABLETON_OUT = PROJECT_ROOT / "ableton" / "out"
TRIAL_FIELDS = {
    "source", "setting", "baseline", "candidate",
    "rms_delta_db", "loudness_delta_lu",
}


def load_spec(path: Path) -> tuple[dict, list[BlindTrial]]:
    """Load a listening spec and resolve its WAV paths relative to the spec."""
    path = path.resolve()
    payload = json.loads(path.read_text(encoding="utf-8"))
    if not isinstance(payload, dict) or not isinstance(payload.get("trials"), list):
        raise ValueError("spec must be an object with a trials array")

    trials: list[BlindTrial] = []
    for index, row in enumerate(payload["trials"], 1):
        if not isinstance(row, dict):
            raise ValueError(f"trial {index} must be an object")
        missing = TRIAL_FIELDS - set(row)
        if missing:
            raise ValueError(f"trial {index} missing fields: {sorted(missing)}")
        trials.append(BlindTrial(
            source=row["source"],
            setting=row["setting"],
            baseline=(path.parent / row["baseline"]).resolve(),
            candidate=(path.parent / row["candidate"]).resolve(),
            rms_delta_db=row["rms_delta_db"],
            loudness_delta_lu=row["loudness_delta_lu"],
        ))
    return payload, trials


def _require_ableton_destination(destination: Path) -> Path:
    destination = destination.resolve()
    out_root = ABLETON_OUT.resolve()
    if not destination.is_relative_to(out_root):
        raise ValueError(f"listening destination must be inside {out_root}")
    return destination


def build_pack(spec_path: Path, destination: Path):
    """Build one immutable Ableton pack under ``ableton/out``."""
    payload, trials = load_spec(spec_path)
    destination = _require_ableton_destination(destination)
    session = make_blind_session(
        trials,
        destination,
        objective_passed=payload.get("objective_passed", False),
        purpose=payload.get("purpose", "confirmation"),
    )
    # make_blind_session shares the REAPER pack builder.  Its controller is
    # intentionally not part of an Ableton pack; the Max for Live source is
    # kept separately under ableton/max/.
    reaper_controller = session.root / "listen.lua"
    if reaper_controller.exists():
        reaper_controller.unlink()
    return session


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="YinYeng Ableton listening lab")
    subparsers = parser.add_subparsers(dest="command", required=True)
    listening = subparsers.add_parser(
        "listening-pack", help="build an anonymous PCM listening pack"
    )
    listening.add_argument("spec", type=Path)
    listening.add_argument("destination", type=Path)
    score = subparsers.add_parser(
        "score-preferences", help="reveal a closed 12-trial session"
    )
    score.add_argument("session", type=Path)
    args = parser.parse_args(argv)

    if args.command == "listening-pack":
        session = build_pack(args.spec, args.destination)
        print(session.root)
        return 0
    if args.command == "score-preferences":
        print(json.dumps(asdict(score_session(args.session)), indent=2))
        return 0
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
