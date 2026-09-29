"""Classify the YANG even-path high-level decline: antiphase null or saturation.

For a memoryless residual driven by a sine, the second harmonic's sign is a
property of the residual's Taylor structure. An antiphase cancellation between
two second-harmonic-producing terms shows up as the H2 phasor crossing zero:
the magnitude dips and the phase referenced to twice the fundamental's phase
flips by 180 degrees. Plain saturation keeps the sign fixed while the ratio to
the growing fundamental falls.
"""
import argparse
import cmath
import math
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))


def read_mono(path):
    """Read the renderer's 32-bit float WAV through the repo's own reader."""
    repo_quality = Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/"
                        "Yin&Yeng/quality")
    if str(repo_quality) not in sys.path:
        sys.path.insert(0, str(repo_quality))
    from sound_review import _read_mono

    return _read_mono(Path(path))


def bin_phasor(samples, rate, frequency, offset, length):
    """Complex DFT bin at `frequency` over an integer-cycle window."""
    total = 0.0 + 0.0j
    step = 2.0 * math.pi * frequency / rate
    for index in range(length):
        total += samples[offset + index] * cmath.exp(-1j * step * index)
    return total * (2.0 / length)


def measure(path, frequency, skip):
    rate, samples = read_mono(path)
    available = len(samples) - skip
    cycles = int(math.floor(frequency * available / rate + 1e-9))
    length = int(round(cycles * rate / frequency))
    window = samples[skip : skip + length]
    x1 = bin_phasor(window, rate, frequency, 0, length)
    x2 = bin_phasor(window, rate, frequency * 2.0, 0, length)
    x3 = bin_phasor(window, rate, frequency * 3.0, 0, length)
    x4 = bin_phasor(window, rate, frequency * 4.0, 0, length)
    x6 = bin_phasor(window, rate, frequency * 6.0, 0, length)
    x8 = bin_phasor(window, rate, frequency * 8.0, 0, length)
    rms = math.sqrt(sum(v * v for v in window) / len(window))
    h1 = max(abs(x1), 1e-15)
    even_energy = sum(abs(x) ** 2 for x in (x2, x4, x6, x8))
    return {
        "h1_db": 20.0 * math.log10(h1),
        "h2_rel_db": 20.0 * math.log10(max(abs(x2), 1e-15) / h1),
        "h4_rel_db": 20.0 * math.log10(max(abs(x4), 1e-15) / h1),
        "h3_rel_db": 20.0 * math.log10(max(abs(x3), 1e-15) / h1),
        "even_rel_db": 10.0 * math.log10(max(even_energy, 1e-30) / (h1 * h1)),
        "h2_phase_rel_deg": math.degrees(cmath.phase(x2) - 2.0 * cmath.phase(x1)),
        "h3_phase_rel_deg": math.degrees(cmath.phase(x3) - 3.0 * cmath.phase(x1)),
        "h4_phase_rel_deg": math.degrees(cmath.phase(x4) - 4.0 * cmath.phase(x1)),
        "rms_db": 20.0 * math.log10(max(rms, 1e-15)),
        "cycles": cycles,
    }


def render(renderer, output, input_db, frequency, amplitude, yang, yin, quality,
           duration, sample_rate, extra=()):
    command = [
        str(renderer), "--output", str(output), "--fixture", "sine",
        "--sample-rate", str(sample_rate), "--duration-samples", str(duration),
        "--block-pattern", "64,127,256", "--frequency-hz", str(frequency),
        "--amplitude", str(amplitude), "--yin", str(yin), "--yang", str(yang),
        "--input-db", str(input_db), "--mix", "1", "--output-db", "0",
        "--auto-gain", "false", "--bypass", "false", "--quality", str(quality),
        *extra,
    ]
    done = subprocess.run(command, text=True, capture_output=True, timeout=120)
    if done.returncode != 0:
        raise SystemExit(f"renderer failed at {input_db} dB: "
                         f"{done.stderr.strip() or done.stdout.strip()}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--renderer", required=True, type=Path)
    parser.add_argument("--label", default="renderer")
    parser.add_argument("--frequency-hz", type=float, default=1000.0)
    parser.add_argument("--yin", type=float, default=0.0)
    parser.add_argument("--yang", type=float, default=1.0)
    parser.add_argument("--amplitude", type=float, default=1.0)
    parser.add_argument("--quality", type=int, default=2)
    parser.add_argument("--sample-rate", type=int, default=48000)
    parser.add_argument("--duration-samples", type=int, default=98304)
    parser.add_argument("--skip-samples", type=int, default=49152)
    parser.add_argument("--input-db", action="append", type=float, default=None)
    parser.add_argument("--noise-db", type=float, default=-140.0,
                        help="measure a bare tone at this level as a phase anchor")
    args = parser.parse_args()
    levels = args.input_db if args.input_db else [
        -12.0, -9.0, -6.0, -3.0, 0.0, 3.0, 6.0, 9.0, 12.0, 15.0, 18.0,
        21.0, 24.0, 27.0, 30.0]
    print(f"# {args.label} freq={args.frequency_hz} yin={args.yin} yang={args.yang} "
          f"q={args.quality} amp={args.amplitude}")
    print("input_db  h1_db  h2_rel_db  h3_rel_db  h4_rel_db  even_total_db  "
          "h2_phase_deg  h3_phase_deg  h4_phase_deg")
    with tempfile.TemporaryDirectory(prefix="yinyeng-even-null-") as temp:
        out = Path(temp) / "tone.wav"
        for level in levels:
            render(args.renderer, out, level, args.frequency_hz, args.amplitude,
                   args.yang, args.yin, args.quality, args.duration_samples,
                   args.sample_rate)
            row = measure(out, args.frequency_hz, args.skip_samples)
            print(f"{level:8.1f} {row['h1_db']:6.2f} {row['h2_rel_db']:10.2f} "
                  f"{row['h3_rel_db']:10.2f} {row['h4_rel_db']:10.2f} "
                  f"{row['even_rel_db']:13.2f} {row['h2_phase_rel_deg']:12.1f} "
                  f"{row['h3_phase_rel_deg']:12.1f} {row['h4_phase_rel_deg']:12.1f}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
