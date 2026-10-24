#!/usr/bin/env python3
"""Measure tier-transition level/phase error against the destination static render."""
from __future__ import annotations
import math, pathlib, subprocess, sys
import numpy as np

RATE = 48000.0
SWITCH = 32768
WINDOW = 480
OFFSETS = (480, 960, 1920, 4800)
BASE = pathlib.Path('/tmp/t9-linear-20261024/baseline/data')
FREQS = (1000, 5000, 7400, 10000)
TRANSITIONS = ((0,1),(0,2),(1,0),(1,2),(2,0),(2,1))

def load(p): return np.fromfile(p, dtype='<f4').astype(np.float64)

def fit(x, freq, start):
    n = np.arange(start, start+WINDOW, dtype=np.float64)
    A = np.stack([np.cos(2*np.pi*freq*n/RATE), np.sin(2*np.pi*freq*n/RATE)], axis=1)
    coef, *_ = np.linalg.lstsq(A, x[start:start+WINDOW], rcond=None)
    return complex(coef[0], coef[1])

def render(harness, out, freq, q, from_q, to_q):
    cmd = [harness, '--output', str(out), '--sample-rate', '48000', '--frequency', str(freq),
           '--amplitude', '1.0', '--samples', '65536', '--block', '64', '--switch', str(SWITCH),
           '--quality', str(q), '--from-quality', str(from_q), '--to-quality', str(to_q),
           '--layout', 'mono', '--yin', '1.0', '--yang', '0.0', '--mix', '1.0']
    subprocess.run(cmd, check=True)
    return load(out)

def target(freq, q):
    return load(BASE / f'baseline-mono-tier-ctl-q{q}-{freq}.raw')

def main():
    harness = sys.argv[1]; tag = sys.argv[2]
    root = pathlib.Path('/tmp/t9-dsp-lab')/f'renders-{tag}'
    root.mkdir(exist_ok=True)
    print(f'== {tag} ({harness})')
    print('trans  freq   +10ms            +20ms            +40ms            +100ms')
    worst = 0.0
    for (a, b) in TRANSITIONS:
        for freq in FREQS:
            y = render(harness, root/f'{tag}-q{a}q{b}-{freq}.raw', freq, a, a, b)
            t = target(freq, b)
            cells = []
            for off in OFFSETS:
                r = fit(y, freq, SWITCH+off)/fit(t, freq, SWITCH+off)
                db = 20*math.log10(abs(r)); deg = math.degrees(np.angle(r))
                cells.append(f'{db:+.3f}dB/{deg:+.2f}deg')
                if off == OFFSETS[0]:
                    worst = max(worst, abs(db))
            print(f'q{a}q{b}  {freq:>5}  ' + '  '.join(cells))
    print(f'worst first-window |dB| = {worst:.3f}')

main()

