#!/usr/bin/env python3
r"""Show that the committed 2026-09-23 drive-curve CSV is reproduced exactly by
the 3ce443c engine when the Input knob is swept at output trim 0 dB, the
balanced row is rendered with yin=yang=1.0, and the output soft ceiling is
therefore in the measurement.

Reference: docs/validation/2026-09-23-uad-reference/evidence/harmonics-drive-curve.csv
Rebuild:   evidence/drive-law-sweep.csv, rows renderer=engine-3ce443c, protocol=legacy
"""
import csv, math, sys
from pathlib import Path

import numpy as np

WORKTREE = Path(__file__).resolve().parents[4]
COMMITTED = WORKTREE / 'docs/validation/2026-09-23-uad-reference/evidence/harmonics-drive-curve.csv'
REBUILD = Path(__file__).resolve().parent / 'drive-law-sweep.csv'

# committed scenario prefix -> rebuild path (yin, yang)
MAP = {'odd': 'odd', 'even': 'even', 'bal': 'both'}


def level_of(scenario):
    return float(scenario.split('_', 1)[1][:-2].replace('p', '.'))


committed = list(csv.DictReader(COMMITTED.open()))
rebuild = [r for r in csv.DictReader(REBUILD.open())
           if r['renderer'] == 'engine-3ce443c' and r['protocol'] == 'legacy']
index = {(r['path'], float(r['level_db'])): r for r in rebuild}

PAIRS = [('rms_dbfs', 2), ('peak_dbfs', 2), ('crest_db', 2), ('h1_dbfs', 2),
         ('thd_percent_fft', 3), ('h2_rel_db', 2), ('h3_rel_db', 2)]

worst = 0.0
for name, path in MAP.items():
    rows = sorted([r for r in committed if r['scenario'].startswith(name + '_')],
                  key=lambda r: level_of(r['scenario']))
    print(f'== {name} (rebuild path={path})')
    for r in rows:
        level = level_of(r['scenario'])
        twin = index[(path, level)]
        deltas = []
        for field, digits in PAIRS:
            delta = abs(float(r[field]) - float(twin[field]))
            worst = max(worst, delta)
            deltas.append(f'{field}={delta:.{digits + 3}g}')
        print(f'   +{level:5.1f} dB  ' + '  '.join(deltas))
    xs = [float(r['rms_dbfs']) for r in rows]
    ys = [20 * math.log10(float(r['thd_percent_fft']) / 100) for r in rows]
    tx = [float(index[(path, level_of(r['scenario']))]['rms_dbfs']) for r in rows]
    ty = [float(index[(path, level_of(r['scenario']))]['thd_db']) for r in rows]
    print(f'   slope committed={np.polyfit(xs, ys, 1)[0]:.3f}  rebuild={np.polyfit(tx, ty, 1)[0]:.3f}')

print()
print(f'worst absolute column difference: {worst:.6g}')
print('PASS' if worst < 1e-3 else 'FAIL')
sys.exit(0 if worst < 1e-3 else 1)
