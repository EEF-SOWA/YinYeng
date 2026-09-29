#!/usr/bin/env python3
r"""Drive-law sweeps used by REPORT.md (2026-09-29).

Metric ('engine drive-law slope'): OLS of 20*log10(THD) against output RMS in
dBFS, from a 1 kHz sine at -18 dBFS driven +9..+24 dB, 48 kHz, 512-sample
blocks, settled 1 s (48000 samples = 1000 cycles) analysed.

  source          drive raised at the source level, Input knob at 0 dB,
                  output trim -18 dB so neither output ceiling can engage.
                  This is the preamp-gain-stage equivalent and is invariant to
                  the 2026-09-28 dry-path change (verified bit-identical).
  trim-excluded   Input knob swept, output trim -18 dB (ceiling excluded).
  trim-legacy     Input knob swept, output trim 0 dB. This reproduces the
                  committed 2026-09-23 harmonics-drive-curve.csv exactly.

Builds (arm64 Release, YINYENG_ENABLE_WDF=ON, YINYENG_BUILD_PLUGIN=OFF,
YINYENG_CIRCUIT_BLEND=0.35, everything else at the CMake defaults):

  for d in 0 1.0 1.25 1.5; do
    cmake -S <tree> -B <out> -DCMAKE_BUILD_TYPE=Release \
      -DYINYENG_BUILD_PLUGIN=OFF -DYINYENG_ENABLE_WDF=ON \
      -DYINYENG_LEVEL_DENSITY=$d ...
  done
  git worktree add --detach <out> 3ce443c   # 2026-09-23 engine
"""
import csv, math, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, 'quality')
import numpy as np
from reference_harmonics import measure

PATHS = {'odd': (1.0, 0.0), 'even': (0.0, 1.0), 'bal': (0.5, 0.5), 'both': (1.0, 1.0)}
LEVELS = [9, 10.5, 12, 13.5, 15, 16.5, 18, 19.5, 21, 22.5, 24]

# name, renderer path, density label, protocols
RENDERERS = [
    ('head-d0', '/private/tmp/yy-density-20260929/d0/YinYengQualityRender', '0', ('source',)),
    ('head-d1.0', '/private/tmp/yy-density-20260929/d1.0/YinYengQualityRender', '1.0', ('source',)),
    ('head-d1.25', '/private/tmp/yy-density-20260929/d1.25/YinYengQualityRender', '1.25', ('source',)),
    ('head-d1.5', '/private/tmp/yy-density-20260929/d1.5/YinYengQualityRender', '1.5', ('source',)),
    ('head-d2.0-outofrange', '/private/tmp/yy-head/b-d2.0/YinYengQualityRender', '2.0', ('source',)),
    ('engine-3ce443c', '/private/tmp/yy-0923/build/YinYengQualityRender', '1.5',
     ('source', 'trim-excluded', 'trim-legacy')),
]

OUT_DB = {'source': -18.0, 'trim-excluded': -18.0, 'trim-legacy': 0.0}


def render(renderer, out, yin, yang, level, protocol):
    if protocol == 'source':
        amp, trim = 10 ** ((-18 + level) / 20), 0.0
    else:
        amp, trim = 10 ** (-18 / 20), level
    subprocess.run([renderer, '--output', str(out), '--fixture', 'sine',
                    '--sample-rate', '48000', '--duration-samples', '96000',
                    '--block-pattern', '512', '--frequency-hz', '1000',
                    '--amplitude', repr(amp), '--yin', repr(yin), '--yang', repr(yang),
                    '--input-db', repr(trim), '--mix', '1',
                    '--output-db', repr(OUT_DB[protocol]),
                    '--auto-gain', 'false', '--bypass', 'false'],
                   capture_output=True, check=True)


FIELDS = ['renderer', 'density', 'protocol', 'path', 'yin', 'yang', 'level_db',
          'rms_dbfs', 'peak_dbfs', 'crest_db', 'h1_dbfs', 'thd_percent_fft',
          'thd_db', 'h2_rel_db', 'h3_rel_db', 'h4_rel_db']

out_csv = Path(sys.argv[1])
out_csv.parent.mkdir(parents=True, exist_ok=True)
rows = []
with tempfile.TemporaryDirectory() as tmp:
    for name, renderer, density, protocols in RENDERERS:
        for protocol in protocols:
            for pname, (yin, yang) in PATHS.items():
                for level in LEVELS:
                    wav = Path(tmp) / 'r.wav'
                    render(renderer, wav, yin, yang, level, protocol)
                    m = measure(wav, 1000.0, 48000)
                    rows.append({
                        'renderer': name, 'density': density, 'protocol': protocol,
                        'path': pname, 'yin': yin, 'yang': yang, 'level_db': level,
                        'rms_dbfs': round(m['rms_dbfs'], 4),
                        'peak_dbfs': round(m['peak_dbfs'], 4),
                        'crest_db': round(m['crest_db'], 4),
                        'h1_dbfs': round(m['h1_dbfs'], 4),
                        'thd_percent_fft': round(m['thd_percent_fft'], 6),
                        'thd_db': round(20 * math.log10(m['thd_percent_fft'] / 100), 4),
                        'h2_rel_db': round(m['h2_rel_db'], 4),
                        'h3_rel_db': round(m['h3_rel_db'], 4),
                        'h4_rel_db': round(m['h4_rel_db'], 4),
                    })

with out_csv.open('w', newline='') as f:
    writer = csv.DictWriter(f, fieldnames=FIELDS)
    writer.writeheader()
    writer.writerows(rows)
print('wrote', out_csv, len(rows), 'rows')
print()
print('drive-law slope = OLS of thd_db vs rms_dbfs')
for name, _, _, protocols in RENDERERS:
    for protocol in protocols:
        for pname in PATHS:
            sel = [r for r in rows if r['renderer'] == name and r['protocol'] == protocol
                   and r['path'] == pname]
            if len(sel) < 3:
                continue
            xs = [r['rms_dbfs'] for r in sel]
            ys = [r['thd_db'] for r in sel]
            print(f'  {name:24} {protocol:14} {pname:5} n={len(sel):2} '
                  f'slope={np.polyfit(xs, ys, 1)[0]:6.3f}  rms {min(xs):7.2f}..{max(xs):7.2f}')
    print()
