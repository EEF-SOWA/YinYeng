#!/usr/bin/env python3
"""T7 Auto Gain measurement: the 60 Hz numeric contract plus broadband diagnostics.

The formal T7 gate is the 60 Hz sustain contract.  The 1 kHz, pink-noise,
program-fixture and level-step cases are diagnostics: they expose how the
level matcher behaves on material that stimulates it more strongly, but they
do not replace the listening or real-program gates.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import random
import statistics
import subprocess
import sys


ROOT = Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng")
OUT = Path("/tmp/yinyeng-t7-autogain-20261024/v2")
RENDERER = Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
EXPECTED_SHA = "9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d"
SR = 48_000
BLOCK = 512
QUALITY = 2
MACROS = {"yin": 0.7, "yang": 0.9, "mix": 1.0, "inputDb": 0.0, "outputDb": 0.0}
THRESHOLD_DB = 0.3
PRIMARY_WINDOW = 0.100
SENSITIVITY_WINDOW = 0.050
RESOLUTION_WINDOW = 0.010
ANALYSIS_START = 2.0
ANALYSIS_SECONDS = 10.0

sys.path.insert(0, str(ROOT / "tools" / "audio-quality-gate" / "src"))
from aqg.wavfile import read_float32_wav, write_float32_wav  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def finite(values) -> bool:
    return all(math.isfinite(value) for value in values)


def render(name: str, *, input_path: Path | None = None, fixture: str | None = None,
           frequency_hz: float = 0.0, amplitude: float = 1.0,
           auto_gain: bool, expected_channels: int = 1,
           duration_seconds: float = 12.0) -> dict:
    output = OUT / f"{name}.wav"
    if (input_path is None) == (fixture is None):
        raise AssertionError("render needs exactly one of input_path or fixture")
    cmd = [
        str(RENDERER), "--output", str(output), "--sample-rate", str(SR),
        "--block-pattern", str(BLOCK), "--yin", str(MACROS["yin"]),
        "--yang", str(MACROS["yang"]), "--input-db", str(MACROS["inputDb"]),
        "--mix", str(MACROS["mix"]), "--output-db", str(MACROS["outputDb"]),
        "--auto-gain", "true" if auto_gain else "false", "--bypass", "false",
        "--quality", str(QUALITY),
    ]
    if input_path is None:
        cmd += ["--fixture", fixture, "--duration-samples", str(round(duration_seconds * SR)),
                "--frequency-hz", str(frequency_hz), "--amplitude", str(amplitude)]
    else:
        cmd += ["--input", str(input_path)]
    result = subprocess.run(cmd, cwd=ROOT, text=True, capture_output=True, timeout=240)
    if result.returncode != 0:
        raise RuntimeError(f"{name} failed ({result.returncode}): {result.stderr.strip()}")
    wav = read_float32_wav(output)
    if wav.sample_rate != SR or wav.channels != expected_channels:
        raise AssertionError(f"{name}: unexpected WAV layout {(wav.sample_rate, wav.channels)}")
    if input_path is None and wav.frames != round(duration_seconds * SR):
        raise AssertionError(f"{name}: unexpected frame count {wav.frames}")
    if not finite(value for channel in wav.samples for value in channel):
        raise AssertionError(f"{name}: non-finite output sample")
    return {
        "name": name,
        "path": str(output),
        "sha256": sha256(output),
        "command": cmd,
        "channels": wav.samples,
        "frames": wav.frames,
    }


def envelope(samples: tuple[float, ...], start_s: float, duration_s: float,
             window_s: float) -> list[dict]:
    start = round(start_s * SR)
    window = round(window_s * SR)
    count = round(duration_s * SR) // window
    if count * window != round(duration_s * SR):
        raise AssertionError("envelope duration is not an integer number of windows")
    rows = []
    for index in range(count):
        offset = start + index * window
        segment = samples[offset:offset + window]
        power = math.fsum(value * value for value in segment) / window
        rows.append({
            "t": offset / SR,
            "rms": math.sqrt(power),
            "db": 10.0 * math.log10(max(power, 1.0e-30)),
        })
    return rows


def linked_stereo_envelope(channels: tuple[tuple[float, ...], ...], start_s: float,
                           duration_s: float, window_s: float) -> list[dict]:
    if len(channels) != 2:
        raise AssertionError(f"linked stereo envelope needs two channels, got {len(channels)}")
    start = round(start_s * SR)
    window = round(window_s * SR)
    count = round(duration_s * SR) // window
    if count * window != round(duration_s * SR):
        raise AssertionError("linked envelope duration is not an integer number of windows")
    rows = []
    for index in range(count):
        offset = start + index * window
        left = channels[0][offset:offset + window]
        right = channels[1][offset:offset + window]
        power = math.fsum(a * a + b * b for a, b in zip(left, right, strict=True)) / (2 * window)
        rows.append({
            "t": offset / SR,
            "rms": math.sqrt(power),
            "db": 10.0 * math.log10(max(power, 1.0e-30)),
        })
    return rows


def stats(rows: list[dict]) -> dict:
    values = [row["db"] for row in rows]
    if not values:
        raise AssertionError("empty stats")
    median = statistics.median(values)
    return {
        "count": len(values),
        "min_db": min(values),
        "max_db": max(values),
        "range_db": max(values) - min(values),
        "median_db": median,
        "mean_db": statistics.fmean(values),
        "std_db": statistics.pstdev(values),
        "max_abs_deviation_db": max(abs(value - median) for value in values),
    }


def correction(on_rows: list[dict], off_rows: list[dict]) -> tuple[list[dict], dict]:
    if len(on_rows) != len(off_rows):
        raise AssertionError("Auto Gain on/off envelope lengths differ")
    rows = [
        {"t": on["t"], "db": on["db"] - off["db"]}
        for on, off in zip(on_rows, off_rows, strict=True)
    ]
    return rows, stats(rows)


def interval_stats(rows: list[dict], start: float, end: float) -> dict:
    selected = [row for row in rows if start <= row["t"] < end]
    if not selected:
        raise AssertionError(f"empty interval [{start}, {end})")
    return {"start_s": start, "end_s": end, **stats(selected)}


def max_abs_change(rows: list[dict], window_s: float, span_s: float) -> dict:
    offset = round(span_s / window_s)
    if offset <= 0 or offset >= len(rows):
        raise AssertionError("invalid change span")
    changes = [abs(rows[index + offset]["db"] - rows[index]["db"])
               for index in range(len(rows) - offset)]
    index = max(range(len(changes)), key=lambda i: changes[i])
    return {
        "span_s": span_s,
        "max_abs_change_db": changes[index],
        "at_s": rows[index]["t"],
        "to_s": rows[index + offset]["t"],
    }


def band_entry_time(rows: list[dict], target_db: float, start: float, end: float,
                    window: float, tolerance_db: float = THRESHOLD_DB) -> dict | None:
    selected = [row for row in rows if start <= row["t"] < end]
    first = next((row for row in selected if abs(row["db"] - target_db) <= tolerance_db), None)
    if first is None:
        return None
    return {
        "window_start_s": first["t"] - start,
        "window_end_s": first["t"] + window - start,
        "center_offset_db": first["db"] - target_db,
        "tolerance_db": tolerance_db,
    }


def plateau_reach_time(rows: list[dict], target_db: float, start: float, end: float,
                       window: float, tolerance_db: float) -> float | None:
    selected = [row for row in rows if start <= row["t"] < end]
    last_outside = None
    for row in selected:
        if abs(row["db"] - target_db) <= tolerance_db:
            continue
        last_outside = row
    if last_outside is None:
        return 0.0
    return last_outside["t"] + window - start


def write_sine_step(path: Path, frequency_hz: float, total_seconds: float = 12.0,
                    high: float = 0.8, low: float = 0.08) -> dict:
    sample_count = round(total_seconds * SR)
    transition_low = round(4.0 * SR)
    transition_high = round(8.0 * SR)
    samples = []
    for index in range(sample_count):
        amplitude = high if index < transition_low or index >= transition_high else low
        samples.append(amplitude * math.sin(2.0 * math.pi * frequency_hz * index / SR))
    write_float32_wav(path, SR, [samples])
    return {
        "path": str(path),
        "sha256": sha256(path),
        "segments": [[0.0, 4.0, high], [4.0, 8.0, low], [8.0, 12.0, high]],
        "pre_peak": max(abs(value) for value in samples[:transition_low]),
        "low_peak": max(abs(value) for value in samples[transition_low:transition_high]),
        "post_peak": max(abs(value) for value in samples[transition_high:]),
        "frequency_hz": frequency_hz,
    }


def write_vocal_pause_input(path: Path) -> dict:
    total_seconds = 15.0
    sample_count = round(total_seconds * SR)
    samples = []
    for index in range(sample_count):
        time = index / SR
        if time < 4.0 or 5.0 <= time < 9.0 or time >= 10.0:
            amplitude = 1.0 if (time < 4.0 or time >= 10.0) else 0.25
            vibrato = 1.0 + 0.01 * math.sin(2.0 * math.pi * 5.5 * time)
            value = 0.34 * (math.sin(2.0 * math.pi * 196.0 * vibrato * time)
                            + 0.45 * math.sin(2.0 * math.pi * 1180.0 * time))
            samples.append(amplitude * value)
        else:
            samples.append(0.0)
    if max(abs(value) for value in samples) >= 1.0:
        raise AssertionError("vocal pause fixture is not below full scale")
    write_float32_wav(path, SR, [samples])
    return {
        "path": str(path),
        "sha256": sha256(path),
        "duration_s": total_seconds,
        "segments": [[0.0, 4.0, "full"], [4.0, 5.0, "silence"],
                     [5.0, 9.0, "low"], [9.0, 10.0, "silence"],
                     [10.0, 15.0, "full"]],
        "peak": max(abs(value) for value in samples),
    }


def write_pink_noise_input(path: Path, peak_target: float = 0.7) -> dict:
    """Deterministic Paul Kellet pink noise at a fixed peak, not normalized RMS."""
    total_seconds = 12.0
    sample_count = round(total_seconds * SR)
    state = 0x59494E59
    def noise() -> float:
        nonlocal state
        state = (1664525 * state + 1013904223) & 0xFFFFFFFF
        return state / 2147483648.0 - 1.0
    b = [0.0] * 7
    raw = []
    for _ in range(sample_count):
        white = noise()
        b[0] = 0.99886 * b[0] + white * 0.0555179
        b[1] = 0.99332 * b[1] + white * 0.0750759
        b[2] = 0.96900 * b[2] + white * 0.1538520
        b[3] = 0.86650 * b[3] + white * 0.3104856
        b[4] = 0.55000 * b[4] + white * 0.5329522
        b[5] = -0.7616 * b[5] - white * 0.0168980
        value = (b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + white * 0.5362)
        b[6] = white * 0.115926
        raw.append(value)
    gain = peak_target / max(abs(value) for value in raw)
    samples = [value * gain for value in raw]
    write_float32_wav(path, SR, [samples])
    rms = math.sqrt(math.fsum(value * value for value in samples) / len(samples))
    return {
        "path": str(path),
        "sha256": sha256(path),
        "duration_s": total_seconds,
        "peak": max(abs(value) for value in samples),
        "rms_db": 20.0 * math.log10(rms),
    }


def file_case(name: str, input_path: Path) -> tuple[dict, dict]:
    on = render(name + "-ag-on", input_path=input_path, auto_gain=True)
    off = render(name + "-ag-off", input_path=input_path, auto_gain=False)
    return on, off


def sustained_case(name: str, input_path: Path | None, fixture: str | None,
                   frequency_hz: float, amplitude: float) -> dict:
    on = render(name + "-ag-on", input_path=input_path, fixture=fixture,
                frequency_hz=frequency_hz, amplitude=amplitude, auto_gain=True)
    off = render(name + "-ag-off", input_path=input_path, fixture=fixture,
                 frequency_hz=frequency_hz, amplitude=amplitude, auto_gain=False)
    if on["sha256"] == off["sha256"]:
        raise AssertionError(f"{name}: Auto Gain on/off produced identical output")
    primary_on = envelope(on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    primary_off = envelope(off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    sensitive_on = envelope(on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, SENSITIVITY_WINDOW)
    sensitive_off = envelope(off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, SENSITIVITY_WINDOW)
    corr_rows, corr_stats = correction(primary_on, primary_off)
    return {
        "stimulus": {"fixture": fixture, "input": str(input_path) if input_path else None,
                     "frequency_hz": frequency_hz, "amplitude": amplitude},
        "auto_gain_on_wav": on["path"],
        "auto_gain_off_wav": off["path"],
        "auto_gain_on_sha256": on["sha256"],
        "auto_gain_off_sha256": off["sha256"],
        "on": {"primary_100ms": stats(primary_on),
               "sensitivity_50ms": stats(sensitive_on)},
        "off": {"primary_100ms": stats(primary_off),
                "sensitivity_50ms": stats(sensitive_off)},
        "gain_delta_on_minus_off": corr_stats,
        "max_abs_change_500ms": max_abs_change(corr_rows, PRIMARY_WINDOW, 0.5),
        "pass": stats(primary_on)["range_db"] <= THRESHOLD_DB,
        "command_on": on["command"],
        "command_off": off["command"],
    }


def program_case(name: str, input_path: Path, baseline_start: float = 2.0) -> dict:
    on, off = file_case(name, input_path)
    on_rows = envelope(on["channels"][0], baseline_start, 10.0, PRIMARY_WINDOW)
    off_rows = envelope(off["channels"][0], baseline_start, 10.0, PRIMARY_WINDOW)
    corr_rows, corr_stats = correction(on_rows, off_rows)
    if on["sha256"] == off["sha256"]:
        raise AssertionError(f"{name}: Auto Gain on/off produced identical output")
    on_stats = stats(on_rows)
    off_stats = stats(off_rows)
    return {
        "input_wav": str(input_path),
        "auto_gain_on_wav": on["path"],
        "auto_gain_off_wav": off["path"],
        "auto_gain_on_sha256": on["sha256"],
        "auto_gain_off_sha256": off["sha256"],
        "analysis_start_s": baseline_start,
        "on_100ms": on_stats,
        "off_100ms": off_stats,
        "gain_delta_on_minus_off": corr_stats,
        "envelope_excess_range_db": on_stats["range_db"] - off_stats["range_db"],
        "max_abs_change_500ms": max_abs_change(corr_rows, PRIMARY_WINDOW, 0.5),
        "gain_trajectory_within_0p3db": corr_stats["range_db"] <= THRESHOLD_DB,
        "command_on": on["command"],
        "command_off": off["command"],
    }


def step_case(name: str, input_path: Path) -> dict:
    on, off = file_case(name, input_path)
    by_window = {}
    for label, window in (("100ms", 0.100), ("50ms", 0.050), ("10ms", 0.010)):
        on_rows = envelope(on["channels"][0], 0.0, 12.0, window)
        off_rows = envelope(off["channels"][0], 0.0, 12.0, window)
        corr_rows, corr_stats = correction(on_rows, off_rows)
        pre = interval_stats(corr_rows, 2.1, 4.0)
        low = interval_stats(corr_rows, 6.0, 8.0)
        post = interval_stats(corr_rows, 10.0, 12.0)
        down_change = low["median_db"] - pre["median_db"]
        up_change = post["median_db"] - pre["median_db"]
        down_reach = {}
        up_reach = {}
        for fraction in (0.01, 0.001):
            down_reach[f"{fraction * 100:g}pct"] = plateau_reach_time(
                corr_rows, low["median_db"], 4.0, 8.0, window, abs(down_change) * fraction)
            up_reach[f"{fraction * 100:g}pct"] = plateau_reach_time(
                corr_rows, post["median_db"], 8.0, 12.0, window, abs(up_change) * fraction)
        by_window[label] = {
            "window_s": window,
            "gain_delta_before_db": pre,
            "gain_delta_after_down_db": low,
            "gain_delta_after_up_db": post,
            "correction_range_db": corr_stats,
            "down_change_db": down_change,
            "up_change_db": up_change,
            "down_plateau_reach": down_reach,
            "up_plateau_reach": up_reach,
            "max_abs_change_500ms": max_abs_change(corr_rows, window, 0.5),
            "band_entry_0p3db_after_up": band_entry_time(
                corr_rows, post["median_db"], 8.0, 12.0, window, THRESHOLD_DB),
        }
    return {
        "input_wav": str(input_path),
        "auto_gain_on_wav": on["path"],
        "auto_gain_off_wav": off["path"],
        "auto_gain_on_sha256": on["sha256"],
        "auto_gain_off_sha256": off["sha256"],
        "by_window": by_window,
        "command_on": on["command"],
        "command_off": off["command"],
    }


def vocal_pause_case(input_path: Path) -> dict:
    on, off = file_case("vocal-pause", input_path)
    on_rows = envelope(on["channels"][0], 0.0, 15.0, PRIMARY_WINDOW)
    off_rows = envelope(off["channels"][0], 0.0, 15.0, PRIMARY_WINDOW)
    corr_rows, corr_stats = correction(on_rows, off_rows)
    segments = {
        "full_before": (2.0, 3.9),
        "low": (6.2, 8.9),
        "full_after": (11.2, 14.9),
    }
    segment_stats = {}
    for label, (start, end) in segments.items():
        segment_stats[label] = {
            "correction": interval_stats(corr_rows, start, end),
            "on": interval_stats(on_rows, start, end),
            "off": interval_stats(off_rows, start, end),
            "max_abs_change_500ms": max_abs_change(
                [row for row in corr_rows if start <= row["t"] < end], PRIMARY_WINDOW, 0.5),
        }
    before = segment_stats["full_before"]["correction"]["median_db"]
    low = segment_stats["low"]["correction"]["median_db"]
    after = segment_stats["full_after"]["correction"]["median_db"]
    return {
        "input_wav": str(input_path),
        "auto_gain_on_wav": on["path"],
        "auto_gain_off_wav": off["path"],
        "auto_gain_on_sha256": on["sha256"],
        "auto_gain_off_sha256": off["sha256"],
        "segments": segment_stats,
        "gain_delta_on_minus_off": corr_stats,
        "full_to_low_change_db": low - before,
        "full_to_resumed_change_db": after - before,
        "resume_within_0p3db": abs(after - before) <= THRESHOLD_DB,
        "max_abs_change_500ms": max_abs_change(corr_rows, PRIMARY_WINDOW, 0.5),
        "command_on": on["command"],
        "command_off": off["command"],
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    renderer_sha = sha256(RENDERER)
    if renderer_sha != EXPECTED_SHA:
        raise SystemExit(f"renderer SHA mismatch: {renderer_sha}")

    step60 = write_sine_step(OUT / "step-60hz-minus20db.wav", 60.0)
    step1k = write_sine_step(OUT / "step-1khz-minus20db.wav", 1000.0)
    vocal_pause_input = write_vocal_pause_input(OUT / "vocal-pause-input.wav")
    pink_input = write_pink_noise_input(OUT / "pink-noise-input.wav")

    dual_input_path = OUT / "dual-mono-hot.wav"
    mono = [0.8 * math.sin(2.0 * math.pi * 60.0 * i / SR) for i in range(round(12.0 * SR))]
    write_float32_wav(dual_input_path, SR, [mono, list(mono)])
    dual_input = {"path": str(dual_input_path), "sha256": sha256(dual_input_path),
                  "channels": 2, "frames": len(mono), "peak": 0.8,
                  "left_right_max_abs_diff": 0.0}

    t7_hot = sustained_case("t7-hot", None, "sine", 60.0, 0.8)
    t7_mid = sustained_case("t7-mid", None, "sine", 60.0, 0.3)
    t7_step = step_case("t7-step", OUT / "step-60hz-minus20db.wav")

    dual_on = render("t7-dual-ag-on", input_path=dual_input_path, auto_gain=True,
                     expected_channels=2)
    dual_off = render("t7-dual-ag-off", input_path=dual_input_path, auto_gain=False,
                      expected_channels=2)
    if dual_on["sha256"] == dual_off["sha256"]:
        raise AssertionError("dual-mono: Auto Gain on/off produced identical output")
    dual_on_channels = [envelope(channel, ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
                        for channel in dual_on["channels"]]
    dual_off_channels = [envelope(channel, ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
                         for channel in dual_off["channels"]]
    dual_on_linked = linked_stereo_envelope(dual_on["channels"], ANALYSIS_START,
                                            ANALYSIS_SECONDS, PRIMARY_WINDOW)
    dual_off_linked = linked_stereo_envelope(dual_off["channels"], ANALYSIS_START,
                                             ANALYSIS_SECONDS, PRIMARY_WINDOW)
    dual_gain = {}
    for label, on_rows, off_rows in (
        ("left", dual_on_channels[0], dual_off_channels[0]),
        ("right", dual_on_channels[1], dual_off_channels[1]),
        ("linked", dual_on_linked, dual_off_linked),
    ):
        _, dual_gain[label] = correction(on_rows, off_rows)
    dual = {
        "input_wav": dual_input,
        "auto_gain_on_wav": dual_on["path"],
        "auto_gain_off_wav": dual_off["path"],
        "auto_gain_on_sha256": dual_on["sha256"],
        "auto_gain_off_sha256": dual_off["sha256"],
        "on": {"left_100ms": stats(dual_on_channels[0]),
               "right_100ms": stats(dual_on_channels[1]),
               "linked_100ms": stats(dual_on_linked)},
        "off": {"left_100ms": stats(dual_off_channels[0]),
                "right_100ms": stats(dual_off_channels[1]),
                "linked_100ms": stats(dual_off_linked)},
        "gain_delta_on_minus_off": dual_gain,
        "pass": max(value["range_db"] for value in dual_gain.values()) <= THRESHOLD_DB,
        "command_on": dual_on["command"],
        "command_off": dual_off["command"],
    }

    one_k_hot = sustained_case("one-k-hot", None, "sine", 1000.0, 0.8)
    one_k_mid = sustained_case("one-k-mid", None, "sine", 1000.0, 0.3)
    one_k_step = step_case("one-k-step", OUT / "step-1khz-minus20db.wav")
    pink = program_case("pink", OUT / "pink-noise-input.wav")
    pink["input"] = pink_input
    # The renderer's synthetic vocal fixture is used for a static comparison.
    vocal_on = render("vocal-static-ag-on", fixture="vocal", amplitude=1.0,
                      auto_gain=True)
    vocal_off = render("vocal-static-ag-off", fixture="vocal", amplitude=1.0,
                       auto_gain=False)
    vocal_on_rows = envelope(vocal_on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    vocal_off_rows = envelope(vocal_off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    _, vocal_corr = correction(vocal_on_rows, vocal_off_rows)
    vocal_corr_rows = [{"t": a["t"], "db": a["db"] - b["db"]}
                       for a, b in zip(vocal_on_rows, vocal_off_rows, strict=True)]
    vocal = {
        "stimulus": "built-in vocal fixture, 12 s continuous",
        "auto_gain_on_wav": vocal_on["path"],
        "auto_gain_off_wav": vocal_off["path"],
        "auto_gain_on_sha256": vocal_on["sha256"],
        "auto_gain_off_sha256": vocal_off["sha256"],
        "on_100ms": stats(vocal_on_rows),
        "off_100ms": stats(vocal_off_rows),
        "gain_delta_on_minus_off": vocal_corr,
        "envelope_excess_range_db": stats(vocal_on_rows)["range_db"] - stats(vocal_off_rows)["range_db"],
        "max_abs_change_500ms": max_abs_change(vocal_corr_rows, PRIMARY_WINDOW, 0.5),
        "gain_trajectory_within_0p3db": vocal_corr["range_db"] <= THRESHOLD_DB,
        "command_on": vocal_on["command"],
        "command_off": vocal_off["command"],
    }
    vocal_pause = vocal_pause_case(OUT / "vocal-pause-input.wav")

    drum_on = render("drumbus-ag-on", fixture="drumbus", amplitude=1.0, auto_gain=True)
    drum_off = render("drumbus-ag-off", fixture="drumbus", amplitude=1.0, auto_gain=False)
    drum_on_rows = envelope(drum_on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    drum_off_rows = envelope(drum_off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
    _, drum_corr = correction(drum_on_rows, drum_off_rows)
    drum_corr_rows = [{"t": a["t"], "db": a["db"] - b["db"]}
                      for a, b in zip(drum_on_rows, drum_off_rows, strict=True)]
    drum = {
        "stimulus": "built-in drumbus fixture, 12 s, 4 Hz hit pattern",
        "auto_gain_on_wav": drum_on["path"],
        "auto_gain_off_wav": drum_off["path"],
        "auto_gain_on_sha256": drum_on["sha256"],
        "auto_gain_off_sha256": drum_off["sha256"],
        "on_100ms": stats(drum_on_rows),
        "off_100ms": stats(drum_off_rows),
        "gain_delta_on_minus_off": drum_corr,
        "envelope_excess_range_db": stats(drum_on_rows)["range_db"] - stats(drum_off_rows)["range_db"],
        "max_abs_change_500ms": max_abs_change(drum_corr_rows, PRIMARY_WINDOW, 0.5),
        "gain_trajectory_within_0p3db": drum_corr["range_db"] <= THRESHOLD_DB,
        "command_on": drum_on["command"],
        "command_off": drum_off["command"],
    }

    payload = {
        "schema": "yinyeng.t7-auto-gain/v2",
        "renderer": str(RENDERER),
        "renderer_sha256": renderer_sha,
        "renderer_build": {"cmake_build_type": "Release", "generator": "Unix Makefiles",
                           "YINYENG_BUILD_PLUGIN": "ON"},
        "repository_head": subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, check=True, text=True,
            capture_output=True).stdout.strip(),
        "repository_status_sha256": hashlib.sha256(subprocess.run(
            ["git", "status", "--porcelain"], cwd=ROOT, check=True, text=True,
            capture_output=True).stdout.encode()).hexdigest(),
        "sample_rate": SR,
        "block_size": BLOCK,
        "quality": QUALITY,
        "quality_label": "High",
        "macros": MACROS,
        "protocol": {
            "analysis_start_s": ANALYSIS_START,
            "analysis_duration_s": ANALYSIS_SECONDS,
            "primary_window_s": PRIMARY_WINDOW,
            "sensitivity_window_s": SENSITIVITY_WINDOW,
            "resolution_window_s": RESOLUTION_WINDOW,
            "window_type": "non-overlapping rectangular RMS",
            "metric": "dB envelope; T7 is max minus min over 100 windows",
            "threshold_db": THRESHOLD_DB,
        },
        "t7_60hz": {
            "definition": "60 Hz sustain, Auto Gain on, 100 ms RMS envelope over 2-12 s, range <= 0.3 dB",
            "hot": t7_hot,
            "mid": t7_mid,
            "dual_mono": dual,
            "step_response": t7_step,
            "pass": t7_hot["pass"] and t7_mid["pass"] and dual["pass"],
        },
        "diagnostics": {
            "sustained_1khz": {"note": "same numeric band as T7, not the formal 60 Hz gate",
                                "hot": one_k_hot, "mid": one_k_mid},
            "pink_noise": pink,
            "vocal_static": vocal,
            "vocal_pause": vocal_pause,
            "drumbus": drum,
            "level_step_1khz": one_k_step,
        },
        "verdict": {
            "t7_60hz": "PASS" if (t7_hot["pass"] and t7_mid["pass"] and dual["pass"]) else "FAIL",
            "g6": "PARTIAL: 60 Hz contract pass; broadband/program/listening gates remain open",
            "not_claimed": [
                "real vocal or music program material",
                "audible pumping or absence of audible pumping",
                "DAW host load",
                "true one-channel host bus",
                "buffer sizes other than 512",
            ],
        },
    }
    (OUT / "t7-auto-gain-v2.json").write_text(
        json.dumps(payload, indent=2, allow_nan=False) + "\n")

    def fmt(value: float, digits: int = 6) -> str:
        return f"{value:.{digits}f}"

    lines = [
        "# T7 Auto Gain measurement (v2)",
        "",
        f"- Renderer: `{RENDERER}`",
        f"- SHA256: `{renderer_sha}`",
        f"- Product path: High (quality 2), {SR} Hz, {BLOCK}-sample blocks",
        f"- Macros: YIN {MACROS['yin']}, YANG {MACROS['yang']}, Mix {MACROS['mix']}",
        f"- Formal T7: 60 Hz sustain, 100 ms RMS, t=2-12 s, threshold {THRESHOLD_DB} dB",
        "",
        "## Formal T7 60 Hz contract",
        "",
        "| Input | AG | Range dB | Max deviation dB | Result |",
        "|---|---:|---:|---:|---|",
    ]
    for label, case in (("hot (0.8)", t7_hot), ("mid (0.3)", t7_mid)):
        for state in ("on", "off"):
            value = case[state]["primary_100ms"]
            result = ("PASS" if case["pass"] else "FAIL") if state == "on" else "reference"
            lines.append(f"| {label} | {state} | {value['range_db']:.3e} | "
                         f"{value['max_abs_deviation_db']:.3e} | {result} |")
    lines += ["", f"Dual-mono two-channel bus: {'PASS' if dual['pass'] else 'FAIL'}.", ""]
    lines += [
        "## Extended diagnostics (not a T7 pass claim)",
        "",
        "| Stimulus | Correction median dB | Correction range dB | Max 500 ms change dB | Envelope excess dB | Note |",
        "|---|---:|---:|---:|---:|---|",
    ]
    diagnostics = [
        ("1 kHz 0.8", one_k_hot["gain_delta_on_minus_off"],
         one_k_hot["max_abs_change_500ms"], None, "sustained midrange"),
        ("1 kHz 0.3", one_k_mid["gain_delta_on_minus_off"],
         one_k_mid["max_abs_change_500ms"], None, "sustained midrange"),
        ("pink noise", pink["gain_delta_on_minus_off"],
         pink["max_abs_change_500ms"], pink["envelope_excess_range_db"], "broadband"),
        ("vocal static", vocal["gain_delta_on_minus_off"],
         vocal["max_abs_change_500ms"], vocal["envelope_excess_range_db"], "slow thermal drift included"),
        ("vocal phrase/pause", vocal_pause["gain_delta_on_minus_off"],
         vocal_pause["max_abs_change_500ms"], None, "resume change " + fmt(vocal_pause["full_to_resumed_change_db"]) + " dB"),
        ("drum bus", drum["gain_delta_on_minus_off"],
         drum["max_abs_change_500ms"], drum["envelope_excess_range_db"], "gain trajectory, not output envelope"),
    ]
    for label, corr, change, excess, note in diagnostics:
        lines.append(
            f"| {label} | {corr['median_db']:+.6f} | {corr['range_db']:.6f} | "
            f"{change['max_abs_change_db']:.6f} | "
            f"{excess:+.6f} | {note} |" if excess is not None else
            f"| {label} | {corr['median_db']:+.6f} | {corr['range_db']:.6f} | "
            f"{change['max_abs_change_db']:.6f} | n/a | {note} |")
    step1 = one_k_step["by_window"]["100ms"]
    lines += [
        "",
        "## 1 kHz level-step diagnostic",
        "",
        f"- Down-step correction change: {fmt(step1['down_change_db'])} dB.",
        f"- Up-step correction change: {fmt(step1['up_change_db'])} dB.",
        f"- Max 500 ms correction change: {fmt(step1['max_abs_change_500ms']['max_abs_change_db'])} dB.",
        f"- Up-step 1% plateau: {step1['up_plateau_reach']['1pct']:.3f} s; "
        f"0.1% plateau: {step1['up_plateau_reach']['0.1pct']:.3f} s.",
        "",
        "## Limits",
        "",
        "The PASS is the formal 60 Hz numeric contract only. The extended cases are "
        "deterministic synthetic probes; they do not establish immunity on real vocal, "
        "music, or drum program material, nor do they replace a blind listening test. "
        "The dual-mono case is a two-channel bus with identical channels; a true "
        "one-channel host bus, DAW CPU, other buffer sizes, and host compatibility "
        "remain separate gates. Slow correction drift on the vocal fixture includes "
        "the intentional 7.3 s / 19.1 s thermal operating-point wander; it is reported "
        "as a trajectory, not as AGC pumping by itself.",
    ]
    (OUT / "analysis-v2.md").write_text("\n".join(lines) + "\n")

    print(json.dumps({
        "schema": payload["schema"],
        "t7_pass": payload["t7_60hz"]["pass"],
        "t7_hot_range": t7_hot["on"]["primary_100ms"]["range_db"],
        "t7_mid_range": t7_mid["on"]["primary_100ms"]["range_db"],
        "one_k_hot_range": one_k_hot["on"]["primary_100ms"]["range_db"],
        "one_k_mid_range": one_k_mid["on"]["primary_100ms"]["range_db"],
        "pink_correction_range": pink["gain_delta_on_minus_off"]["range_db"],
        "vocal_correction_range": vocal["gain_delta_on_minus_off"]["range_db"],
        "vocal_pause_resume_change": vocal_pause["full_to_resumed_change_db"],
        "drum_correction_range": drum["gain_delta_on_minus_off"]["range_db"],
        "one_k_step_up_change": step1["up_change_db"],
        "one_k_step_max_500ms_change": step1["max_abs_change_500ms"]["max_abs_change_db"],
    }, indent=2))


if __name__ == "__main__":
    main()
