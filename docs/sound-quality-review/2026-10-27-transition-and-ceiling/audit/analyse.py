#!/usr/bin/env python3
"""Turn the listening-gate renders into the two evidence tables.

Input:  audio/base-<scenario>.wav  (reference build)
        audio/new-<scenario>.wav   (candidate build)
Output: evidence/null-test.csv, evidence/transition.csv

Both tables are plain measurements; no thresholds are asserted here. The
REPORT states which numbers pass which bar, so the raw data stays quotable on
its own.
"""
from __future__ import annotations

import csv
import math
import struct
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
AUDIO = ROOT / "audio"
EVIDENCE = ROOT / "evidence"

SCENARIOS = (
    "dry-unity",
    "dry-unity-normal",
    "colour-control",
    "colour-hot",
    "switch-up",
    "switch-down",
    "switch-dry",
    "ref-dry",
    "ref-high",
)


def read_wav(path: Path) -> tuple[list[list[float]], int]:
    """32-bit float WAV reader. The stdlib wave module rejects format tag 3."""
    raw = path.read_bytes()
    if raw[:4] != b"RIFF" or raw[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")
    position = 12
    channels = rate = None
    payload = None
    while position + 8 <= len(raw):
        chunk = raw[position:position + 4]
        size = struct.unpack_from("<I", raw, position + 4)[0]
        body = raw[position + 8:position + 8 + size]
        if chunk == b"fmt ":
            channels = struct.unpack_from("<H", body, 2)[0]
            rate = struct.unpack_from("<I", body, 4)[0]
            if struct.unpack_from("<H", body, 0)[0] != 3:
                raise ValueError(f"{path}: expected IEEE float samples")
        elif chunk == b"data":
            count = size - (size % 4)
            flat = struct.unpack_from(f"<{count // 4}f", body, 0)
            payload = [list(flat[i::channels]) for i in range(channels)]
        position += 8 + size + (size % 2)
    if payload is None or rate is None:
        raise ValueError(f"{path}: missing fmt or data chunk")
    return payload, rate


def rms(samples: list[float]) -> float:
    return math.sqrt(sum(value * value for value in samples) / max(1, len(samples)))


def dbfs(level: float) -> float:
    return 20.0 * math.log10(max(level, 1e-12))


def peak(samples: list[float]) -> float:
    return max((abs(value) for value in samples), default=0.0)


def window_level(samples: list[float], start: int, stop: int) -> float:
    start = max(0, start)
    stop = min(len(samples), stop)
    return rms(samples[start:stop]) if stop > start else 0.0


def null_test() -> None:
    EVIDENCE.mkdir(exist_ok=True)
    rows = []
    for scenario in SCENARIOS:
        base, rate = read_wav(AUDIO / f"base-{scenario}.wav")
        new, rate_new = read_wav(AUDIO / f"new-{scenario}.wav")
        if rate != rate_new:
            raise ValueError(f"{scenario}: sample rate mismatch")
        length = min(len(base[0]), len(new[0]))
        difference = [new[0][i] - base[0][i] for i in range(length)]
        base_rms, new_rms = rms(base[0][:length]), rms(new[0][:length])
        rows.append({
            "scenario": scenario,
            "base_peak_dbfs": f"{dbfs(peak(base[0][:length])):.3f}",
            "new_peak_dbfs": f"{dbfs(peak(new[0][:length])):.3f}",
            "peak_delta_db": f"{dbfs(peak(new[0][:length])) - dbfs(peak(base[0][:length])):+.3f}",
            "base_rms_dbfs": f"{dbfs(base_rms):.3f}",
            "new_rms_dbfs": f"{dbfs(new_rms):.3f}",
            "rms_delta_db": f"{dbfs(new_rms) - dbfs(base_rms):+.4f}",
            "null_peak_dbfs": f"{dbfs(peak(difference)):.1f}",
            "identical": "yes" if peak(difference) == 0.0 else "no",
        })
    with (EVIDENCE / "null-test.csv").open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    for row in rows:
        print(f"{row['scenario']:18s} peak {row['peak_delta_db']:>7s} dB  "
              f"rms {row['rms_delta_db']:>8s} dB  null {row['null_peak_dbfs']:>7s} dBFS  "
              f"{row['identical']}")


def _profile(values: list[float], rate: int, switch_at: int, span_ms: float, hop_ms: float,
             lo_ms: int, hi_ms: int) -> list[tuple[float, float]]:
    """Sliding RMS of `values`, keyed by milliseconds from the switch."""
    span = int(rate * span_ms / 1000.0)
    hop = int(rate * hop_ms / 1000.0)
    out = []
    for index in range(switch_at + int(lo_ms * rate / 1000.0),
                       min(len(values) - span, switch_at + int(hi_ms * rate / 1000.0)), hop):
        out.append(((index - switch_at) / rate * 1000.0, rms(values[index:index + span])))
    return out


def transitions() -> None:
    """Two independent views of a tier switch, both beat-immune.

    `trajectory_*` is the level error of the switched render against its own
    no-switch control, paired per 5 ms window. Comparing each window against
    the same instant of the same programme cancels the percussive pattern,
    which a fixed 250 ms pre/post comparison does not: on this material a
    250 ms window moves by more than a dB purely with beat phase, so that
    metric cannot separate a switch artifact from the programme.

    `artifact_*` is the absolute difference signal for the macro-on switch,
    where the two tiers genuinely sound different and no level ratio is the
    right expectation; it reports the transient the ear hears at the switch.
    """
    rows = []
    for build in ("base", "new"):
        for switched_name, control_name in (("switch-dry", "ref-dry"),
                                            ("switch-up", "ref-high-macro")):
            switched, rate = read_wav(AUDIO / f"{build}-{switched_name}.wav")
            control, _ = read_wav(AUDIO / f"{build}-{control_name}.wav")
            length = min(len(switched[0]), len(control[0]))
            mono_switch = switched[0][:length]
            mono_control = control[0][:length]
            switch_at = length // 2
            programme = rms(mono_control)

            level = _profile(mono_switch, rate, switch_at, 5.0, 2.0, -5.0, 400.0)
            reference = dict(_profile(mono_control, rate, switch_at, 5.0, 2.0, -5.0, 400.0))
            error = []
            for offset, value in level:
                base_value = reference.get(offset)
                if base_value and value > 0.0:
                    error.append((offset, 20.0 * math.log10(value / base_value)))
            worst = max(error, key=lambda item: abs(item[1])) if error else (0.0, 0.0)
            wide = [offset for offset, value in error if abs(value) > 1.0]

            artifact = _profile([mono_switch[i] - mono_control[i] for i in range(length)],
                                rate, switch_at, 1.0, 1.0, -5.0, 150.0)
            relative = [(offset, 20.0 * math.log10(max(value, 1e-12) / programme)) for offset, value in artifact]
            peak = max(relative, key=lambda item: item[1]) if relative else (0.0, -200.0)
            loud = [offset for offset, value in relative if value > -20.0]

            rows.append({
                "build": build,
                "trial": f"{switched_name}_vs_{control_name}",
                "trajectory_peak_db": f"{worst[1]:+.2f}",
                "trajectory_peak_at_ms": f"{worst[0]:+.0f}",
                "trajectory_over_1db_ms": f"{max(wide) - min(wide) + 2.0:.0f}" if wide else "0",
                "artifact_peak_db_rel_programme": f"{peak[1]:+.1f}",
                "artifact_peak_at_ms": f"{peak[0]:+.0f}",
                "artifact_over_minus20_db_ms": f"{max(loud) - min(loud) + 1.0:.0f}" if loud else "0",
            })
    with (EVIDENCE / "transition.csv").open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)
    for row in rows:
        print(f"{row['build']:4s} {row['trial']:22s} trajectory {row['trajectory_peak_db']:>6s} dB "
              f"@ {row['trajectory_peak_at_ms']:>4s} ms (>1 dB for {row['trajectory_over_1db_ms']:>3s} ms)   "
              f"artifact {row['artifact_peak_db_rel_programme']:>6s} dB @ {row['artifact_peak_at_ms']:>4s} ms")


if __name__ == "__main__":
    null_test()
    print()
    transitions()
