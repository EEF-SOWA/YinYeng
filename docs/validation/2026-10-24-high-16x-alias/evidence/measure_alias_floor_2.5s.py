#!/usr/bin/env python3
"""Alias floor measured three ways: the H32 gate, the internal-rate fold model,
and a broadband non-harmonic residual in the audible band.

The H32 gate folds harmonics of the probe tone at the *host* rate only. A 16x
High path at 44.1 kHz runs at 705.6 kHz, so a 10 kHz tone's H69 (690 kHz) folds
to 15.6 kHz inside the implementation before the host-rate filter sees it. That
component is invisible to a host-rate H2-H32 scan.
"""

from __future__ import annotations

import json
import math
import pathlib
import sys

import numpy as np

REPO = pathlib.Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng")
sys.path.insert(0, str(REPO / "quality"))

from sound_review import _read_mono, _render  # noqa: E402

RENDERER = pathlib.Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
OUT = pathlib.Path("/tmp/alias-floor.json")
RATES = [44100, 48000, 96000, 192000]
SETTLE_SECONDS = 2.5
BODY_SECONDS = 0.25
CAP = 20_000.0
WORK = pathlib.Path("/tmp/settle-check/work-2.5s")

# Nominal stages from PluginProcessor.h; prepare() drops one per doubling of
# the host rate above 48 kHz and clamps to [1, 4].
NOMINAL_STAGES = {0: 2, 1: 2, 2: 4}
CASES = (("yin", 1.0, 0.0), ("yang", 0.0, 1.0), ("bal", 0.7, 0.5))
FREQS = (10000.0,)


def active_stages(quality: int, host: int) -> int:
    shift = max(0, round(math.log2(max(1.0, host / 48000.0))))
    return min(4, max(1, NOMINAL_STAGES[quality] - shift))


