from __future__ import annotations

import importlib.util
import json
from pathlib import Path
import sys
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


if __name__ == "__main__":
    unittest.main()
