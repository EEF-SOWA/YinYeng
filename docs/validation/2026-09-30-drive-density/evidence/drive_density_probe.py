import argparse, math, subprocess, sys, tempfile
from pathlib import Path

sys.path.insert(0, 'quality')
import numpy as np  # noqa: E402
from reference_harmonics import measure  # noqa: E402

MACROS = {'bal': (0.5, 0.5), 'odd': (1.0, 0.0), 'even': (0.0, 1.0)}


def render(renderer, out, yin, yang, input_db, mode, output_db, amp_db=-18.0):
    if mode == 'source':
        amplitude = 10 ** ((amp_db + input_db) / 20)
        trim = 0.0
    elif mode == 'trim':
        amplitude = 10 ** (amp_db / 20)
        trim = input_db
    else:
        amplitude = 10 ** ((amp_db + input_db) / 20)
        trim = input_db
    cmd = [str(renderer), '--output', str(out), '--fixture', 'sine',
           '--sample-rate', '48000', '--duration-samples', '96000',
           '--block-pattern', '512', '--frequency-hz', '1000',
           '--amplitude', repr(amplitude), '--yin', str(yin),
           '--yang', str(yang), '--input-db', str(trim), '--mix', '1',
           '--output-db', str(output_db), '--auto-gain', 'false', '--bypass', 'false']
    done = subprocess.run(cmd, capture_output=True, text=True, timeout=180)
    if done.returncode:
        raise SystemExit(done.stderr or done.stdout)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--renderer', required=True)
    ap.add_argument('--label', default='')
    ap.add_argument('--path', default='bal')
    ap.add_argument('--mode', default='trim', choices=('trim', 'source', 'both'))
    ap.add_argument('--output-db', type=float, default=-18.0)
    ap.add_argument('--amp-db', type=float, default=-18.0)
    ap.add_argument('--yin', type=float, default=None)
    ap.add_argument('--yang', type=float, default=None)
    ap.add_argument('--levels', default='9,12,15,18,21,24')
    args = ap.parse_args()
    levels = [float(v) for v in args.levels.split(',')]
    yin, yang = MACROS[args.path]
    if args.yin is not None:
        yin = args.yin
    if args.yang is not None:
        yang = args.yang
    print(f'## {args.label or args.renderer} path={args.path} mode={args.mode} out={args.output_db:g} amp={args.amp_db:g}')
    print('    in    rms    peak  crest  h1      thd%     h2      h3')
    xs, ys = [], []
    with tempfile.TemporaryDirectory() as tmp:
        for lv in levels:
            out = Path(tmp) / f'{lv}.wav'
            render(args.renderer, out, yin, yang, lv, args.mode, args.output_db, args.amp_db)
            m = measure(out, 1000.0, 48000)
            thd_db = 20 * math.log10(m['thd_percent_fft'] / 100)
            xs.append(m['rms_dbfs']); ys.append(thd_db)
            print(f'  {lv:5.1f} {m["rms_dbfs"]:7.2f} {m["peak_dbfs"]:7.2f} {m["crest_db"]:6.2f} {m["h1_dbfs"]:7.2f} {m["thd_percent_fft"]:7.3f} {m["h2_rel_db"]:7.2f} {m["h3_rel_db"]:7.2f}')
    print(f'  slope={np.polyfit(xs, ys, 1)[0]:.3f}')


if __name__ == '__main__':
    main()