def window(rate: int, tone: float) -> tuple[int, int]:
    unit = rate // math.gcd(rate, int(round(tone)))
    body = max(unit, (int(rate * BODY_SECONDS) // unit) * unit)
    return int(rate * SETTLE_SECONDS), body


def fold(frequency: float, rate: float) -> float:
    folded = frequency % rate
    return rate - folded if folded > rate * 0.5 else folded


def tone_magnitude(signal: np.ndarray, rate: float, frequency: float) -> float:
    n = np.arange(signal.size)
    angular = 2.0 * np.pi * frequency / rate
    sine = float(np.dot(signal, np.sin(angular * n)))
    cosine = float(np.dot(signal, np.cos(angular * n)))
    return 2.0 * math.hypot(sine, cosine) / signal.size


def in_band_harmonics(rate: int, tone: float) -> set[float]:
    bins: set[float] = set()
    order = 1
    while tone * order < rate * 0.5:
        bins.add(round(tone * order, 6))
        order += 1
    return bins


def alias_energy(signal: np.ndarray, rate: int, tone: float, orders) -> float:
    in_band = in_band_harmonics(rate, tone)
    energy = 0.0
    measured: set[float] = set()
    for order in orders:
        harmonic = tone * order
        if harmonic <= rate * 0.5:
            continue
        alias = fold(harmonic, rate)
        if alias <= 0.0 or alias >= CAP:
            continue
        key = round(alias, 6)
        if key in measured or any(abs(alias - candidate) < 1.0 for candidate in in_band):
            continue
        measured.add(key)
        magnitude = tone_magnitude(signal, rate, alias)
        energy += magnitude * magnitude
    return energy


def alias_energy_model(signal: np.ndarray, rate: int, tone: float, internal: int) -> float:
    """Fold at the internal rate first, then fold what survives decimation."""
    in_band = in_band_harmonics(rate, tone)
    energy = 0.0
    measured: set[float] = set()
    # A memoryless nonlinearity run at the internal rate folds every harmonic
    # order modulo that rate, including orders above the internal Nyquist.
    max_order = 256
    for order in range(2, max_order + 1):
        internal_alias = fold(tone * order, internal)
        if internal_alias <= 1.0:
            continue
        alias = fold(internal_alias, rate)
        if alias <= 0.0 or alias >= CAP:
            continue
        key = round(alias, 6)
        if key in measured or any(abs(alias - candidate) < 1.0 for candidate in in_band):
            continue
        measured.add(key)
        magnitude = tone_magnitude(signal, rate, alias)
        energy += magnitude * magnitude
    return energy


def residual_db(signal: np.ndarray, rate: int, tone: float) -> tuple[float, float, list[dict]]:
    """Broadband non-harmonic residual, full band and <=20 kHz, in dB re H1."""
    size = signal.size
    spectrum = np.fft.rfft(signal)
    bin_hz = rate / size
    fundamental_bin = int(round(tone / bin_hz))
    fundamental = abs(spectrum[fundamental_bin]) * 2.0 / size

    clean = spectrum.copy()
    order = 1
    while tone * order < rate * 0.5:
        index = int(round(tone * order / bin_hz))
        clean[max(0, index - 2) : index + 3] = 0.0
        order += 1
    clean[0:3] = 0.0

    full = 20.0 * math.log10(max(float(np.sqrt(np.sum(np.abs(clean) ** 2))) / (size * max(fundamental, 1e-12)) * math.sqrt(2.0), 1e-12))

    audible = clean.copy()
    audible[int(math.ceil(CAP / bin_hz)) :] = 0.0
    audible_residual = np.fft.irfft(audible, n=size)
    trim = min(2048, size // 8)
    core = audible_residual[trim : size - trim]
    audible_db = 20.0 * math.log10(
        max(float(np.sqrt(np.mean(core**2))) / max(fundamental / math.sqrt(2.0), 1e-12), 1e-12)
    )

    peaks = []
    magnitudes = np.abs(audible)
    for index in np.argsort(magnitudes)[::-1][:40]:
        frequency = index * bin_hz
        if not (20.0 < frequency < CAP):
            continue
        level = 20.0 * math.log10(max(2.0 * magnitudes[index] / size / max(fundamental, 1e-12), 1e-12))
        if peaks and any(abs(frequency - entry["hz"]) < 40.0 for entry in peaks):
            continue
        peaks.append({"hz": round(float(frequency), 1), "dbc": round(float(level), 1)})
        if len(peaks) == 5:
            break
    return full, audible_db, peaks


def main() -> None:
    renderer = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else RENDERER
    out_path = pathlib.Path(sys.argv[2]) if len(sys.argv) > 2 else OUT
    rates = [int(r) for r in sys.argv[3].split(",")] if len(sys.argv) > 3 else RATES
    WORK.mkdir(parents=True, exist_ok=True)
    rows = []
    for rate in rates:
        for freq in FREQS:
            settle, body = window(rate, freq)
            for case, yin, yang in CASES:
                for quality in (0, 1, 2):
                    out = WORK / f"{rate}-{int(freq)}-{case}-q{quality}.wav"
                    _render(
                        renderer,
                        out,
                        "sine",
                        sample_rate=rate,
                        duration_samples=settle + body,
                        frequency_hz=freq,
                        amplitude=1.0,
                        yin=yin,
                        yang=yang,
                        quality=quality,
                    )
                    measured_rate, signal = _read_mono(out)
                    section = np.asarray(signal[settle : settle + body], dtype=np.float64)
                    fundamental = tone_magnitude(section, measured_rate, freq)
                    internal = int(measured_rate * (1 << active_stages(quality, rate)))
                    a32 = alias_energy(section, measured_rate, freq, range(2, 33))
                    a128 = alias_energy(section, measured_rate, freq, range(2, 257))
                    amodel = alias_energy_model(section, measured_rate, freq, internal)
                    full, audible, peaks = residual_db(section, measured_rate, freq)
                    row = {
                        "rate": rate,
                        "freq": freq,
                        "case": case,
                        "q": quality,
                        "stages": active_stages(quality, rate),
                        "internal": internal,
                        "settle": settle,
                        "body": body,
                        "fundamental_dbfs": round(20.0 * math.log10(max(fundamental / math.sqrt(2.0), 1e-12)), 2),
                        "h32": round(20.0 * math.log10(max(math.sqrt(a32) / max(fundamental, 1e-12), 1e-12)), 2),
                        "h128": round(20.0 * math.log10(max(math.sqrt(a128) / max(fundamental, 1e-12), 1e-12)), 2),
                        "model": round(20.0 * math.log10(max(math.sqrt(amodel) / max(fundamental, 1e-12), 1e-12)), 2),
                        "residual20k": round(audible, 2),
                        "residual_full": round(full, 2),
                        "peaks": peaks,
                        "peak": round(float(np.max(np.abs(section))), 4),
                    }
                    rows.append(row)
                    print(
                        f"{rate:6d} {int(freq):5d} {case:4s} q{quality} os={1 << row['stages']:>2d}x  "
                        f"h32={row['h32']:7.2f} h128={row['h128']:7.2f} model={row['model']:7.2f} "
                        f"res20k={row['residual20k']:7.2f} full={row['residual_full']:7.2f}",
                        flush=True,
                    )
                    out.unlink()
    out_path.write_text(json.dumps(rows, indent=1))
    print(f"wrote {out_path} ({len(rows)} rows)")


if __name__ == "__main__":
    main()
