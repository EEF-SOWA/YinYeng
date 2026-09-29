"""quality_order at 48 and 96 kHz with an integer-cycle analysis window.

The first 96 kHz pass used DURATION_SAMPLES=32768, leaving 28672 analysed
samples = 2986.67 cycles of the 10 kHz drive. A non-integer window leaks the
0 dBFS fundamental into every folded bin at roughly -65 to -75 dB, which is
the level the first pass reported and is identical across quality modes
because the fundamental is. This version keeps 2560 analysed cycles at both
rates, matching the shipped 48 kHz gate exactly.
"""
import sys
from pathlib import Path

sys.path.insert(0, "quality")
import quality_order as qo  # noqa: E402

for spec in sys.argv[1:]:
    label, path = spec.split("=", 1)
    for sr in (48_000, 96_000):
        qo.SAMPLE_RATE = sr
        analysed = 2560 * sr // 10_000  # 2560 cycles of the 10 kHz drive
        qo.DURATION_SAMPLES = qo.WARMUP_SAMPLES + analysed
        assert (analysed * 10_000) % sr == 0
        m = qo.measure_quality_order(Path(path))
        try:
            qo.assert_quality_order(m)
            verdict = "pass"
        except ValueError as e:
            verdict = f"FAIL ({e})"
        print(f"{sr//1000}k blend {label} (analysed={analysed}, cycles=2560): "
              f"Eco={m[0]:.2f} Normal={m[1]:.2f} High={m[2]:.2f} "
              f"spread={m[2]-m[0]:.2f} -> {verdict}")
