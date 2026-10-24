#!/usr/bin/env python3
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import statistics
import subprocess
import sys


ROOT = Path("/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng")
OUT = Path("/tmp/yinyeng-t7-autogain-20261024")
RENDERER = Path("/tmp/yinyeng-16x-build/YinYengQualityRender")
EXPECTED_SHA = "9835f70a0fb2d69780905e33677efac2909b298df14ff4d5cfb54064698e371d"
SR = 48_000
BLOCK = 512
QUALITY = 2
MACROS = {"yin": 0.7, "yang": 0.9, "mix": 1.0, "inputDb": 0.0, "outputDb": 0.0}
TOTAL_SECONDS = 12.0
ANALYSIS_START = 2.0
ANALYSIS_SECONDS = 10.0
PRIMARY_WINDOW = 0.100
SENSITIVITY_WINDOW = 0.050
RESOLUTION_WINDOW = 0.010
THRESHOLD_DB = 0.3
STEP_WINDOWS = {"100ms": PRIMARY_WINDOW, "50ms": SENSITIVITY_WINDOW, "10ms": RESOLUTION_WINDOW}
STEP_PLATEAU_FRACTIONS = (0.01, 0.001)
DUAL_MONO_AMPLITUDE = 0.8

sys.path.insert(0, str(ROOT / "tools" / "audio-quality-gate" / "src"))
from aqg.wavfile import read_float32_wav, write_float32_wav  # noqa: E402


