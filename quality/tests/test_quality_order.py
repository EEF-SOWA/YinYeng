from __future__ import annotations

import importlib.util
from pathlib import Path
import unittest


MODULE_PATH = Path(__file__).parents[1] / "quality_order.py"
SPEC = importlib.util.spec_from_file_location("yinyeng_quality_order", MODULE_PATH)
assert SPEC is not None and SPEC.loader is not None
quality_order = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(quality_order)


class QualityOrderTests(unittest.TestCase):
    def test_accepts_cleaner_normal_and_high(self) -> None:
        quality_order.assert_quality_order({0: -78.0, 1: -92.0, 2: -93.0})

    def test_rejects_normal_without_material_eco_improvement(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order({0: -78.0, 1: -79.9, 2: -93.0})

    def test_rejects_high_that_is_materially_worse_than_normal(self) -> None:
        with self.assertRaises(ValueError):
            quality_order.assert_quality_order({0: -78.0, 1: -92.0, 2: -90.9})


if __name__ == "__main__":
    unittest.main()
