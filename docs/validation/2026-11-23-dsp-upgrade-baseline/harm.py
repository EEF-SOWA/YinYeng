"""Renders cases.json with a renderer binary and measures H1..H9, peak, RMS and render time.

Usage: harm.py BIN WAVDIR OUT.csv [REPEATS]   (records a baseline: WAVs + summary CSV)
"""
import csv, json, os, statistics, subprocess, sys, time
import numpy as np
import soundfile as sf

FS = 48000
HERE = os.path.dirname(os.path.abspath(__file__))
COLS = (['id', 'quality', 'kind', 'freq', 'rms_dbfs', 'peak', 'h1_dbfs']
        + ['h%d_dBc' % k for k in range(2, 10)] + ['render_ms'])


def db(x):
    return float(20 * np.log10(x + 1e-12))


def load_cases():
    return json.load(open(os.path.join(HERE, 'cases.json')))


def render(binary, case, out):
    cmd = [binary, '--output', out, '--sample-rate', str(FS), '--block-pattern', '512',
           '--quality', str(case['quality'])] + case['args']
    t = time.perf_counter()
    subprocess.run(cmd, check=True, capture_output=True)
    return time.perf_counter() - t


def analyse(path, case):
    x, _ = sf.read(path, dtype='float64')
    f = case['freq']
    if not f:  # fixtures and two-tone: level only, whole file
        return dict(rms_dbfs=db(np.sqrt(np.mean(x * x))), peak=float(np.abs(x).max()))
    seg = x[-FS:]  # last 1 s is a whole number of cycles for integer f
    n = np.arange(len(seg))
    # harmonics above Nyquist fold back, so Hk is the energy at k*f aliased into the band
    h = [2 * abs(np.dot(seg, np.exp(-2j * np.pi * f * k * n / FS))) / len(seg) for k in range(1, 10)]
    row = dict(rms_dbfs=db(np.sqrt(np.mean(seg * seg))), peak=float(np.abs(seg).max()), h1_dbfs=db(h[0]))
    row.update({'h%d_dBc' % k: db(h[k - 1] / h[0] if h[0] else 0) for k in range(2, 10)})
    return row


def run_all(binary, outdir, repeats=3):
    rows = {}
    for c in load_cases():
        out = os.path.join(outdir, c['id'] + '.wav')
        times = [render(binary, c, out) for _ in range(repeats)]
        row = dict(id=c['id'], quality=c['quality'], kind=c['kind'], freq=c['freq'] or '',
                   render_ms=statistics.median(times) * 1000)
        row.update(analyse(out, c))
        rows[c['id']] = row
    return rows


def write_csv(rows, path):
    fmt = lambda v: '' if v is None else ('%.4f' % v if isinstance(v, float) else v)
    with open(path, 'w', newline='') as fh:
        w = csv.writer(fh)
        w.writerow(COLS)
        for r in rows.values():
            w.writerow([fmt(r.get(c)) for c in COLS])


if __name__ == '__main__':
    binary, wavdir, out = sys.argv[1:4]
    os.makedirs(wavdir, exist_ok=True)
    write_csv(run_all(binary, wavdir, int(sys.argv[4]) if len(sys.argv) > 4 else 3), out)
