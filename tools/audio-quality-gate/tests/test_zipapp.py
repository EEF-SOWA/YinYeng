from __future__ import annotations

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class ZipappTests(unittest.TestCase):
    def test_preserves_nonzero_cli_exit_code(self) -> None:
        package_root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory(prefix="AQG Zipapp & ") as temp:
            root = Path(temp)
            quality = root / "quality"
            quality.mkdir()
            config = quality / "aqg.toml"
            config.write_text(
                '''schema_version = 1
project_id = "test.zipapp"
kind = "effect"

[adapter]
protocol = 1
command = ["aqg-intentionally-missing-executable"]
''',
                encoding="utf-8",
            )
            archive = root / "aqg"
            built = subprocess.run(
                [sys.executable, str(package_root / "build_zipapp.py"), "--output", str(archive)],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(built.returncode, 0, built.stderr)
            doctor = subprocess.run(
                [str(archive), "doctor", "--config", str(config), "--build-dir", str(root / "build")],
                text=True,
                capture_output=True,
                check=False,
            )
            self.assertEqual(doctor.returncode, 2, doctor.stdout + doctor.stderr)
            self.assertIn("BLOCKED", doctor.stdout)


if __name__ == "__main__":
    unittest.main()
