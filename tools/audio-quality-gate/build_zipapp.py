from __future__ import annotations

import argparse
from pathlib import Path
import shutil
import tempfile
import zipapp


def main() -> int:
    parser = argparse.ArgumentParser(description="Build a dependency-free aqg executable archive")
    parser.add_argument("--output", required=True, help="output executable path")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent
    output = Path(args.output).expanduser().resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="aqg-zipapp-") as temp:
        staging = Path(temp)
        shutil.copytree(
            root / "src" / "aqg",
            staging / "aqg",
            ignore=shutil.ignore_patterns("__pycache__", "*.pyc"),
        )
        (staging / "__main__.py").write_text(
            "from aqg.cli import main\nraise SystemExit(main())\n",
            encoding="utf-8",
        )
        zipapp.create_archive(
            staging,
            target=output,
            interpreter="/usr/bin/env python3",
            compressed=True,
        )
    output.chmod(output.stat().st_mode | 0o111)
    print(output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
