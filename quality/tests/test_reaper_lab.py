from __future__ import annotations

import importlib.util
import json
import math
from pathlib import Path
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
MODULE_PATH = ROOT / "quality" / "reaper_lab.py"
SPEC = importlib.util.spec_from_file_location("yinyeng_reaper_lab", MODULE_PATH)
assert SPEC is not None and SPEC.loader is not None
reaper_lab = importlib.util.module_from_spec(SPEC)
sys.modules["yinyeng_reaper_lab"] = reaper_lab
SPEC.loader.exec_module(reaper_lab)

BASELINE = ROOT / "reaper" / "candidates" / "current-independent-v1.json"


def valid_candidate() -> dict:
    with BASELINE.open("r", encoding="utf-8") as handle:
        return json.load(handle)


class CandidateTests(unittest.TestCase):
    def test_loads_current_candidate(self) -> None:
        candidate = reaper_lab.load_candidate(BASELINE)
        self.assertEqual(candidate.identifier, "current-independent-v1")
        self.assertAlmostEqual(candidate.drive_per_macro, 1.25)
        self.assertAlmostEqual(candidate.even_normalisation, 0.187)

    def test_rejects_unknown_or_non_finite_values(self) -> None:
        payload = valid_candidate()
        payload["surprise"] = 1
        with self.assertRaisesRegex(ValueError, "unknown candidate field"):
            reaper_lab.parse_candidate(payload)
        payload = valid_candidate()
        payload["drive_per_macro"] = float("nan")
        with self.assertRaisesRegex(ValueError, "finite"):
            reaper_lab.parse_candidate(payload)

    def test_rejects_missing_fields(self) -> None:
        payload = valid_candidate()
        del payload["residual_gain"]
        with self.assertRaisesRegex(ValueError, "missing candidate field"):
            reaper_lab.parse_candidate(payload)

    def test_requires_normalised_polynomial_weights(self) -> None:
        payload = valid_candidate()
        payload["odd3_weight"] = 0.8
        payload["odd5_weight"] = 0.3
        with self.assertRaisesRegex(ValueError, "odd weights"):
            reaper_lab.parse_candidate(payload)
        payload = valid_candidate()
        payload["even2_weight"] = 0.8
        payload["even4_weight"] = 0.3
        with self.assertRaisesRegex(ValueError, "even weights"):
            reaper_lab.parse_candidate(payload)

    def test_rejects_unsafe_ranges(self) -> None:
        payload = valid_candidate()
        payload["drive_per_macro"] = 12.0
        with self.assertRaisesRegex(ValueError, "outside safe range"):
            reaper_lab.parse_candidate(payload)

    def test_rejects_bad_identifier(self) -> None:
        payload = valid_candidate()
        payload["id"] = "../escape"
        with self.assertRaisesRegex(ValueError, "id must match"):
            reaper_lab.parse_candidate(payload)