def sha256(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def command(input_path: Path | None, output: Path, amplitude: float, auto_gain: bool) -> list[str]:
    args = [
        str(RENDERER),
        "--output", str(output),
        "--sample-rate", str(SR),
        "--duration-samples", str(round(TOTAL_SECONDS * SR)),
        "--block-pattern", str(BLOCK),
        "--frequency-hz", "60",
        "--amplitude", str(amplitude),
        "--yin", str(MACROS["yin"]),
        "--yang", str(MACROS["yang"]),
        "--input-db", str(MACROS["inputDb"]),
        "--mix", str(MACROS["mix"]),
        "--output-db", str(MACROS["outputDb"]),
        "--auto-gain", "true" if auto_gain else "false",
        "--bypass", "false",
        "--quality", str(QUALITY),
    ]
    if input_path is None:
        args.extend(["--fixture", "sine"])
    else:
        args.extend(["--input", str(input_path)])
    return args


def render(name: str, input_path: Path | None, amplitude: float, auto_gain: bool,
           expected_channels: int = 1) -> dict:
    output = OUT / f"{name}.wav"
    cmd = command(input_path, output, amplitude, auto_gain)
    result = subprocess.run(cmd, cwd=ROOT, text=True, capture_output=True, timeout=180)
    if result.returncode != 0:
        raise RuntimeError(f"{name} failed ({result.returncode}): {result.stderr.strip()}")
    wav = read_float32_wav(output)
    if wav.sample_rate != SR or wav.channels != expected_channels:
        raise AssertionError(f"{name}: unexpected WAV layout {(wav.sample_rate, wav.channels)}")
    if wav.frames != round(TOTAL_SECONDS * SR):
        raise AssertionError(f"{name}: unexpected frame count {wav.frames}")
    if not all(math.isfinite(value) for channel in wav.samples for value in channel):
        raise AssertionError(f"{name}: non-finite output sample")
    return {
        "name": name,
        "path": str(output),
        "sha256": sha256(output),
        "command": cmd,
        "channels": wav.samples,
    }


def envelope(samples: tuple[float, ...], start_s: float, duration_s: float, window_s: float) -> list[dict]:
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
    median = statistics.median(values)
    return {
        "count": len(values),
        "min_db": min(values),
        "max_db": max(values),
        "range_db": max(values) - min(values),
        "median_db": median,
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


def band_entry_time(rows: list[dict], target_db: float, start: float, end: float, window: float,
                    tolerance_db: float = THRESHOLD_DB) -> dict | None:
    selected = [row for row in rows if start <= row["t"] < end]
    first_inside = next(
        (row for row in selected if abs(row["db"] - target_db) <= tolerance_db),
        None,
    )
    if first_inside is None:
        return None
    return {
        "window_start_s": first_inside["t"] - start,
        "window_end_s": first_inside["t"] + window - start,
        "center_offset_db": first_inside["db"] - target_db,
        "tolerance_db": tolerance_db,
    }


def plateau_reach_time(rows: list[dict], target_db: float, start: float, end: float, window: float,
                       tolerance_db: float) -> float | None:
    selected = [row for row in rows if start <= row["t"] < end]
    last_outside = None
    for row in selected:
        if abs(row["db"] - target_db) <= tolerance_db:
            continue
        last_outside = row
    if last_outside is None:
        return 0.0
    return last_outside["t"] + window - start


def write_dual_mono_input(path: Path) -> dict:
    sample_count = round(TOTAL_SECONDS * SR)
    mono = [
        DUAL_MONO_AMPLITUDE * math.sin(2.0 * math.pi * 60.0 * index / SR)
        for index in range(sample_count)
    ]
    write_float32_wav(path, SR, [mono, list(mono)])
    return {
        "path": str(path),
        "sha256": sha256(path),
        "channels": 2,
        "frames": sample_count,
        "peak": max(abs(value) for value in mono),
        "left_right_max_abs_diff": 0.0,
    }


def write_step_input(path: Path) -> dict:
    sample_count = round(TOTAL_SECONDS * SR)
    transition_low = round(4.0 * SR)
    transition_high = round(8.0 * SR)
    samples = []
    for index in range(sample_count):
        amplitude = 0.8 if index < transition_low or index >= transition_high else 0.08
        samples.append(amplitude * math.sin(2.0 * math.pi * 60.0 * index / SR))
    write_float32_wav(path, SR, [samples])
    return {
        "path": str(path),
        "sha256": sha256(path),
        "segments": [[0.0, 4.0, 0.8], [4.0, 8.0, 0.08], [8.0, 12.0, 0.8]],
        "pre_peak": max(abs(value) for value in samples[:transition_low]),
        "low_peak": max(abs(value) for value in samples[transition_low:transition_high]),
        "post_peak": max(abs(value) for value in samples[transition_high:]),
    }


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    renderer_sha = sha256(RENDERER)
    if renderer_sha != EXPECTED_SHA:
        raise SystemExit(f"renderer SHA mismatch: {renderer_sha}")

    step_input = write_step_input(OUT / "step-60hz-minus20db.wav")
    if abs(step_input["pre_peak"] - 0.8) > 1.0e-6 or abs(step_input["low_peak"] - 0.08) > 1.0e-6:
        raise AssertionError(f"step fixture amplitude is wrong: {step_input}")
    dual_input = write_dual_mono_input(OUT / "dual-mono-hot.wav")
    if (dual_input["channels"] != 2 or dual_input["frames"] != round(TOTAL_SECONDS * SR)
            or abs(dual_input["peak"] - DUAL_MONO_AMPLITUDE) > 1.0e-6
            or dual_input["left_right_max_abs_diff"] != 0.0):
        raise AssertionError(f"dual-mono fixture is wrong: {dual_input}")

    rendered = {}
    for label, amplitude in (("hot", 0.8), ("mid", 0.3)):
        for auto_gain in (True, False):
            name = f"{label}-ag-{'on' if auto_gain else 'off'}"
            rendered[name] = render(name, None, amplitude, auto_gain)
    for auto_gain in (True, False):
        name = f"step-ag-{'on' if auto_gain else 'off'}"
        rendered[name] = render(name, OUT / "step-60hz-minus20db.wav", 1.0, auto_gain)
    for auto_gain in (True, False):
        name = f"dual-hot-ag-{'on' if auto_gain else 'off'}"
        rendered[name] = render(name, OUT / "dual-mono-hot.wav", 1.0, auto_gain,
                                expected_channels=2)

    cases = {}
    for label, amplitude in (("hot", 0.8), ("mid", 0.3)):
        on = rendered[f"{label}-ag-on"]
        off = rendered[f"{label}-ag-off"]
        if on["sha256"] == off["sha256"]:
            raise AssertionError(f"{label}: Auto Gain on/off produced identical output")
        primary_on = envelope(on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
        primary_off = envelope(off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
        sensitive_on = envelope(on["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, SENSITIVITY_WINDOW)
        sensitive_off = envelope(off["channels"][0], ANALYSIS_START, ANALYSIS_SECONDS, SENSITIVITY_WINDOW)
        corr_rows, corr_stats = correction(primary_on, primary_off)
        cases[label] = {
            "input_peak": amplitude,
            "auto_gain_on_wav": on["path"],
            "auto_gain_off_wav": off["path"],
            "auto_gain_on_sha256": on["sha256"],
            "auto_gain_off_sha256": off["sha256"],
            "on": {"primary_100ms": stats(primary_on), "sensitivity_50ms": stats(sensitive_on)},
            "off": {"primary_100ms": stats(primary_off), "sensitivity_50ms": stats(sensitive_off)},
            "gain_delta_on_minus_off": corr_stats,
            "pass": stats(primary_on)["range_db"] <= THRESHOLD_DB,
            "command_on": on["command"],
            "command_off": off["command"],
        }
        if len(primary_on) != 100 or len(sensitive_on) != 200:
            raise AssertionError(f"{label}: unexpected envelope frame count")

    dual_on = rendered["dual-hot-ag-on"]
    dual_off = rendered["dual-hot-ag-off"]
    if dual_on["sha256"] == dual_off["sha256"]:
        raise AssertionError("dual-mono: Auto Gain on/off produced identical output")
    dual_on_by_channel = [
        envelope(channel, ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
        for channel in dual_on["channels"]
    ]
    dual_off_by_channel = [
        envelope(channel, ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW)
        for channel in dual_off["channels"]
    ]
    dual_on_linked = linked_stereo_envelope(
        dual_on["channels"], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW
    )
    dual_off_linked = linked_stereo_envelope(
        dual_off["channels"], ANALYSIS_START, ANALYSIS_SECONDS, PRIMARY_WINDOW
    )
    dual_gain = {}
    for channel_label, on_rows, off_rows in (
        ("left", dual_on_by_channel[0], dual_off_by_channel[0]),
        ("right", dual_on_by_channel[1], dual_off_by_channel[1]),
        ("linked", dual_on_linked, dual_off_linked),
    ):
        dilution_rows, dilution_stats = correction(on_rows, off_rows)
        if len(dilution_rows) != 100:
            raise AssertionError(f"dual-mono {channel_label}: unexpected envelope frame count")
        dual_gain[channel_label] = dilution_stats
    dual = {
        "input_wav": dual_input,
        "auto_gain_on_wav": dual_on["path"],
        "auto_gain_off_wav": dual_off["path"],
        "auto_gain_on_sha256": dual_on["sha256"],
        "auto_gain_off_sha256": dual_off["sha256"],
        "on": {
            "left_100ms": stats(dual_on_by_channel[0]),
            "right_100ms": stats(dual_on_by_channel[1]),
            "linked_100ms": stats(dual_on_linked),
        },
        "off": {
            "left_100ms": stats(dual_off_by_channel[0]),
            "right_100ms": stats(dual_off_by_channel[1]),
            "linked_100ms": stats(dual_off_linked),
        },
        "gain_delta_on_minus_off": dual_gain,
        "pass": max(value["range_db"] for value in dual_gain.values()) <= THRESHOLD_DB,
        "command_on": dual_on["command"],
        "command_off": dual_off["command"],
    }

    step_on = rendered["step-ag-on"]
    step_off = rendered["step-ag-off"]
    step_on_env = envelope(step_on["channels"][0], 0.0, TOTAL_SECONDS, PRIMARY_WINDOW)
    step_off_env = envelope(step_off["channels"][0], 0.0, TOTAL_SECONDS, PRIMARY_WINDOW)
    gain_rows, gain_stats = correction(step_on_env, step_off_env)
    pre = interval_stats(gain_rows, 2.1, 4.0)
    low = interval_stats(gain_rows, 6.0, 8.0)
    post = interval_stats(gain_rows, 10.0, 12.0)

    step_windows = {}
    for window_label, window in STEP_WINDOWS.items():
        on_rows = envelope(step_on["channels"][0], 0.0, TOTAL_SECONDS, window)
        off_rows = envelope(step_off["channels"][0], 0.0, TOTAL_SECONDS, window)
        rows, rows_stats = correction(on_rows, off_rows)
        window_pre = interval_stats(rows, 2.1, 4.0)
        window_low = interval_stats(rows, 6.0, 8.0)
        window_post = interval_stats(rows, 10.0, 12.0)
        up_change = window_post["median_db"] - window_pre["median_db"]
        band_entry = band_entry_time(
            rows, window_post["median_db"], 8.0, 12.0, window, THRESHOLD_DB
        )
        if band_entry is None:
            raise AssertionError(f"step {window_label}: did not enter the 0.3 dB band")
        plateau = {}
        for fraction in STEP_PLATEAU_FRACTIONS:
            tolerance = abs(up_change) * fraction
            reach = plateau_reach_time(
                rows, window_post["median_db"], 8.0, 12.0, window, tolerance
            )
            if reach is None:
                raise AssertionError(f"step {window_label}: no plateau reach for {fraction:g}")
            plateau[f"{fraction * 100:g}pct"] = {
                "fraction": fraction,
                "tolerance_db": tolerance,
                "reach_s": reach,
            }
        step_windows[window_label] = {
            "window_s": window,
            "gain_delta_before_db": window_pre,
            "gain_delta_after_down_db": window_low,
            "gain_delta_after_up_db": window_post,
            "correction_range_db": rows_stats,
            "down_change_db": window_low["median_db"] - window_pre["median_db"],
            "up_change_db": up_change,
            "band_entry_0p3db": band_entry,
            "plateau_reach": plateau,
        }

    primary_step = step_windows["50ms"]
    up_change = primary_step["up_change_db"]
    settling = {
        "contract_band_db": THRESHOLD_DB,
        "up_change_db": up_change,
        "contract_band_to_change_ratio": THRESHOLD_DB / abs(up_change),
        "contract_band_exceeds_transition": abs(up_change) < THRESHOLD_DB,
        "note": (
            "The 0.3 dB pumping contract band is wider than the entire measured up-step "
            "correction change, so its arrival time is not a meaningful settling time. "
            "Use the transition-relative plateau reaches instead."
        ),
        "by_window": {
            label: {
                "band_entry_0p3db": value["band_entry_0p3db"],
                "plateau_reach": value["plateau_reach"],
            }
            for label, value in step_windows.items()
        },
    }

    step = {
        "input_wav": step_input,
        "auto_gain_on_wav": step_on["path"],
        "auto_gain_off_wav": step_off["path"],
        "auto_gain_on_sha256": step_on["sha256"],
        "auto_gain_off_sha256": step_off["sha256"],
        "gain_delta_before_db": pre,
        "gain_delta_after_down_db": low,
        "gain_delta_after_up_db": post,
        "correction_range_db": gain_stats,
        "gain_delta_by_window": step_windows,
        "settling": settling,
        "on_output_rms_db": {
            "before": interval_stats(step_on_env, 2.1, 4.0)["median_db"],
            "after_down": interval_stats(step_on_env, 6.0, 8.0)["median_db"],
            "after_up": interval_stats(step_on_env, 10.0, 12.0)["median_db"],
        },
        "command_on": step_on["command"],
        "command_off": step_off["command"],
    }

    payload = {
        "renderer": str(RENDERER),
        "renderer_sha256": renderer_sha,
        "repository_head": subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=ROOT, check=True, text=True, capture_output=True
        ).stdout.strip(),
        "repository_status_sha256": hashlib.sha256(subprocess.run(
            ["git", "status", "--porcelain"], cwd=ROOT, check=True, text=True,
            capture_output=True
        ).stdout.encode()).hexdigest(),
        "sample_rate": SR,
        "block_size": BLOCK,
        "quality": QUALITY,
        "quality_label": "High",
        "frequency_hz": 60.0,
        "macros": MACROS,
        "render_seconds": TOTAL_SECONDS,
        "analysis": {
            "start_s": ANALYSIS_START,
            "duration_s": ANALYSIS_SECONDS,
            "window_s": PRIMARY_WINDOW,
            "window_type": "non-overlapping rectangular RMS",
            "metric": "max dB minus min dB across 100 windows",
            "threshold_db": THRESHOLD_DB,
            "sensitivity_window_s": SENSITIVITY_WINDOW,
            "step_windows_s": {label: window for label, window in STEP_WINDOWS.items()},
            "step_plateau_fractions": list(STEP_PLATEAU_FRACTIONS),
        },
        "cases": cases,
        "dual_mono": dual,
        "step_response": step,
    }
    (OUT / "t7-auto-gain.json").write_text(
        json.dumps(payload, indent=2, allow_nan=False) + "\n"
    )

    lines = [
        "# T7 Auto Gain measurement",
        "",
        f"- Renderer: `{RENDERER}`",
        f"- SHA256: `{renderer_sha}`",
        f"- Product path: High (quality 2), {SR} Hz, {BLOCK}-sample blocks, 60 Hz",
        f"- Macros: YIN {MACROS['yin']}, YANG {MACROS['yang']}, Mix {MACROS['mix']}",
        f"- Primary envelope: {PRIMARY_WINDOW * 1000:.0f} ms non-overlapping RMS over t=2.0-12.0 s",
        "",
        "| Input peak | AG | 10 s envelope range | Max deviation from median | Result |",
        "|---:|---|---:|---:|---|",
    ]
    for label in ("hot", "mid"):
        for ag in ("on", "off"):
            value = cases[label][ag]["primary_100ms"]
            result = ("PASS" if cases[label]["pass"] else "FAIL") if ag == "on" else "reference"
            lines.append(
                f"| {cases[label]['input_peak']:.1f} | {ag} | {value['range_db']:.3e} dB | "
                f"{value['max_abs_deviation_db']:.3e} dB | {result} |"
            )
    lines.extend([
        "",
        "| Dual-mono path | AG | 10 s envelope range | Max deviation from median | Result |",
        "|---|---|---:|---:|---|",
    ])
    for channel in ("left", "right", "linked"):
        for ag in ("on", "off"):
            value = dual[ag][f"{channel}_100ms"]
            result = ("PASS" if dual["pass"] else "FAIL") if ag == "on" else "reference"
            lines.append(
                f"| {channel} | {ag} | {value['range_db']:.3e} dB | "
                f"{value['max_abs_deviation_db']:.3e} dB | {result} |"
            )
    plateau_1pct = primary_step["plateau_reach"]["1pct"]
    plateau_0p1pct = primary_step["plateau_reach"]["0.1pct"]
    resolution_1pct = step_windows["10ms"]["plateau_reach"]["1pct"]
    resolution_0p1pct = step_windows["10ms"]["plateau_reach"]["0.1pct"]
    lines.extend([
        "",
        f"- Step correction change: down {step_windows['50ms']['down_change_db']:+.9f} dB; "
        f"up {up_change:+.6f} dB. The down step does not materially stimulate Auto Gain.",
        f"- The 0.3 dB pumping band is {settling['contract_band_to_change_ratio']:.1f}x wider than "
        f"the entire up-step correction change. Its 50 ms band entry at "
        f"{primary_step['band_entry_0p3db']['window_end_s']:.3f} s is not a settling time.",
        f"- Transition-relative plateau at 50 ms (three 60 Hz cycles): 1% in "
        f"{plateau_1pct['reach_s']:.2f} s, 0.1% in {plateau_0p1pct['reach_s']:.2f} s. "
        f"The 10 ms cross-check is {resolution_1pct['reach_s']:.2f} s and "
        f"{resolution_0p1pct['reach_s']:.2f} s; 10 ms is not an integer 60 Hz period.",
        "- The step fixture changes amplitude only at zero crossings; no sample discontinuity is inserted.",
        "",
        "Limits: this PASS covers the numeric 60 Hz envelope contract only. Steady Auto Gain correction "
        f"is {cases['hot']['gain_delta_on_minus_off']['median_db']:.6f} dB at peak 0.8 and "
        f"{cases['mid']['gain_delta_on_minus_off']['median_db']:.6f} dB at peak 0.3, so it does not "
        "establish broadband, vocal-pause, or program-material pumping immunity. This is an offline "
        "deterministic render, not a listening test or DAW host measurement. The dual-mono fixture exercises "
        "a two-channel bus with identical channels; a true one-channel host bus remains untested.",
    ])
    (OUT / "analysis.md").write_text("\n".join(lines) + "\n")

    print(json.dumps({
        "renderer_sha256": renderer_sha,
        "cases": {
            label: {
                "input_peak": cases[label]["input_peak"],
                "on_range_db": cases[label]["on"]["primary_100ms"]["range_db"],
                "on_50ms_range_db": cases[label]["on"]["sensitivity_50ms"]["range_db"],
                "off_range_db": cases[label]["off"]["primary_100ms"]["range_db"],
                "gain_delta_median_db": cases[label]["gain_delta_on_minus_off"]["median_db"],
                "pass": cases[label]["pass"],
            }
            for label in ("hot", "mid")
        },
        "dual_mono": {
            channel: {
                "on_range_db": dual["on"][f"{channel}_100ms"]["range_db"],
                "gain_delta_median_db": dual["gain_delta_on_minus_off"][channel]["median_db"],
            }
            for channel in ("left", "right", "linked")
        },
        "step": {
            "gain_before_db": pre["median_db"],
            "gain_after_down_db": low["median_db"],
            "gain_after_up_db": post["median_db"],
            "up_change_db": up_change,
            "band_entry_0p3db_s": primary_step["band_entry_0p3db"]["window_end_s"],
            "plateau_1pct_s": plateau_1pct["reach_s"],
            "plateau_0p1pct_s": plateau_0p1pct["reach_s"],
        },
        "json": str(OUT / "t7-auto-gain.json"),
    }, indent=2))


if __name__ == "__main__":
    main()
