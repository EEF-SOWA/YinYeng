"""Re-renders every case with a candidate binary and compares against the baseline.

Usage: compare.py CANDIDATE_BIN [--baseline-bin BIN] [--baseline summary.csv] [--repeats 3] [-v]
Exit code 1 when any parity or finiteness flag is raised.
"""
import argparse, csv, math, os, tempfile
import harm

FLOOR = -120.0  # dBc below this is numerical noise; deltas are taken on the clamped value
YIN_EVEN_MAX = -60.0
YANG_ODD_RISE = 6.0
YANG_ODD_MIN = -100.0  # a rise that stays below this is still inaudible noise


def load_csv(path):
    rows = {}
    for r in csv.DictReader(open(path)):
        rows[r['id']] = {k: (float(v) if v not in ('', None) and k not in ('id', 'kind') else v)
                         for k, v in r.items()}
    return rows


def hs(row):
    return {k: row[k] for k in ('h%d_dBc' % k for k in range(2, 10)) if row.get(k) not in (None, '')}


def flags(case, base, cand):
    out = []
    if not all(math.isfinite(v) for k, v in cand.items() if isinstance(v, float)):
        out.append('NONFINITE')
    ch, bh = hs(cand), hs(base)
    if case['kind'] == 'yin':
        out += ['YIN-EVEN H%d %.1f' % (k, ch['h%d_dBc' % k]) for k in (2, 4, 6, 8) if ch['h%d_dBc' % k] > YIN_EVEN_MAX]
    if case['kind'] == 'yang':
        out += ['YANG-ODD H%d +%.1f' % (k, ch['h%d_dBc' % k] - bh['h%d_dBc' % k]) for k in (3, 5, 7, 9)
                if ch['h%d_dBc' % k] > max(bh['h%d_dBc' % k] + YANG_ODD_RISE, YANG_ODD_MIN)]
    return out


def worst_h(base, cand):
    d = {k: max(cand[k], FLOOR) - max(base[k], FLOOR) for k in hs(base) if k in hs(cand)}
    if not d:
        return '-'
    k = max(d, key=lambda k: abs(d[k]))
    return '%s %+.1f' % (k[:2].upper(), d[k])


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('candidate')
    ap.add_argument('--baseline-bin', help='re-render the baseline with this binary instead of reading the CSV')
    ap.add_argument('--baseline', default=os.path.join(harm.HERE, 'summary.csv'))
    ap.add_argument('--repeats', type=int, default=3)
    ap.add_argument('-v', action='store_true', help='print every harmonic')
    a = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        cand = harm.run_all(a.candidate, tmp, a.repeats)
        base = harm.run_all(a.baseline_bin, tmp, a.repeats) if a.baseline_bin else load_csv(a.baseline)
    print('%-30s %8s %8s %7s %7s %-10s %7s %7s %6s  %s' % (
        'case', 'rms_b', 'rms_c', 'peak_b', 'peak_c', 'worstH dB', 'ms_b', 'ms_c', 'ms%', 'flags'))
    bad = 0
    for c in harm.load_cases():
        b, n = base[c['id']], cand[c['id']]
        fl = flags(c, b, n)
        bad += bool(fl)
        print('%-30s %8.2f %8.2f %7.4f %7.4f %-10s %7.0f %7.0f %+5.0f%%  %s' % (
            c['id'], b['rms_dbfs'], n['rms_dbfs'], b['peak'], n['peak'], worst_h(b, n),
            b['render_ms'], n['render_ms'], 100 * (n['render_ms'] / b['render_ms'] - 1), '; '.join(fl)))
        if a.v and hs(b):
            print('    base ' + ' '.join('%7.1f' % v for v in hs(b).values()))
            print('    cand ' + ' '.join('%7.1f' % v for v in hs(n).values()))
    tb, tc = sum(r['render_ms'] for r in base.values()), sum(r['render_ms'] for r in cand.values())
    print('total render ms: baseline %.0f candidate %.0f (%+.0f%%); %d case(s) flagged' % (tb, tc, 100 * (tc / tb - 1), bad))
    raise SystemExit(1 if bad else 0)


main()