class StagingTests(unittest.TestCase):
    def test_stage_candidate_writes_reproducible_jsfx_include(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            candidate = reaper_lab.load_candidate(BASELINE)
            manifest = reaper_lab.stage_candidate(candidate, BASELINE, root)
            include = root / "Effects" / "EON" / "yinyeng_candidate.jsfx-inc"
            text = include.read_text(encoding="utf-8")
            self.assertIn("drive_per_macro = 1.25;", text)
            self.assertIn("even_normalisation = 0.187;", text)
            self.assertEqual(manifest["candidate_id"], candidate.identifier)
            self.assertEqual(manifest["candidate_sha256"], reaper_lab.sha256(BASELINE))

    def test_stage_candidate_copies_prototype_and_hides_paths(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            candidate = reaper_lab.load_candidate(BASELINE)
            reaper_lab.stage_candidate(candidate, BASELINE, root)
            staged = root / "Effects" / "EON" / "YinYeng_DSP_Lab.jsfx"
            self.assertTrue(staged.is_file())
            include_text = (root / "Effects" / "EON" / "yinyeng_candidate.jsfx-inc").read_text(encoding="utf-8")
            self.assertNotIn(str(reaper_lab.PROJECT_ROOT), include_text)
            self.assertNotIn("/tmp", include_text)
            self.assertNotIn("/Users", include_text)

    def test_stage_manifest_is_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as temp_a, tempfile.TemporaryDirectory() as temp_b:
            root_a, root_b = Path(temp_a), Path(temp_b)
            candidate = reaper_lab.load_candidate(BASELINE)
            manifest_a = reaper_lab.stage_candidate(candidate, BASELINE, root_a, reaper_version="test")
            manifest_b = reaper_lab.stage_candidate(candidate, BASELINE, root_b, reaper_version="test")
            self.assertEqual(manifest_a, manifest_b)
            include_a = (root_a / "Effects" / "EON" / "yinyeng_candidate.jsfx-inc").read_bytes()
            include_b = (root_b / "Effects" / "EON" / "yinyeng_candidate.jsfx-inc").read_bytes()
            self.assertEqual(include_a, include_b)


class CommandTests(unittest.TestCase):
    def test_reaper_command_prefix_is_exact(self) -> None:
        profile = Path("/tmp/fake profile")
        command = reaper_lab.reaper_command(profile)
        import os
        expected_prefix = [
            "/Applications/REAPER.app/Contents/MacOS/REAPER",
            "-newinst",
            "-nosplash",
            "-cfgfile",
            str(Path(os.path.realpath(profile)) / "reaper.ini"),
        ]
        self.assertEqual(command[:5], expected_prefix)

    def test_reaper_command_rejects_outside_render_project(self) -> None:
        with self.assertRaisesRegex(ValueError, "outside"):
            reaper_lab.reaper_command(Path("/tmp/p"), render_project=Path("/elsewhere/x.RPP"))


class AnalyserTests(unittest.TestCase):
    def test_dc_blocker_rejects_constant(self) -> None:
        blocker = reaper_lab.DCBlocker()
        out = 0.0
        for _ in range(65536):
            out = blocker.process(0.75)
        self.assertAlmostEqual(out, 0.0, places=6)

    def test_dc_blocker_passes_tone(self) -> None:
        blocker = reaper_lab.DCBlocker()
        rate = 48000.0
        peak = 0.0
        for n in range(4800):
            value = 0.5 * math.sin(2.0 * math.pi * 220.0 * n / rate)
            peak = max(peak, abs(blocker.process(value)))
        self.assertGreater(peak, 0.45)

    def test_analyse_tone_finds_expected_harmonics(self) -> None:
        rate = 48000.0
        frames = 8192
        frequency = 375.0
        signal = [
            math.sin(2.0 * math.pi * frequency * n / rate)
            + 0.2 * math.sin(2.0 * math.pi * 2.0 * frequency * n / rate)
            for n in range(frames)
        ]
        result = reaper_lab.analyse_tone(signal, rate, frequency, harmonic_limit=4)
        self.assertAlmostEqual(result["harmonics"][1], 20.0 * math.log10(0.2), delta=0.3)
        self.assertLess(result["residual_db"], -30.0)

    def test_non_finite_input_raises(self) -> None:
        with self.assertRaisesRegex(ValueError, "non-finite"):
            reaper_lab.analyse_tone([float("nan")] * 16, 48000.0, 220.0)


class RenderProjectTests(unittest.TestCase):
    def test_write_render_project_substitutes_placeholders(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            project = reaper_lab.write_render_project(
                reaper_lab.PROJECT_ROOT / "reaper" / "projects" / "YinYeng-JSFX-Render.RPP.in",
                root / "lab.RPP",
                render_dir=root / "renders",
                trial_id="trial-01",
            )
            text = project.read_text(encoding="utf-8")
            self.assertNotIn("{{RENDER_DIR}}", text)
            self.assertNotIn("{{TRIAL_ID}}", text)
            self.assertNotIn("{{PROBE_WAV}}", text)
            self.assertIn(str(root / "renders"), text)
            self.assertIn("trial-01", text)

    def test_stage_profile_creates_expected_tree(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "profile"
            candidate = reaper_lab.load_candidate(BASELINE)
            manifest = reaper_lab.stage_profile(candidate, BASELINE, root)
            self.assertTrue((root / "reaper.ini").is_file())
            self.assertTrue((root / "Effects" / "EON" / "YinYeng_DSP_Lab.jsfx").is_file())
            self.assertTrue((root / "Effects" / "EON" / "yinyeng_candidate.jsfx-inc").is_file())
            self.assertEqual(manifest["candidate_id"], candidate.identifier)
            ini = (root / "reaper.ini").read_text(encoding="utf-8")
            self.assertIn("jsfx", ini.lower())

    def test_stage_profile_ini_suppresses_first_run_dialogs(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp) / "profile"
            candidate = reaper_lab.load_candidate(BASELINE)
            reaper_lab.stage_profile(candidate, BASELINE, root)
            ini = (root / "reaper.ini").read_text(encoding="utf-8")
            self.assertIn("splashmode=0", ini)
            self.assertIn("renderclosewhendone=4", ini)
            self.assertIn("coreaudioindevnew=", ini)
            self.assertNotIn("coreaudioindevnew=<default>", ini)
            self.assertNotIn("coreaudiobs=512", ini)

    def test_stage_profile_merges_base_ini_and_overrides_lab_keys(self) -> None:
        with tempfile.TemporaryDirectory() as temp:
            base = Path(temp) / "base-reaper.ini"
            base.write_text(
                "[REAPER]\n"
                "coreaudiosrate=44100\n"
                "lastproject=/private/secret/session.RPP\n"
                "splashmode=1\n"
                "[Recent]\n"
                "recent01=/private/secret/session.RPP\n",
                encoding="utf-8",
            )
            root = Path(temp) / "profile"
            candidate = reaper_lab.load_candidate(BASELINE)
            reaper_lab.stage_profile(candidate, BASELINE, root, base_ini=base)
            ini = (root / "reaper.ini").read_text(encoding="utf-8")
            self.assertIn("coreaudiosrate=44100", ini)
            self.assertNotIn("coreaudioindevnew=<default>", ini)
            self.assertIn("splashmode=0", ini)
            self.assertIn("jsfxpath=", ini)
            self.assertNotIn("/private/secret/session.RPP", ini)

    def test_reaper_command_rejects_render_project_in_script_mode(self) -> None:
        profile = Path("/tmp/yinyeng-reaper-lab-unused-profile")
        script = reaper_lab.PROJECT_ROOT / "reaper" / "Scripts" / "EON" / "yinyeng_render.lua"
        with self.assertRaises(ValueError):
            reaper_lab.reaper_command(profile, render_project=Path("/tmp/x.RPP"), script=script)
        cmd = reaper_lab.reaper_command(profile, script=script)
        self.assertIn(str(script), cmd)


if __name__ == "__main__":
    unittest.main()
