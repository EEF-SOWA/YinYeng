#!/usr/bin/env python3
"""T9 click analysis for tier, bypass and mix transitions.

The T9 row in docs/sound-quality/TOP-TIER-SOUND-PROGRAM.md asks for a
"<= -60 dBFS step" on a correlated signal. A full-scale 10 kHz sine already
steps by more than 0 dBFS at 48 kHz, so this script reports the literal
absolute-step test next to three measurable substitutes:

* residual against the source-tier control (the handoff definition),
* raw step relative to the two steady-state endpoint slopes, and
* 1 ms RMS swell through the transition.

It also reuses measure_alias_floor.py for the 0.1 s alias burst after the
switch. All paths are under /tmp; the repository is read-only.
"""

from __future__ import annotations

import json
import math
import pathlib
import re
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent
DATA = ROOT / "data"
MANIFEST = ROOT / "manifest.json"
OUT = ROOT / "t9-click-analysis.json"
EVIDENCE = pathlib.Path(
    "/Users/sungha/Desktop/EON LLM wiki/EON Audio Plugin/Yin&Yeng/"
    "docs/validation/2026-10-24-high-16x-alias/evidence"
)
sys.path.insert(0, str(EVIDENCE))
import measure_alias_floor as alias  # noqa: E402

RATE = 48_000
SWITCH = 32_768
CLICK_WINDOW = 48          # 1 ms
TIER_FADE = 720            # 15 ms
BYPASS_RAMP = 480          # 10 ms
MIX_RAMP = 480             # 10 ms host-rate smoothing
ALIAS_START = 1_008        # 21 ms: past the 15 ms fade plus margin
ALIAS_SIZE = 4_800         # 0.1 s
TAIL_START_SECONDS = 0.5
TAIL_SECONDS = 0.25
EPS = 1e-15


def db(value: float) -> float:
    """dBFS for a peak, or dB for a ratio; 0 dBFS == 1.0 peak."""
    return round(20.0 * math.log10(max(float(value), EPS)), 3)


def output_path(entry: dict[str, object], flag: str = "--output") -> pathlib.Path:
    """Recover the render path from the exact argv recorded in the manifest."""
    command = entry["command"]
    assert isinstance(command, list)
    return pathlib.Path(command[command.index(flag) + 1])


def load(path: pathlib.Path) -> np.ndarray:
    signal = np.fromfile(path, dtype="<f4").astype(np.float64)
    if signal.size != 65_536:
        raise ValueError(f"unexpected length for {path}: {signal.size}")
    return signal


def residual_metrics(x: np.ndarray, control: np.ndarray, window: int) -> dict[str, float]:
    segment = x[SWITCH - 1 : SWITCH + window + 1] - control[SWITCH - 1 : SWITCH + window + 1]
    residual = x[SWITCH : SWITCH + window] - control[SWITCH : SWITCH + window]
    steps = np.diff(segment)
    second = np.diff(residual, 2)
    return {
        "max_abs_dbfs": db(np.max(np.abs(residual))),
        "max_step_dbfs": db(np.max(np.abs(steps))),
        "max_second_difference_dbfs": db(np.max(np.abs(second))),
    }


def raw_metrics(x: np.ndarray, control: np.ndarray, window: int) -> dict[str, float]:
    segment = x[SWITCH - 1 : SWITCH + window]
    steps = np.abs(np.diff(segment))
    second = np.abs(np.diff(x[SWITCH - 2 : SWITCH + window], 2))
    control_segment = control[SWITCH - 1 : SWITCH + window]
    control_steps = np.abs(np.diff(control_segment))
    return {
        "max_step_dbfs": db(np.max(steps)),
        "max_step_sample": int(SWITCH + np.argmax(steps)),
        "max_second_difference_dbfs": db(np.max(second)),
        "control_max_step_dbfs": db(np.max(control_steps)),
    }


def rms(signal: np.ndarray) -> float:
    return math.sqrt(float(np.mean(signal**2))) if signal.size else 0.0


def block_rms(signal: np.ndarray, block: int = CLICK_WINDOW) -> list[float]:
    return [rms(signal[i : i + block]) for i in range(0, signal.size - block + 1, block)]


