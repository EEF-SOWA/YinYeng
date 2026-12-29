from __future__ import annotations

from pathlib import Path
import sys
import tempfile
import unittest
import json

from aqg.config import load_config
from aqg.config import ProjectConfig
from aqg.errors import ConfigError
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

    def test_stale_render_not_reused(self) -> None:
        """Reusing a report directory must not pass based on old renders."""
        fake_adapter = Path(__file__).with_name("fake_adapter.py").resolve()
        with tempfile.TemporaryDirectory(prefix="AQG stale ") as temp:
            project = Path(temp)
            quality = project / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(
                f'''schema_version = 1
project_id = "test.stale"
kind = "effect"

[adapter]
protocol = 1
command = ["{sys.executable}", "{fake_adapter}"]
timeout_seconds = 10

[[suites]]
id = "core"
required = ["test.peak"]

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
''',
                encoding="utf-8",
            )
            config = load_config(config_path)
            report_dir = project / "result"

            # First run should pass with real adapter
            first = run_quality(config, "core", project / "build", report_dir)
            self.assertEqual(first["overall_status"], "PASSED")

            # Write an empty adapter script to a file
            empty_script = project / "empty_adapter.py"
            empty_script.write_text('''
import json, sys, pathlib
if "describe" in sys.argv:
    pathlib.Path(sys.argv[sys.argv.index("--output")+1]).write_text(
        json.dumps({"protocol_version": 1, "adapter_id": "empty", "ready": True}))
else:
    out = pathlib.Path(sys.argv[sys.argv.index("--output-dir")+1])
    out.mkdir(parents=True, exist_ok=True)
    (out / "adapter-result.json").write_text(json.dumps({"protocol_version": 1, "adapter_id": "empty", "cases": []}))
''', encoding="utf-8")

            config2_path = quality / "aqg2.toml"
            config2_path.write_text(
                f'''schema_version = 1
project_id = "test.stale"
kind = "effect"

[adapter]
protocol = 1
command = ["{sys.executable}", "{empty_script}"]
timeout_seconds = 10

[[suites]]
id = "core"
required = ["test.peak"]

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
''',
                encoding="utf-8",
            )
            with self.assertRaisesRegex(ConfigError, "report directory already exists"):
                run_quality(load_config(config2_path), "core", project / "build", report_dir)
            self.assertEqual(json.loads((report_dir / "report.json").read_text())["overall_status"], "PASSED")
            with self.assertRaisesRegex(ConfigError, "unknown suite"):
                run_quality(config, "missing", project / "build", project)
            self.assertTrue(config_path.is_file())
            dangling = project / "dangling"
            missing = project / "missing-target"
            dangling.symlink_to(missing, target_is_directory=True)
            with self.assertRaisesRegex(ConfigError, "report directory already exists"):
                run_quality(config, "core", project / "build", dangling)
            self.assertFalse(missing.exists())
            second = run_quality(load_config(config2_path), "core", project / "build", project / "new-result")
            # Without old renders, this must fail or be incomplete - not pass
            self.assertNotEqual(second["overall_status"], "PASSED")


if __name__ == "__main__":
    unittest.main()
