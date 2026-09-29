"""Static harmonic analysis of the even residual, mirroring the odd-path work.

The odd-path H3 null was reproduced by the memoryless expression
0.75*tanh(2a)^3 + 0.25*tanh(2a)^5 driven by a sine of amplitude a: the H3
phasor crossed zero and flipped 180 degrees at the minimum. Running the same
test on the even residual g(t) = 1.5*tanh(t)^2 + 0.5*tanh(t)^4 separates an
antiphase null from plain saturation.
"""
import cmath
import math

import numpy as np

CYCLES = 64
STEPS = 8192


def bins(harmonic):
    # One sine period is sampled across STEPS points, so the fundamental lands
    # on bin 1 and the h-th harmonic on bin h.
    return harmonic


def harmonic_phasors(amplitude, shape):
    theta = 2.0 * np.pi * np.arange(STEPS) / STEPS
    value = shape(amplitude * np.sin(theta))
    spectrum = np.fft.rfft(value) * (2.0 / STEPS)
    return {h: spectrum[bins(h)] for h in (1, 2, 3, 4)}


def harmonic_phasors_ac(amplitude, shape):
    """Same, with the mean removed: the engine DC-blocks each residual."""
    theta = 2.0 * np.pi * np.arange(STEPS) / STEPS
    value = shape(amplitude * np.sin(theta))
    value = value - value.mean()
    spectrum = np.fft.rfft(value) * (2.0 / STEPS)
    return {h: spectrum[bins(h)] for h in (1, 2, 3, 4)}


def report_dc(name, shape, harmonic, amplitudes):
    print(f"## {name}: effect of removing the DC the blocker strips")
    print(f"     a   H{harmonic}_db_raw  H{harmonic}_db_ac  mean_db")
    for a in amplitudes:
        theta = 2.0 * np.pi * np.arange(STEPS) / STEPS
        raw = shape(a * np.sin(theta))
        mean = float(raw.mean())
        p = harmonic_phasors(a, shape)
        pac = harmonic_phasors_ac(a, shape)
        print(f"{a:6.3f} {20*math.log10(max(abs(p[harmonic]),1e-30)):16.2f} "
              f"{20*math.log10(max(abs(pac[harmonic]),1e-30)):16.2f} "
              f"{20*math.log10(max(abs(mean),1e-30)):8.2f}")
    print()


def even_direct(t):
    x = np.tanh(t)
    x2 = x * x
    return 1.5 * x2 + 0.5 * x2 * x2


def odd_direct(t):
    x = np.tanh(t)
    x2 = x * x
    return 0.75 * x2 * x + 0.25 * x2 * x2 * x


def report(name, shape, harmonic, amplitudes):
    print(f"## {name}")
    print(f"     a   H1_db  H{harmonic}_db  H{harmonic}_abs_phase  "
          f"H{harmonic}_phase_rel_to_{harmonic}x_H1")
    for a in amplitudes:
        p = harmonic_phasors(a, shape)
        h1 = max(abs(p[1]), 1e-30)
        hx = max(abs(p[harmonic]), 1e-30)
        absolute = math.degrees(cmath.phase(p[harmonic]))
        phase = math.degrees(cmath.phase(p[harmonic]) - harmonic * cmath.phase(p[1]))
        print(f"{a:6.3f} {20*math.log10(h1):7.1f} {20*math.log10(hx):8.2f} "
              f"{absolute:18.1f} {phase:26.1f}")
    print()


GRID = [0.1, 0.2, 0.3, 0.5, 0.7, 1.0, 1.2, 1.4, 1.6, 1.75, 2.0, 2.5, 3.0, 4.0, 6.0, 10.0]
report("even residual 1.5 tanh^2 + 0.5 tanh^4", even_direct, 2, GRID)
report("odd residual 0.75 tanh^3 + 0.25 tanh^5", odd_direct, 3, GRID)
report_dc("even residual", even_direct, 2, GRID)
