from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest

from aqg.config import load_config
from aqg.runner import run_quality


class RunnerTests(unittest.TestCase):
    def test_end_to_end_report_in_ampersand_path(self) -> None:
        fake_adapter = Path(__file__).with_name("fake_adapter.py").resolve()
        with tempfile.TemporaryDirectory(prefix="AQG Project & ") as temp:
            project = Path(temp)
            quality = project / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(
                f'''schema_version = 1
project_id = "test.end-to-end"
kind = "effect"

[adapter]
protocol = 1
command = ["{sys.executable}", "{fake_adapter}"]
timeout_seconds = 10

[native.ctest]
command = ["{sys.executable}", "-c", "print('native ok')"]

[[suites]]
id = "core"
required = ["native.ctest", "test.peak", "test.finite"]

[[cases]]
id = "tone"
fixture = "sine"
sample_rate = 48000
block_pattern = [64]
duration_samples = 4096
warmup_samples = 256
frequency_hz = 375.0
amplitude = 1.0

[[rules]]
id = "test.peak"
metric = "amplitude.peak"
case = "tone"
operator = "gte"
threshold = 0.99

[[rules]]
id = "test.finite"
metric = "samples.finite"
case = "tone"
operator = "finite"
''',
                encoding="utf-8",
            )
            config = load_config(config_path)
            report_dir = project / "result"
            report = run_quality(config, "core", project / "build", report_dir)
            self.assertEqual(report["overall_status"], "PASSED")
            self.assertTrue((report_dir / "report.json").is_file())
            self.assertTrue((report_dir / "report.md").is_file())
            self.assertTrue((report_dir / "junit.xml").is_file())

            config_path.write_text(
                config_path.read_text(encoding="utf-8").replace(
                    "threshold = 0.99", "threshold = 1.01"
                ),
                encoding="utf-8",
            )
            failing = run_quality(load_config(config_path), "core", project / "build", project / "red")
            self.assertEqual(failing["overall_status"], "FAILED")
            peak_check = next(check for check in failing["checks"] if check["check_id"] == "test.peak")
            self.assertEqual(peak_check["status"], "FAIL")


if __name__ == "__main__":
    unittest.main()
