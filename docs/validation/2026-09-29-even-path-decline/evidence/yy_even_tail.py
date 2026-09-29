"""Confirm the even residual's AC content decays to zero under saturation."""
import math

import numpy as np

STEPS = 8192


def even(t):
    x = np.tanh(t)
    x2 = x * x
    return 1.5 * x2 + 0.5 * x2 * x2


theta = 2.0 * np.pi * np.arange(STEPS) / STEPS
print("     a   H2_db   H4_db   ac_rms_db")
for a in (2.0, 4.0, 8.0, 16.0, 32.0, 64.0, 256.0):
    value = even(a * np.sin(theta))
    ac = value - value.mean()
    spectrum = np.fft.rfft(ac) * (2.0 / STEPS)
    rms = math.sqrt(float(np.mean(ac ** 2)))
    print(f"{a:6.1f} {20*math.log10(max(abs(spectrum[2]),1e-30)):7.2f} "
          f"{20*math.log10(max(abs(spectrum[4]),1e-30)):7.2f} "
          f"{20*math.log10(max(rms,1e-30)):10.2f}")
