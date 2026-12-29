from __future__ import annotations

from pathlib import Path
import tempfile
import unittest

from aqg.config import ConfigError, expand_argv, load_config, resolve_suite
from aqg.errors import ProtocolError
from aqg.protocol import contained_path, require_protocol
from aqg.config import ProjectConfig


MINIMAL_CONFIG = """
schema_version = 1
project_id = "test.product"
kind = "effect"

[adapter]
protocol = 1
command = ["python3", "{project_root}/adapter.py"]

[[suites]]
id = "smoke"
required = ["test.peak"]

[[suites]]
id = "core"
extends = "smoke"
advisory = ["test.rms"]

[[cases]]
id = "tone"
fixture = "sine"
sample_rate = 48000
block_pattern = [64]
duration_samples = 1024
frequency_hz = 375.0

[[rules]]
id = "test.peak"
metric = "amplitude.peak"
case = "tone"
operator = "gte"
threshold = 0.9

[[rules]]
id = "test.rms"
metric = "amplitude.rms"
case = "tone"
operator = "gte"
threshold = 0.6
"""


class ConfigProtocolTests(unittest.TestCase):
    def test_loads_ampersand_project_and_merges_suite(self) -> None:
        with tempfile.TemporaryDirectory(prefix="aqg & config ") as temp:
            root = Path(temp)
            quality = root / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(MINIMAL_CONFIG, encoding="utf-8")
            config = load_config(config_path)
            suite = resolve_suite(config, "core")
            self.assertEqual(suite["required"], ["test.peak"])
            self.assertEqual(suite["advisory"], ["test.rms"])
            command = expand_argv(config.data["adapter"]["command"], {"project_root": str(root)})
            self.assertEqual(command[1], str(root / "adapter.py"))

    def test_rejects_unknown_token(self) -> None:
        with self.assertRaises(ConfigError):
            expand_argv(["tool", "{unknown}"], {})

    def test_rejects_warmup_not_short_of_duration(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            quality = root / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(
                MINIMAL_CONFIG.replace(
                    "duration_samples = 1024",
                    "duration_samples = 1024\nwarmup_samples = 1024",
                ),
                encoding="utf-8",
            )
            with self.assertRaises(ConfigError):
                load_config(config_path)

    def test_containment_rejects_parent_escape(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            with self.assertRaises(ProtocolError):
                contained_path(temp, "../escape.wav")

    def test_rejects_unknown_protocol_major(self) -> None:
        with self.assertRaises(ProtocolError):
            require_protocol({"protocol_version": 2}, "test")

    def test_rejects_unknown_native_check(self) -> None:
        config_text = """
schema_version = 1
project_id = "test.native"
kind = "effect"

[adapter]
protocol = 1
command = ["echo"]

[[suites]]
id = "smoke"
required = ["native.ctset"]
"""
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            quality = root / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(config_text, encoding="utf-8")
            with self.assertRaises(ConfigError) as ctx:
                load_config(config_path)
            self.assertIn("native.ctset", str(ctx.exception))

    def test_required_takes_precedence_over_advisory(self) -> None:
        config_text = """
schema_version = 1
project_id = "test.severity"
kind = "effect"

[adapter]
protocol = 1
command = ["echo"]

[[suites]]
id = "base"
required = ["test.check"]

[[suites]]
id = "child"
extends = "base"
advisory = ["test.check"]

[[cases]]
id = "tone"
fixture = "sine"
sample_rate = 48000
block_pattern = [64]
duration_samples = 1024
frequency_hz = 375.0

[[rules]]
id = "test.check"
metric = "amplitude.peak"
case = "tone"
operator = "gte"
threshold = 0.9
"""
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            quality = root / "quality"
            quality.mkdir()
            config_path = quality / "aqg.toml"
            config_path.write_text(config_text, encoding="utf-8")
            config = load_config(config_path)
            suite = resolve_suite(config, "child")
            # required must remain required, not be demoted to advisory
            self.assertIn("test.check", suite["required"])
            self.assertNotIn("test.check", suite["advisory"])

if __name__ == "__main__":
    unittest.main()
