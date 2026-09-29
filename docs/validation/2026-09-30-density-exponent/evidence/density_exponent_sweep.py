#!/usr/bin/env python3
r"""Density-exponent sweeps used by REPORT.md (2026-09-30).

Metric is the one fixed by docs/validation/2026-09-29-drive-law-slope/REPORT.md:
OLS of 20*log10(THD) against output RMS in dBFS, from a 1 kHz sine at
-18 dBFS driven +9..+24 dB at the source level with the Input knob at 0 dB and
the output trim at -18 dB, so neither output ceiling can engage. 48 kHz,
512-sample blocks, settled 1 s (48000 samples = 1000 cycles) analysed.

The 'ceiling' rows use the same drive with the output trim at 0 dB. They are
not a drive-law measurement; they report what the shipped trim does to peak
and crest at the top of the sweep.

Builds (arm64 Release, YINYENG_ENABLE_WDF=ON, YINYENG_BUILD_PLUGIN=OFF,
YINYENG_CIRCUIT_BLEND=0.35 and every other knob at the CMake default):

  for spec in 0.5 0.75 1.0 1.5; do
    cmake -S <tree> -B <out> -DCMAKE_BUILD_TYPE=Release \
      -DYINYENG_BUILD_PLUGIN=OFF -DYINYENG_ENABLE_WDF=ON \
      -DYINYENG_LEVEL_DENSITY=1.5 -DYINYENG_DENSITY_EXP=$spec ...
  done
  # plus density 1.0 at exponent 0.75 and 1.0
"""
import csv, math, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, 'quality')
import numpy as np
from reference_harmonics import measure

PATHS = {'bal': (0.5, 0.5), 'odd': (1.0, 0.0), 'even': (0.0, 1.0)}
LEVELS = [9, 10.5, 12, 13.5, 15, 16.5, 18, 19.5, 21, 22.5, 24]

# label, renderer path, density, exponent, protocols
RENDERERS = [
    ('d1.5-exp0.5', '/private/tmp/yy-exp/e0.5/YinYengQualityRender', '1.5', '0.5', ('source', 'ceiling')),
    ('d1.5-exp0.75', '/private/tmp/yy-exp/e0.75/YinYengQualityRender', '1.5', '0.75', ('source',)),
    ('d1.5-exp1.0', '/private/tmp/yy-exp/e1.0/YinYengQualityRender', '1.5', '1.0', ('source', 'ceiling')),
    ('d1.5-exp1.5', '/private/tmp/yy-exp/e1.5/YinYengQualityRender', '1.5', '1.5', ('source', 'ceiling')),
    ('d1.0-exp0.75', '/private/tmp/yy-exp/e0.75-d1.0/YinYengQualityRender', '1.0', '0.75', ('source',)),
    ('d1.0-exp1.0', '/private/tmp/yy-exp/e1.0-d1.0/YinYengQualityRender', '1.0', '1.0', ('source',)),
]

OUT_DB = {'source': -18.0, 'ceiling': 0.0}


def render(renderer, out, yin, yang, level, protocol):
    amplitude = 10 ** ((-18 + level) / 20)
    subprocess.run([renderer, '--output', str(out), '--fixture', 'sine',
                    '--sample-rate', '48000', '--duration-samples', '96000',
                    '--block-pattern', '512', '--frequency-hz', '1000',
                    '--amplitude', repr(amplitude), '--yin', repr(yin), '--yang', repr(yang),
                    '--input-db', '0', '--mix', '1',
                    '--output-db', repr(OUT_DB[protocol]),
                    '--auto-gain', 'false', '--bypass', 'false'],
                   capture_output=True, check=True)


FIELDS = ['label', 'density', 'exponent', 'protocol', 'path', 'yin', 'yang', 'level_db',
          'rms_dbfs', 'peak_dbfs', 'crest_db', 'h1_dbfs', 'thd_percent_fft',
          'thd_db', 'h2_rel_db', 'h3_rel_db']

out_csv = Path(sys.argv[1])
out_csv.parent.mkdir(parents=True, exist_ok=True)
rows = []
with tempfile.TemporaryDirectory() as tmp:
    for label, renderer, density, exponent, protocols in RENDERERS:
        for protocol in protocols:
            for pname, (yin, yang) in PATHS.items():
                for level in LEVELS:
                    wav = Path(tmp) / 'r.wav'
                    render(renderer, wav, yin, yang, level, protocol)
                    m = measure(wav, 1000.0, 48000)
                    rows.append({
                        'label': label, 'density': density, 'exponent': exponent,
                        'protocol': protocol, 'path': pname, 'yin': yin, 'yang': yang,
                        'level_db': level,
                        'rms_dbfs': round(m['rms_dbfs'], 4),
                        'peak_dbfs': round(m['peak_dbfs'], 4),
                        'crest_db': round(m['crest_db'], 4),
                        'h1_dbfs': round(m['h1_dbfs'], 4),
                        'thd_percent_fft': round(m['thd_percent_fft'], 6),
                        'thd_db': round(20 * math.log10(m['thd_percent_fft'] / 100), 4),
                        'h2_rel_db': round(m['h2_rel_db'], 4),
                        'h3_rel_db': round(m['h3_rel_db'], 4),
                    })

with out_csv.open('w', newline='') as f:
    writer = csv.DictWriter(f, fieldnames=FIELDS)
    writer.writeheader()
    writer.writerows(rows)
print('wrote', out_csv, len(rows), 'rows')
print()
print('drive-law slope = OLS of thd_db vs rms_dbfs (protocol=source, ceiling excluded)')
for label, _, density, exponent, _ in RENDERERS:
    for pname in PATHS:
        sel = [r for r in rows if r['label'] == label and r['protocol'] == 'source'
               and r['path'] == pname]
        xs = [r['rms_dbfs'] for r in sel]
        ys = [r['thd_db'] for r in sel]
        thd_last = sel[-1]['thd_percent_fft']
        print(f'  {label:14} density={density:4} exp={exponent:4} {pname:4} '
              f'slope={np.polyfit(xs, ys, 1)[0]:6.3f}  rms {min(xs):7.2f}..{max(xs):7.2f}  '
              f'thd@+24 {thd_last:7.3f}%')
    print()
print('shipped trim (0 dB) ceiling check, bal/odd at the top of the sweep')
for label, _, density, exponent, _ in RENDERERS:
    for pname in ('bal', 'odd'):
        sel = [r for r in rows if r['label'] == label and r['protocol'] == 'ceiling'
               and r['path'] == pname and r['level_db'] >= 18]
        if not sel:
            continue
        peaks = ', '.join(f'+{r["level_db"]:g}: peak {r["peak_dbfs"]:6.2f} crest {r["crest_db"]:5.2f}'
                          for r in sel)
        print(f'  {label:14} {pname:4} {peaks}')
    print()
