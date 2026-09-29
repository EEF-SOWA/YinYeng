"""Per-bin folded-harmonic breakdown of the quality-order alias metric.

quality_order.py sums folded energy of orders 2..32 that land above Nyquist.
This prints each folded bin with its landing frequency so the sum can be
split into audible (< 20 kHz) and ultrasonic parts, per quality mode.
"""
import math
import statistics
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, "quality")
from sound_review import _read_mono, _render, _tone_magnitude, fold_frequency  # noqa: E402
import quality_order as qo  # noqa: E402

AUDIBLE_HZ = 20_000.0


def folded_bins(signal, rate, f0, limit=32):
    fund = _tone_magnitude(signal, rate, f0)
    in_band = set()
    order = 1
    while f0 * order < rate * 0.5:
        in_band.add(round(f0 * order, 6))
        order += 1
    seen = set()
    rows = []
    for order in range(2, limit + 1):
        h = f0 * order
        if h <= rate * 0.5:
            continue
        a = fold_frequency(h, rate)
        if a <= 0.0 or a >= rate * 0.5:
            continue
        key = round(a, 6)
        if key in seen or any(abs(a - c) < 1.0 for c in in_band):
            continue
        seen.add(key)
        mag = _tone_magnitude(signal, rate, a)
        rows.append((order, h, a, 20 * math.log10(max(mag, 1e-15) / max(fund, 1e-15))))
    return fund, rows


def main():
    renderer = Path(sys.argv[1])
    rate = int(sys.argv[2])
    f0 = qo.FREQUENCY_HZ
    duration = 32_768 if rate >= 96_000 else 16_384
    print(f"# {renderer.name} rate={rate} drive={f0:.0f} Hz, medians over QUALITY_CASES")
    with tempfile.TemporaryDirectory() as tmp:
        for quality in (0, 1, 2):
            per_order = {}
            aud, ultra, total = [], [], []
            for label, yin, yang, amp in qo.QUALITY_CASES:
                out = Path(tmp) / f"{label}-q{quality}.wav"
                _render(renderer, out, "sine", sample_rate=rate, duration_samples=duration,
                        frequency_hz=f0, amplitude=amp, yin=yin, yang=yang, quality=quality)
                sr, sig = _read_mono(out)
                fund, rows = folded_bins(sig[qo.WARMUP_SAMPLES:], sr, f0)
                ea = eu = 0.0
                for order, h, a, db in rows:
                    per_order.setdefault((order, round(a)), []).append(db)
                    lin = 10 ** (db / 10)
                    if a < AUDIBLE_HZ:
                        ea += lin
                    else:
                        eu += lin
                aud.append(10 * math.log10(max(ea, 1e-30)))
                ultra.append(10 * math.log10(max(eu, 1e-30)))
                total.append(10 * math.log10(max(ea + eu, 1e-30)))
            name = ("Eco", "Normal", "High")[quality]
            print(f"\n## {name}: total {statistics.median(total):.2f} dB  "
                  f"audible(<20k) {statistics.median(aud):.2f} dB  "
                  f"ultrasonic {statistics.median(ultra):.2f} dB")
            print("  order  harmonic_Hz  lands_Hz  median_rel_dB")
            for (order, a), vals in sorted(per_order.items()):
                m = statistics.median(vals)
                if m > -110:
                    print(f"  {order:5d} {order*f0:12.0f} {a:9d} {m:14.2f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