def swell_metrics(x: np.ndarray, source: np.ndarray, target: np.ndarray,
                  transition: int) -> dict[str, float]:
    pre = x[SWITCH - 8 * CLICK_WINDOW : SWITCH]
    reference = rms(pre)
    during = x[SWITCH : SWITCH + transition + 8 * CLICK_WINDOW]
    levels = block_rms(during)
    source_level = rms(source[SWITCH - 8 * CLICK_WINDOW : SWITCH])
    target_level = rms(target[SWITCH - 8 * CLICK_WINDOW : SWITCH])

    fraction = np.arange(transition, dtype=np.float64) / transition
    linear = (1.0 - fraction) * source[SWITCH : SWITCH + transition] \
        + fraction * target[SWITCH : SWITCH + transition]
    equal_power = np.cos(0.5 * np.pi * fraction) * source[SWITCH : SWITCH + transition] \
        + np.sin(0.5 * np.pi * fraction) * target[SWITCH : SWITCH + transition]

    return {
        "pre_rms_dbfs": db(reference),
        "max_1ms_rms_swell_db": round(db(max(levels) / reference), 3),
        "min_1ms_rms_swell_db": round(db(min(levels) / reference), 3),
        "max_over_endpoints_db": round(db(max(levels) / max(source_level, target_level)), 3),
        "linear_model_max_swell_db": round(db(max(block_rms(linear)) / reference), 3),
        "equal_power_model_max_swell_db": round(db(max(block_rms(equal_power)) / reference), 3),
    }


