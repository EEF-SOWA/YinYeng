#!/usr/bin/env python3
"""Compare two REAPER smoke renders (default vs analogFinish) and report
level/spectral deltas. Decodes 16/24/32-bit PCM WAV via wave + numpy.

Usage: analyze_finish_render.py <default.wav> <finish.wav> [--report <path>]
"""

import argparse
import hashlib
import math
import sys
import wave

import numpy as np

BANDS = [
    ("sub<200", 20, 200),
    ("low200-1k", 200, 1000),
    ("mid1k-4k", 1000, 4000),
    ("hf4k-10k", 4000, 10000),
    ("hf>10k", 10000, 20000),
]
TONES = [
    ("997", 997),
    ("H2-1994", 1994),
    ("H3-2991", 2991),
    ("H5-4985", 4985),
    ("H7-6979", 6979),
]


def decode(path):
    with wave.open(path, "rb") as w:
        n, ch, sw, sr = (
            w.getnframes(),
            w.getnchannels(),
            w.getsampwidth(),
            w.getframerate(),
        )
        raw = w.readframes(n)
    if sw == 2:
        x = np.frombuffer(raw, dtype="<i2").astype(np.float64) / 32768.0
    elif sw == 3:
        b = np.frombuffer(raw, dtype=np.uint8).reshape(-1, 3)
        v = (
            b[:, 0].astype(np.int32)
            | (b[:, 1].astype(np.int32) << 8)
            | (b[:, 2].astype(np.int32) << 16)
        )
        v = np.where(v >= 1 << 23, v - (1 << 24), v)
        x = v.astype(np.float64) / float(1 << 23)
    elif sw == 4:
        x = np.frombuffer(raw, dtype="<i4").astype(np.float64) / float(1 << 31)
    else:
        raise SystemExit(f"unsupported sample width: {sw}")
    x = x.reshape(-1, ch).mean(axis=1)  # mono sum
    return x, sr


def db(v):
    return 20.0 * math.log10(max(v, 1e-12))


def band_db(spec, sr, lo, hi):
    freqs = np.fft.rfftfreq(len(spec) * 2, 1.0 / sr)
    # spec is rfft of signal; rebuild freqs from length instead
    return None


def analyze(path):
    x, sr = decode(path)
    n = len(x)
    peak = np.max(np.abs(x))
    rms = math.sqrt(float(np.mean(x * x)))
    spec = np.abs(np.fft.rfft(x))
    freqs = np.fft.rfftfreq(n, 1.0 / sr)
    out = {
        "frames": n,
        "sr": sr,
        "dur": n / sr,
        "peak_dbfs": db(peak),
        "rms_dbfs": db(rms),
    }
    for name, lo, hi in BANDS:
        m = (freqs >= lo) & (freqs < hi)
        out["band_" + name] = db(math.sqrt(float(np.mean(spec[m] ** 2))) if m.any() else 0.0)
    for name, f in TONES:
        i = int(round(f * n / sr))
        out["tone_" + name] = db(float(spec[max(i - 2, 0) : i + 3].max()))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("default_wav")
    ap.add_argument("finish_wav")
    ap.add_argument("--report")
    args = ap.parse_args()

    lines = []
    d = analyze(args.default_wav)
    f = analyze(args.finish_wav)
    md5 = lambda p: hashlib.md5(open(p, "rb").read()).hexdigest()
    lines.append(f"default : {args.default_wav}")
    lines.append(f"finish  : {args.finish_wav}")
    lines.append(f"md5 default={md5(args.default_wav)} finish={md5(args.finish_wav)}")
    lines.append(f"identical_files={md5(args.default_wav) == md5(args.finish_wav)}")
    lines.append("")
    lines.append(f"{'metric':<14}{'default':>12}{'finish':>12}{'delta':>10}")
    for k in ["dur", "peak_dbfs", "rms_dbfs"]:
        dv = f[k]
        if k == "dur":
            lines.append(f"{k:<14}{dv:>12.3f}{f[k]:>12.3f}{f[k]-dv:>+10.3f}")
        else:
            lines.append(f"{k:<14}{dv:>12.2f}{f[k]:>12.2f}{f[k]-dv:>+10.2f}")
    for prefix in ["band_", "tone_"]:
        for k in sorted(d):
            if k.startswith(prefix):
                lines.append(
                    f"{k:<14}{d[k]:>12.2f}{f[k]:>12.2f}{f[k]-d[k]:>+10.2f}"
                )
    text = "\n".join(lines)
    print(text)
    if args.report:
        with open(args.report, "w") as fh:
            fh.write(text + "\n")
    identical = md5(args.default_wav) == md5(args.finish_wav)
    return 0 if not identical else 1


if __name__ == "__main__":
    sys.exit(main())
