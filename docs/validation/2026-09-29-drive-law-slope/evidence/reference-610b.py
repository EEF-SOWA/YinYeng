#!/usr/bin/env python3
r"""Recompute the 610-B reference drive-law slope from the committed
2026-09-22 soundcraft evidence.

Source: docs/validation/2026-09-22-uad-reference/evidence/harmonics-all.csv
series=drive, label=610-B.

b610_gain_040/050/060 are three byte-identical rows for the same knob step, and
b610_mic500_gain_050 is a different input-select setting, so the clean grate is
the five unique Gain points 000/020/040/080/100.

Peak stays at -7.83 dBFS or lower and crest at 3.01-3.04 across the sweep, so
the 610-B curve is not output limited and can be compared with a ceiling-free
YinYeng sweep.
"""
import csv, math
from pathlib import Path

import numpy as np

CSV = (Path(__file__).resolve().parents[2] /
       '2026-09-22-uad-reference/evidence/harmonics-all.csv')
UNIQUE = {'b610_gain_000', 'b610_gain_020', 'b610_gain_040',
          'b610_gain_080', 'b610_gain_100'}

rows = [r for r in csv.DictReader(CSV.open())
        if r['label'] == '610-B' and r['series'] == 'drive']

print('scenario                    rms     peak   crest   thd%     thd_db')
for r in sorted(rows, key=lambda r: r['scenario']):
    thd_db = 20 * math.log10(float(r['thd_percent_fft']) / 100)
    mark = ' *' if r['scenario'] in UNIQUE else '  (excluded)'
    print(f'{r["scenario"]:26} {float(r["rms_dbfs"]):7.2f} {float(r["peak_dbfs"]):7.2f} '
          f'{float(r["crest_db"]):6.2f} {float(r["thd_percent_fft"]):8.4f} {thd_db:8.2f}{mark}')

selected = sorted([r for r in rows if r['scenario'] in UNIQUE],
                  key=lambda r: float(r['rms_dbfs']))
xs = [float(r['rms_dbfs']) for r in selected]
ys = [20 * math.log10(float(r['thd_percent_fft']) / 100) for r in selected]
slope = np.polyfit(xs, ys, 1)[0]
print()
print(f'clean points: {len(selected)}   output span: {xs[0]:.2f}..{xs[-1]:.2f} dBFS '
      f'({xs[-1] - xs[0]:.2f} dB)')
print(f'THD span: {ys[0]:.2f}..{ys[-1]:.2f} dB ({ys[-1] - ys[0]:.2f} dB)')
print(f'OLS slope = {slope:.3f} dB THD per dB output')
print()
print('NOTE: the 2026-09-23 plan quotes ~1.17. That value comes from its prose')
print('definition ("dB of THD per dB of level", Input-knob axis), not from this')
print('OLS. Confirm which axis a target should use before tuning.')
