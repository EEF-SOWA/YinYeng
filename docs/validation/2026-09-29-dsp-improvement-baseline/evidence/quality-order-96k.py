import sys
from pathlib import Path

sys.path.insert(0, "quality")
import quality_order as qo

for spec in sys.argv[1:]:
    label, path = spec.split("=", 1)
    for sr in (48_000, 96_000):
        qo.SAMPLE_RATE = sr
        qo.DURATION_SAMPLES = 32_768 if sr == 96_000 else 16_384
        m = qo.measure_quality_order(Path(path))
        try:
            qo.assert_quality_order(m)
            verdict = "pass"
        except ValueError as e:
            verdict = f"FAIL ({e})"
        print(f"{sr//1000}k blend {label}: Eco={m[0]:.2f} Normal={m[1]:.2f} "
              f"High={m[2]:.2f} spread={m[2]-m[0]:.2f} -> {verdict}")