def alias_burst(signal: np.ndarray, frequency: int) -> list[dict[str, float]]:
    start = SWITCH + ALIAS_START
    bursts: list[dict[str, float]] = []
    for index in range((signal.size - start) // ALIAS_SIZE):
        segment = signal[start + index * ALIAS_SIZE : start + (index + 1) * ALIAS_SIZE]
        fundamental = alias.tone_magnitude(segment, RATE, frequency)
        _, audible, _ = alias.residual_db(segment, RATE, frequency)
        h128 = 20.0 * math.log10(
            max(math.sqrt(alias.alias_energy(segment, RATE, frequency, range(2, 129)))
                / max(fundamental, EPS), EPS)
        )
        bursts.append({
            "audible_dbc": round(audible, 2),
            "h128_dbc": round(h128, 2),
            "burst_dbc": round(min(audible, h128), 2),
        })
    return bursts



def model_residual_metrics(x: np.ndarray, model: np.ndarray, window: int) -> dict[str, float]:
    """Residual against the intended transition schedule, with a leading zero."""
    residual = x[SWITCH : SWITCH + window] - model[:window]
    steps = np.diff(np.concatenate(([0.0], residual)))
    second = np.diff(residual, 2)
    return {
        "max_abs_dbfs": db(np.max(np.abs(residual))),
        "max_step_dbfs": db(np.max(np.abs(steps))),
        "max_second_difference_dbfs": db(np.max(np.abs(second))),
        "rms_dbfs": db(rms(residual)),
    }


def tier_model(source: np.ndarray, target: np.ndarray, samples: int) -> np.ndarray:
    n = np.arange(samples, dtype=np.float64)
    angle = 0.5 * np.pi * n / samples
    return np.cos(angle) * source[SWITCH : SWITCH + samples]         + np.sin(angle) * target[SWITCH : SWITCH + samples]


def bypass_model(wet: np.ndarray, dry: np.ndarray, from_state: int, to_state: int,
                 samples: int) -> np.ndarray:
    n = np.arange(samples, dtype=np.float64)
    dry_mix = np.clip(from_state + (to_state - from_state) * (n + 1.0) / samples, 0.0, 1.0)
    return (1.0 - dry_mix) * wet[SWITCH : SWITCH + samples]         + dry_mix * dry[SWITCH : SWITCH + samples]


def mix_model(ctl0: np.ndarray, ctl1: np.ndarray, from_mix: float, to_mix: float,
              samples: int) -> np.ndarray:
    n = np.arange(samples, dtype=np.float64)
    mix = np.clip(from_mix + (to_mix - from_mix) * (n + 1.0) / samples, 0.0, 1.0)
    return (1.0 - mix) * ctl0[SWITCH : SWITCH + samples]         + mix * ctl1[SWITCH : SWITCH + samples]

def case_metrics(x: np.ndarray, source: np.ndarray, target: np.ndarray,
                 frequency: int, transition: int, intended: np.ndarray) -> dict[str, object]:
    source_1ms = residual_metrics(x, source, CLICK_WINDOW)
    target_1ms = residual_metrics(x, target, CLICK_WINDOW)
    source_full = residual_metrics(x, source, transition)
    raw_1ms = raw_metrics(x, source, CLICK_WINDOW)
    raw_full_x = raw_metrics(x, source, transition)
    raw_full_t = raw_metrics(x, target, transition)
    endpoint_max = max(raw_full_x["control_max_step_dbfs"], raw_full_t["control_max_step_dbfs"])
    raw_step = raw_full_x["max_step_dbfs"]
    tail_start = SWITCH + int(RATE * TAIL_START_SECONDS)
    tail_size = int(RATE * TAIL_SECONDS)
    tail = x[tail_start : tail_start + tail_size] - target[tail_start : tail_start + tail_size]

    return {
        "pre_switch_identity_max_abs": float(np.max(np.abs(x[:SWITCH] - source[:SWITCH]))),
        "switch_sample_residual_from_dbfs": db(abs(x[SWITCH] - source[SWITCH])),
        "switch_sample_residual_to_dbfs": db(abs(x[SWITCH] - target[SWITCH])),
        "source_1ms": source_1ms,
        "target_1ms": target_1ms,
        "source_full": source_full,
        "raw_1ms": raw_1ms,
        "raw_full": {
            "max_step_dbfs": raw_step,
            "max_step_sample": raw_full_x["max_step_sample"],
            "source_control_max_step_dbfs": raw_full_x["control_max_step_dbfs"],
            "target_control_max_step_dbfs": raw_full_t["control_max_step_dbfs"],
            "max_endpoint_step_dbfs": endpoint_max,
            "step_excess_over_endpoints_db": round(raw_step - endpoint_max, 3),
            "equal_power_bound_pass": bool(raw_step <= endpoint_max + db(math.sqrt(2.0) * 1.05)),
        },
        "intended_model_1ms": model_residual_metrics(x, intended, CLICK_WINDOW),
        "intended_model_full": model_residual_metrics(x, intended, transition),
        "swell": swell_metrics(x, source, target, transition),
        "tail_residual_rms_dbfs": db(rms(tail)),
        "alias_burst": alias_burst(x, frequency),
        "alias_target_burst": alias_burst(target, frequency),
    }


def parse_manifest() -> tuple[dict[str, dict[str, object]], dict[str, dict[str, object]]]:
    manifest = json.loads(MANIFEST.read_text())
    by_case = {entry["case"]: entry for entry in manifest["cases"]}
    return manifest, by_case


def transition_cases(entries: dict[str, dict[str, object]], layout: str, kind: str) -> list[tuple[str, re.Match[str]]]:
    q = "q" if kind == "tier" else ""
    pattern = re.compile(rf"^{layout}-{kind}-{q}(\d+)-{q}(\d+)-(\d+)$")
    found = []
    for case in sorted(entries):
        match = pattern.match(case)
        if match:
            found.append((case, match))
    return found


def main() -> None:
    manifest, entries = parse_manifest()
    results: dict[str, object] = {
        "meta": {key: value for key, value in manifest.items() if key != "cases"},
        "definitions": {
            "sample_rate": RATE,
            "block": 64,
            "switch_sample": SWITCH,
            "click_window_samples": CLICK_WINDOW,
            "tier_fade_samples": TIER_FADE,
            "bypass_ramp_samples": BYPASS_RAMP,
            "mix_ramp_samples": MIX_RAMP,
            "dbfs_reference": 1.0,
            "residual": "x - control; step over residual samples [switch, switch+window)",
            "second_difference": "diff(residual, 2) over samples [switch, switch+window)",
            "swell": "max 1 ms block RMS during transition + 8 ms, relative to 8 ms pre-switch RMS",
            "alias_start": "switch + 21 ms",
            "alias_window": "0.1 s",
        },
        "self_checks": {},
        "tier": {},
        "bypass": {},
        "mix": {},
    }

    # Synthetic self-checks: dBFS conversion, a known -60 dBFS step, and the
    # unavoidable slope of a full-scale 10 kHz sine at 48 kHz.
    step_signal = np.zeros(65_536)
    step_signal[SWITCH:] = 1.0e-3
    step_metric = np.max(np.abs(np.diff(step_signal[SWITCH - 1 : SWITCH + CLICK_WINDOW])))
    sine = np.sin(2.0 * np.pi * 10_000.0 * np.arange(65_536) / RATE)
    sine_step = np.max(np.abs(np.diff(sine[SWITCH - 1 : SWITCH + CLICK_WINDOW])))
    quadratic = (np.arange(10, dtype=np.float64) ** 2) * 1.0e-3
    quadratic_second = np.max(np.abs(np.diff(quadratic, 2)))
    results["self_checks"] = {
        "known_step_dbfs": db(step_metric),
        "known_step_expected_dbfs": -60.0,
        "known_step_pass": bool(abs(db(step_metric) + 60.0) < 1.0e-9),
        "full_scale_10k_raw_step_dbfs": db(sine_step),
        "full_scale_10k_raw_step_linear": round(float(sine_step), 6),
        "absolute_minus_60_possible": bool(sine_step <= 1.0e-3),
        "quadratic_second_difference": round(float(quadratic_second), 9),
        "quadratic_second_difference_expected": 0.002,
        "quadratic_pass": bool(abs(quadratic_second - 0.002) < 1.0e-12),
    }

    for case, match in transition_cases(entries, "mono", "tier"):
        source_quality, target_quality, frequency = (int(value) for value in match.groups())
        x = load(output_path(entries[case]))
        source = load(DATA / f"mono-tier-ctl-q{source_quality}-{frequency}.raw")
        target = load(DATA / f"mono-tier-ctl-q{target_quality}-{frequency}.raw")
        results["tier"][case] = {
            "frequency_hz": frequency,
            "from_quality": source_quality,
            "to_quality": target_quality,
            **case_metrics(x, source, target, frequency, TIER_FADE,
                           tier_model(source, target, TIER_FADE)),
        }
        print(f"{case:34s} swell={results['tier'][case]['swell']['max_1ms_rms_swell_db']:+6.2f} dB "
              f"res1ms={results['tier'][case]['source_1ms']['max_step_dbfs']:7.2f} dBFS "
              f"raw={results['tier'][case]['raw_full']['max_step_dbfs']:+6.2f} dBFS", flush=True)

    for case, match in transition_cases(entries, "mono", "bypass"):
        source_state, target_state, frequency = (int(value) for value in match.groups())
        x = load(output_path(entries[case]))
        source = load(DATA / f"mono-bypass-ctl-{source_state}-{frequency}.raw")
        target = load(DATA / f"mono-bypass-ctl-{target_state}-{frequency}.raw")
        results["bypass"][case] = {
            "frequency_hz": frequency,
            "from_bypass": source_state,
            "to_bypass": target_state,
            **case_metrics(x, source, target, frequency, BYPASS_RAMP,
                           bypass_model(load(DATA / f"mono-bypass-ctl-0-{frequency}.raw"),
                                        load(DATA / f"mono-bypass-ctl-1-{frequency}.raw"),
                                        source_state, target_state, BYPASS_RAMP)),
        }
        print(f"{case:34s} swell={results['bypass'][case]['swell']['max_1ms_rms_swell_db']:+6.2f} dB "
              f"res1ms={results['bypass'][case]['source_1ms']['max_step_dbfs']:7.2f} dBFS", flush=True)

    for case, match in transition_cases(entries, "mono", "mix"):
        source_mix, target_mix, frequency = (int(value) for value in match.groups())
        x = load(output_path(entries[case]))
        source = load(DATA / f"mono-mix-ctl-{source_mix}-{frequency}.raw")
        target = load(DATA / f"mono-mix-ctl-{target_mix}-{frequency}.raw")
        results["mix"][case] = {
            "frequency_hz": frequency,
            "from_mix": source_mix,
            "to_mix": target_mix,
            **case_metrics(x, source, target, frequency, MIX_RAMP,
                           mix_model(load(DATA / f"mono-mix-ctl-0-{frequency}.raw"),
                                     load(DATA / f"mono-mix-ctl-1-{frequency}.raw"),
                                     float(source_mix), float(target_mix), MIX_RAMP)),
        }
        print(f"{case:34s} swell={results['mix'][case]['swell']['max_1ms_rms_swell_db']:+6.2f} dB "
              f"res1ms={results['mix'][case]['source_1ms']['max_step_dbfs']:7.2f} dBFS", flush=True)

    stereo_pairs = []
    for case, entry in sorted(entries.items()):
        if entry["layout"] != "stereo" or "--right-output" not in entry["command"]:
            continue
        left = load(output_path(entry))
        right = load(output_path(entry, "--right-output"))
        stereo_pairs.append({
            "case": case,
            "bit_identical": bool(np.array_equal(left, right)),
            "max_abs_difference": float(np.max(np.abs(left - right))),
        })
    results["stereo_parity"] = {
        "pairs": stereo_pairs,
        "all_bit_identical": bool(all(pair["bit_identical"] for pair in stereo_pairs)),
        "note": "yin=1, yang=0 leaves the right-channel 1.045x YANG tolerance inactive; L/R identity is expected.",
    }

    def worst(collection: dict[str, dict[str, object]], key: str) -> tuple[str, float]:
        ranked = [(name, float(row["swell"][key])) for name, row in collection.items()]
        return max(ranked, key=lambda item: item[1])

    tier_swell = max(float(row["swell"]["max_1ms_rms_swell_db"]) for row in results["tier"].values())
    bypass_swell = max(float(row["swell"]["max_1ms_rms_swell_db"]) for row in results["bypass"].values())
    mix_swell = max(float(row["swell"]["max_1ms_rms_swell_db"]) for row in results["mix"].values())
    tier_residual = max(float(row["source_1ms"]["max_step_dbfs"]) for row in results["tier"].values())
    bypass_residual = max(float(row["source_1ms"]["max_step_dbfs"]) for row in results["bypass"].values())
    mix_residual = max(float(row["source_1ms"]["max_step_dbfs"]) for row in results["mix"].values())
    bound_failures = [name for name, row in results["tier"].items()
                      if not row["raw_full"]["equal_power_bound_pass"]]
    raw_failures = [name for name, row in results["tier"].items()
                    if row["raw_full"]["max_step_dbfs"] > -60.0]

    results["summary"] = {
        "tier_cases": len(results["tier"]),
        "bypass_cases": len(results["bypass"]),
        "mix_cases": len(results["mix"]),
        "stereo_pairs": len(stereo_pairs),
        "worst_tier_swell": worst(results["tier"], "max_1ms_rms_swell_db"),
        "worst_bypass_swell": worst(results["bypass"], "max_1ms_rms_swell_db"),
        "worst_mix_swell": worst(results["mix"], "max_1ms_rms_swell_db"),
        "worst_tier_source_residual_step_1ms_dbfs": tier_residual,
        "worst_bypass_source_residual_step_1ms_dbfs": bypass_residual,
        "worst_mix_source_residual_step_1ms_dbfs": mix_residual,
        "tier_equal_power_bound_failures": bound_failures,
        "literal_minus_60_dbfs_failures": len(raw_failures),
        "literal_minus_60_dbfs_pass": len(raw_failures) == 0,
        "tier_swell_over_0p1_db": tier_swell > 0.1,
        "bypass_swell_over_0p1_db": bypass_swell > 0.1,
        "mix_swell_over_0p1_db": mix_swell > 0.1,
        "literal_step_criterion_valid": bool(results["self_checks"]["absolute_minus_60_possible"]),
    }

    OUT.write_text(json.dumps(results, indent=1))
    print(f"wrote {OUT}")
    print(json.dumps(results["summary"], indent=2))


if __name__ == "__main__":
    main()
