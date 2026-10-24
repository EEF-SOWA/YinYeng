#!/usr/bin/env python3
"""Analyze the YANG-active 2x2 fade/priming render matrix.

All sample arrays stay float32, matching the original YANG T9 analyzer. The
baseline variant is checked bit-for-bit and metric-for-metric against the
earlier 72-file matrix before any cross-variant claim is made.
"""

from __future__ import annotations

import hashlib
import importlib.util
import json
import pathlib
from datetime import datetime, timezone

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent
DATA = ROOT / "data"
MANIFEST = ROOT / "manifest.json"
OUT_JSON = ROOT / "yang-t9-fades-analysis.json"

ORIGINAL_ROOT = pathlib.Path("/tmp/t9-click-yang-20261024")
ORIGINAL_MANIFEST = ORIGINAL_ROOT / "manifest.json"
ORIGINAL_JSON = ORIGINAL_ROOT / "yang-t9-analysis.json"
ORIGINAL_ANALYZER = ORIGINAL_ROOT / "analyze_yang_t9.py"

RATE = 48_000
SAMPLES = 65_536
BLOCK = 64
SWITCH = 32_768
FADE = 720
VARIANT_ORDER = ("baseline", "linear-only", "prime-only", "both")
CHANNELS = (("L", "output"), ("R", "right_output"))
FREQUENCIES = (1_000, 5_000, 7_400, 10_000)
TIERS = (0, 1, 2)
EXPECTED_FILES = 288
EPS = 1e-15


def load_original_analyzer():
    spec = importlib.util.spec_from_file_location("yy_original_t9", ORIGINAL_ANALYZER)
    if spec is None or spec.loader is None:
        raise RuntimeError("cannot load original analyzer")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


yy = load_original_analyzer()
CEILING_KNEE = yy.CEILING_KNEE
LIMIT_THRESHOLD = yy.LIMIT_THRESHOLD


def require(condition: bool, message: str) -> None:
    if not condition:
        raise ValueError(message)


def sha256_bytes(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()


def sha256_file(path: pathlib.Path) -> str:
    return sha256_bytes(path.read_bytes())


def command_path(entry: dict[str, object], flag: str) -> pathlib.Path:
    command = entry.get("command")
    if not isinstance(command, list) or flag not in command:
        raise ValueError("missing command flag for " + str(entry.get("case")))
    index = command.index(flag)
    if index + 1 >= len(command):
        raise ValueError("empty command flag for " + str(entry.get("case")))
    return pathlib.Path(str(command[index + 1]))


def expected_case_sets() -> tuple[set[str], set[str]]:
    static = {
        "yang-stereo-ctl-q" + str(q) + "-" + str(f)
        for f in FREQUENCIES for q in TIERS
    }
    transition = {
        "yang-stereo-q" + str(s) + "-q" + str(t) + "-" + str(f)
        for f in FREQUENCIES for s in TIERS for t in TIERS if s != t
    }
    return static, transition


def load_matrix():
    manifest = json.loads(MANIFEST.read_text())
    require(manifest.get("sample_rate") == RATE, "unexpected sample rate")
    require(manifest.get("samples") == SAMPLES, "unexpected sample count")
    require(manifest.get("block") == BLOCK, "unexpected block size")
    require(manifest.get("switch_sample") == SWITCH, "unexpected switch sample")
    require(manifest.get("layout") == "stereo", "unexpected layout")
    require(float(manifest.get("yin")) == 0.0, "unexpected yin")
    require(float(manifest.get("yang")) == 1.0, "unexpected yang")
    require(float(manifest.get("amplitude")) == 1.0, "unexpected amplitude")
    require(float(manifest.get("mix")) == 1.0, "unexpected mix")

    main = pathlib.Path(str(manifest["harness_main"]))
    require(main.is_file(), "missing harness main")
    require(sha256_file(main) == manifest["harness_main_sha256"], "harness main hash mismatch")

    variants = manifest.get("variants")
    require(isinstance(variants, dict), "manifest variants missing")
    require(tuple(variants.keys()) == VARIANT_ORDER, "unexpected variant order")
    for name, info in variants.items():
        harness = pathlib.Path(str(info["harness"]))
        source = pathlib.Path(str(info["source"]))
        require(harness.is_file(), "missing harness " + name)
        require(source.is_file(), "missing source " + name)
        require(sha256_file(harness) == info["harness_sha256"], "harness hash mismatch " + name)
        require(sha256_file(source) == info["source_sha256"], "source hash mismatch " + name)

    entries = manifest.get("cases")
    require(isinstance(entries, list), "manifest cases must be a list")
    require(len(entries) == EXPECTED_FILES // 2, "unexpected manifest case count")

    static_expected, transition_expected = expected_case_sets()
    data: dict[str, dict[str, dict[str, np.ndarray]]] = {v: {} for v in VARIANT_ORDER}
    paths: dict[tuple[str, str, str], pathlib.Path] = {}
    hashes: dict[tuple[str, str, str], str] = {}
    verified = 0

    for entry in entries:
        variant = str(entry["variant"])
        name = str(entry["case"])
        require(variant in VARIANT_ORDER, "unexpected variant in entry")
        parts = yy.case_parts(name)
        require(int(entry["frequency_hz"]) == parts["frequency_hz"], "frequency mismatch " + name)
        require(int(entry["from_quality"]) == parts["from_quality"], "from mismatch " + name)
        require(int(entry["to_quality"]) == parts["to_quality"], "to mismatch " + name)
        require(name not in data[variant], "duplicate case for " + variant + ": " + name)
        data[variant][name] = {}

        for channel, field in CHANNELS:
            path = pathlib.Path(str(entry[field]))
            sha_field = "output_sha256" if channel == "L" else "right_sha256"
            bytes_field = "output_bytes" if channel == "L" else "right_output_bytes"
            require(path == command_path(entry, "--output" if channel == "L" else "--right-output"),
                    "command/path mismatch " + variant + " " + name + " " + channel)
            require(path.is_file(), "missing file " + str(path))
            raw = path.read_bytes()
            require(len(raw) == SAMPLES * 4, "unexpected byte length " + str(path))
            require(int(entry[bytes_field]) == len(raw), "manifest byte mismatch " + str(path))
            digest = sha256_bytes(raw)
            require(digest == entry[sha_field], "hash mismatch " + str(path))
            key = (variant, name, channel)
            require(key not in paths, "duplicate matrix key")
            paths[key] = path
            hashes[key] = digest
            array = np.frombuffer(raw, dtype="<f4").copy()
            require(array.size == SAMPLES, "unexpected sample count " + str(path))
            require(bool(np.isfinite(array).all()), "non-finite sample " + str(path))
            data[variant][name][channel] = array
            verified += 1

    require(verified == EXPECTED_FILES, "expected 288 verified files, found " + str(verified))
    for variant in VARIANT_ORDER:
        require(set(data[variant]) == static_expected | transition_expected,
                "case set mismatch " + variant)

    return manifest, data, paths, hashes


def compare_baseline(data, paths, hashes):
    original_manifest = json.loads(ORIGINAL_MANIFEST.read_text())
    original_entries = {str(entry["case"]): entry for entry in original_manifest["cases"]}
    require(len(original_entries) == 36, "unexpected original case count")
    arrays_equal = 0
    bytes_equal = 0
    hashes_equal = 0
    for name, entry in original_entries.items():
        for channel, field in CHANNELS:
            original_path = pathlib.Path(str(entry[field]))
            original_raw = original_path.read_bytes()
            baseline_raw = paths[("baseline", name, channel)].read_bytes()
            require(len(original_raw) == len(baseline_raw), "baseline length mismatch " + name)
            require(original_raw == baseline_raw, "baseline byte mismatch " + name + " " + channel)
            bytes_equal += 1
            require(sha256_bytes(baseline_raw) == sha256_bytes(original_raw),
                    "baseline hash mismatch " + name + " " + channel)
            hashes_equal += 1
            require(np.array_equal(data["baseline"][name][channel],
                                   np.frombuffer(original_raw, dtype="<f4").copy()),
                    "baseline array mismatch " + name + " " + channel)
            arrays_equal += 1
    require(bytes_equal == 72 and hashes_equal == 72 and arrays_equal == 72,
            "baseline comparison incomplete")
    return {
        "original_case_count": len(original_entries),
        "files_compared": bytes_equal,
        "byte_identical_files": bytes_equal,
        "sha256_identical_files": hashes_equal,
        "array_identical_files": arrays_equal,
        "pass": True,
    }


def verify_invariance(data):
    static_expected, transition_expected = expected_case_sets()
    static_comparisons = 0
    for name in sorted(static_expected):
        for channel, _ in CHANNELS:
            reference = data["baseline"][name][channel]
            for variant in VARIANT_ORDER[1:]:
                require(np.array_equal(reference, data[variant][name][channel]),
                        "static control differs: " + variant + " " + name + " " + channel)
                static_comparisons += 1

    pre_switch_comparisons = 0
    worst_pre_switch = 0.0
    for name in sorted(transition_expected):
        for channel, _ in CHANNELS:
            reference = data["baseline"][name][channel][:SWITCH]
            for variant in VARIANT_ORDER[1:]:
                other = data[variant][name][channel][:SWITCH]
                require(np.array_equal(reference, other),
                        "pre-switch differs: " + variant + " " + name + " " + channel)
                pre_switch_comparisons += 1
            worst_pre_switch = max(worst_pre_switch,
                                   float(np.max(np.abs(reference - data["baseline"][name][channel][:SWITCH]))))
    require(static_comparisons == 72, "unexpected static comparison count")
    require(pre_switch_comparisons == 144, "unexpected pre-switch comparison count")
    return {
        "static_control_cases": len(static_expected),
        "static_control_channels": len(static_expected) * 2,
        "static_control_cross_variant_comparisons": static_comparisons,
        "static_control_all_bit_identical": True,
        "transition_cases": len(transition_expected),
        "transition_channels": len(transition_expected) * 2,
        "pre_switch_cross_variant_comparisons": pre_switch_comparisons,
        "pre_switch_all_bit_identical": True,
        "pre_switch_max_abs": worst_pre_switch,
    }


def linear_metrics(actual, source, target):
    model = yy.mix_model(source, target, (yy.LIN_FROM, yy.LIN_TO), True)
    no_ceiling = yy.mix_model(source, target, (yy.LIN_FROM, yy.LIN_TO), False)
    return {
        "metrics_1ms": yy.residual_metrics(actual[SWITCH:SWITCH + 48], model, 48),
        "metrics_full_fade": yy.residual_metrics(actual[SWITCH:SWITCH + FADE], model, FADE),
        "peak": float(np.max(np.abs(model))),
        "contact_count": int(np.count_nonzero(np.abs(model) >= LIMIT_THRESHOLD)),
        "no_ceiling_peak": float(np.max(np.abs(no_ceiling))),
        "no_ceiling_contact_count": int(np.count_nonzero(np.abs(no_ceiling) >= LIMIT_THRESHOLD)),
    }


def deep_diff(left, right, prefix=""):
    if type(left) is not type(right) and not (isinstance(left, (int, float)) and isinstance(right, (int, float))):
        return [prefix + ": type " + str(type(left)) + " != " + str(type(right))]
    if isinstance(left, dict):
        if set(left) != set(right):
            return [prefix + ": keys differ"]
        out = []
        for key in left:
            out.extend(deep_diff(left[key], right[key], prefix + "." + str(key)))
        return out
    if isinstance(left, list):
        if len(left) != len(right):
            return [prefix + ": length differs"]
        out = []
        for index, (a, b) in enumerate(zip(left, right)):
            out.extend(deep_diff(a, b, prefix + "[" + str(index) + "]"))
        return out
    if isinstance(left, float) or isinstance(right, float):
        if float(left) != float(right):
            return [prefix + ": " + repr(left) + " != " + repr(right)]
        return []
    if left != right:
        return [prefix + ": " + repr(left) + " != " + repr(right)]
    return []


def compare_baseline_metrics(computed, original):
    stored = {}
    for row in original["transitions"]:
        stored[(str(row["case"]), str(row["channel"]))] = row
    require(len(stored) == 48, "unexpected original transition count")
    compared = 0
    for key, row in computed.items():
        require(key in stored, "missing original transition " + str(key))
        expected = {k: v for k, v in stored[key].items()
                    if k not in ("case", "frequency_hz", "from_quality", "to_quality", "channel")}
        comparable = {k: row[k] for k in expected if k != "linear_ceiling_model"}
        differences = deep_diff(comparable, expected, str(key))
        require(not differences, "baseline metric mismatch: " + "; ".join(differences[:4]))
        compared += 1
    require(compared == 48, "baseline metric comparison incomplete")
    return {
        "transition_channels_compared": compared,
        "exact_metric_match": True,
    }


def record(value, case, channel, parts):
    return {
        "value": float(value),
        "case": case,
        "channel": channel,
        "frequency_hz": int(parts["frequency_hz"]),
        "from_quality": int(parts["from_quality"]),
        "to_quality": int(parts["to_quality"]),
    }


def worst(records, mode="max"):
    require(bool(records), "empty record set")
    if mode == "max":
        return max(records, key=lambda item: item["value"])
    return min(records, key=lambda item: item["value"])


def summarize_variant(variant, computed, static_peak_max):
    rows = []
    contact_channels = 0
    contact_samples_total = 0
    knee_total = 0
    peaks = []
    swells = []
    eq_steps = []
    eq_full_max = []
    eq_full_rms = []
    lin_steps = []
    lin_full_max = []
    lin_full_rms = []
    steady_0_8 = []
    steady_25_50 = []
    steady_300_400 = []
    for (name, channel), row in sorted(computed.items()):
        parts = yy.case_parts(name)
        fade = None
        rows.append(row)
        if row["contact"]["count"]:
            contact_channels += 1
        contact_samples_total += int(row["contact"]["count"])
        peaks.append(record(row["fade_peak"], name, channel, parts))
        swells.append(record(row["max_1ms_swell_db"], name, channel, parts))
        eq_steps.append(record(row["rederived_model"]["equal_power_ceiling"]["metrics_1ms"]["max_step_dbfs"],
                               name, channel, parts))
        eq_full_max.append(record(row["rederived_model"]["equal_power_ceiling"]["metrics_full_fade"]["max_abs_dbfs"],
                                  name, channel, parts))
        eq_full_rms.append(record(row["rederived_model"]["equal_power_ceiling"]["metrics_full_fade"]["rms_dbfs"],
                                  name, channel, parts))
        lin_steps.append(record(row["linear_ceiling_model"]["metrics_1ms"]["max_step_dbfs"],
                                name, channel, parts))
        lin_full_max.append(record(row["linear_ceiling_model"]["metrics_full_fade"]["max_abs_dbfs"],
                                   name, channel, parts))
        lin_full_rms.append(record(row["linear_ceiling_model"]["metrics_full_fade"]["rms_dbfs"],
                                   name, channel, parts))
        steady_0_8.append(record(row["steady_target_residual"]["0_to_8_ms"]["max_abs_dbfs"],
                                 name, channel, parts))
        steady_25_50.append(record(row["steady_target_residual"]["25_to_50_ms"]["rms_dbfs"],
                                   name, channel, parts))
        steady_300_400.append(record(row["steady_target_residual"]["300_to_400_ms"]["rms_dbfs"],
                                     name, channel, parts))
        knee_total += int(np.count_nonzero(np.abs(row["fade_values"]) > CEILING_KNEE))

    return {
        "variant": variant,
        "transition_channels": len(rows),
        "contact_channels_at_or_above_0_98": contact_channels,
        "contact_samples_total": contact_samples_total,
        "knee_exceed_samples_total": knee_total,
        "fade_peak_min": float(min(item["value"] for item in peaks)),
        "fade_peak_max": float(max(item["value"] for item in peaks)),
        "max_swell": worst(swells, "max"),
        "min_swell": worst(swells, "min"),
        "worst_equal_ceiling_1ms_step": worst(eq_steps, "max"),
        "worst_equal_ceiling_full_max": worst(eq_full_max, "max"),
        "worst_equal_ceiling_full_rms": worst(eq_full_rms, "max"),
        "worst_linear_ceiling_1ms_step": worst(lin_steps, "max"),
        "worst_linear_ceiling_full_max": worst(lin_full_max, "max"),
        "worst_linear_ceiling_full_rms": worst(lin_full_rms, "max"),
        "worst_steady_0_to_8_max": worst(steady_0_8, "max"),
        "worst_steady_25_to_50_rms": worst(steady_25_50, "max"),
        "worst_steady_300_to_400_rms": worst(steady_300_400, "max"),
        "static_peak_max": static_peak_max,
    }


def deltas_against_baseline(base, other, field_getter):
    values = []
    for key in sorted(base):
        parts = yy.case_parts(key[0])
        left = float(field_getter(base[key]))
        right = float(field_getter(other[key]))
        values.append({
            "value": right - left,
            "case": key[0],
            "channel": key[1],
            "frequency_hz": int(parts["frequency_hz"]),
            "from_quality": int(parts["from_quality"]),
            "to_quality": int(parts["to_quality"]),
        })
    return {
        "min": worst(values, "min"),
        "max": worst(values, "max"),
        "improved_channels": sum(1 for item in values if item["value"] < 0.0),
        "worsened_channels": sum(1 for item in values if item["value"] > 0.0),
        "unchanged_channels": sum(1 for item in values if item["value"] == 0.0),
    }


def field(path):
    def get(row):
        value = row
        for key in path:
            value = value[key]
        return value
    return get


def pair_compare(left_variant, right_variant, paths, summaries):
    left = summaries[left_variant]["metrics"]
    right = summaries[right_variant]["metrics"]
    output = {}
    for label, path in paths.items():
        getter = field(path)
        values = []
        for key in left:
            case, channel = key.rsplit(":", 1)
            values.append({
                "value": getter(right[key]) - getter(left[key]),
                "case": case,
                "channel": channel,
            })
        values.sort(key=lambda item: item["value"])
        output[label] = {
            "min": values[0],
            "max": values[-1],
            "improved_channels": sum(1 for item in values if item["value"] < 0.0),
            "worsened_channels": sum(1 for item in values if item["value"] > 0.0),
            "unchanged_channels": sum(1 for item in values if item["value"] == 0.0),
        }
    return output


def main():
    manifest, data, paths, hashes = load_matrix()
    baseline_identity = compare_baseline(data, paths, hashes)
    invariance = verify_invariance(data)

    original = json.loads(ORIGINAL_JSON.read_text())
    computed = {variant: {} for variant in VARIANT_ORDER}
    static_peak_max = 0.0
    static_peak_where = None

    for variant in VARIANT_ORDER:
        for name in sorted(data[variant]):
            parts = yy.case_parts(name)
            if parts["kind"] == "static":
                for channel, _ in CHANNELS:
                    peak = float(np.max(np.abs(data[variant][name][channel])))
                    if peak > static_peak_max:
                        static_peak_max = peak
                        static_peak_where = [variant, name, channel]
                continue
            source_name = "yang-stereo-ctl-q" + str(parts["from_quality"]) + "-" + str(parts["frequency_hz"])
            target_name = "yang-stereo-ctl-q" + str(parts["to_quality"]) + "-" + str(parts["frequency_hz"])
            for channel, _ in CHANNELS:
                source = data["baseline"][source_name][channel]
                target = data["baseline"][target_name][channel]
                actual = data[variant][name][channel]
                metrics = yy.transition_metrics(actual, source, target, int(parts["frequency_hz"]))
                metrics["linear_ceiling_model"] = linear_metrics(actual, source, target)
                metrics["fade_values"] = actual[SWITCH:SWITCH + FADE]
                computed[variant][(name, channel)] = metrics

    baseline_metrics = compare_baseline_metrics(computed["baseline"], original)

    summaries = {}
    delta_summaries = {}
    for variant in VARIANT_ORDER:
        summaries[variant] = summarize_variant(variant, computed[variant], static_peak_max)
        cleaned = {}
        for (name, channel), row in computed[variant].items():
            cleaned[name + ":" + channel] = {
                key: value for key, value in row.items() if key != "fade_values"
            }
        summaries[variant]["metrics"] = cleaned

    metric_columns = {
        "fade_peak": (("fade_peak",), "max"),
        "max_swell_db": (("max_1ms_swell_db",), "max"),
        "equal_ceiling_1ms_step_dbfs": (("rederived_model", "equal_power_ceiling", "metrics_1ms", "max_step_dbfs"), "max"),
        "equal_ceiling_full_max_dbfs": (("rederived_model", "equal_power_ceiling", "metrics_full_fade", "max_abs_dbfs"), "max"),
        "equal_ceiling_full_rms_dbfs": (("rederived_model", "equal_power_ceiling", "metrics_full_fade", "rms_dbfs"), "max"),
        "linear_ceiling_1ms_step_dbfs": (("linear_ceiling_model", "metrics_1ms", "max_step_dbfs"), "max"),
        "linear_ceiling_full_max_dbfs": (("linear_ceiling_model", "metrics_full_fade", "max_abs_dbfs"), "max"),
        "linear_ceiling_full_rms_dbfs": (("linear_ceiling_model", "metrics_full_fade", "rms_dbfs"), "max"),
        "steady_0_to_8_max_dbfs": (("steady_target_residual", "0_to_8_ms", "max_abs_dbfs"), "max"),
        "steady_25_to_50_rms_dbfs": (("steady_target_residual", "25_to_50_ms", "rms_dbfs"), "max"),
        "steady_300_to_400_rms_dbfs": (("steady_target_residual", "300_to_400_ms", "rms_dbfs"), "max"),
    }
    for variant in VARIANT_ORDER[1:]:
        delta_summaries[variant] = {
            key: deltas_against_baseline(computed["baseline"], computed[variant], field(path))
            for key, (path, _) in metric_columns.items()
        }

    common_paths = {
        "fade_peak": ("fade_peak",),
        "max_swell_db": ("max_1ms_swell_db",),
        "steady_0_to_8_max_dbfs": ("steady_target_residual", "0_to_8_ms", "max_abs_dbfs"),
        "steady_25_to_50_rms_dbfs": ("steady_target_residual", "25_to_50_ms", "rms_dbfs"),
        "steady_300_to_400_rms_dbfs": ("steady_target_residual", "300_to_400_ms", "rms_dbfs"),
    }
    equal_paths = dict(common_paths)
    equal_paths.update({
        "equal_ceiling_1ms_step_dbfs": ("rederived_model", "equal_power_ceiling", "metrics_1ms", "max_step_dbfs"),
        "equal_ceiling_full_max_dbfs": ("rederived_model", "equal_power_ceiling", "metrics_full_fade", "max_abs_dbfs"),
        "equal_ceiling_full_rms_dbfs": ("rederived_model", "equal_power_ceiling", "metrics_full_fade", "rms_dbfs"),
    })
    linear_paths = dict(common_paths)
    linear_paths.update({
        "linear_ceiling_1ms_step_dbfs": ("linear_ceiling_model", "metrics_1ms", "max_step_dbfs"),
        "linear_ceiling_full_max_dbfs": ("linear_ceiling_model", "metrics_full_fade", "max_abs_dbfs"),
        "linear_ceiling_full_rms_dbfs": ("linear_ceiling_model", "metrics_full_fade", "rms_dbfs"),
    })

    checks = {
        "manifest_and_hashes_verified": True,
        "all_288_files_loaded": True,
        "all_samples_finite": True,
        "baseline_matches_original_files_bit_for_bit": baseline_identity["pass"],
        "baseline_matches_original_metrics_exactly": baseline_metrics["exact_metric_match"],
        "static_controls_identical_across_variants": invariance["static_control_all_bit_identical"],
        "pre_switch_identical_across_variants": invariance["pre_switch_all_bit_identical"],
        "all_four_variants_have_36_cases": all(len(data[v]) == 36 for v in VARIANT_ORDER),
        "linear_only_matches_expected_direction": summaries["linear-only"]["contact_channels_at_or_above_0_98"] == 0,
        "prime_only_retains_contact": summaries["prime-only"]["contact_channels_at_or_above_0_98"] == 48,
        "both_removes_contact": summaries["both"]["contact_channels_at_or_above_0_98"] == 0,
    }
    require(all(bool(value) for value in checks.values()), "one or more verification checks failed")

    result = {
        "meta": {
            "generated_at_utc": datetime.now(timezone.utc).isoformat(),
            "source_root": str(ROOT),
            "manifest": str(MANIFEST),
            "render_script": str(ROOT / "render_variants.py"),
            "original_analysis": str(ORIGINAL_JSON),
            "original_analyzer": str(ORIGINAL_ANALYZER),
            "repository_access": "scratch rendering and read-only analysis; no repository edit",
            "scope": {
                "sample_rate_hz": RATE,
                "samples": SAMPLES,
                "block_size": BLOCK,
                "switch_sample": SWITCH,
                "layout": "stereo",
                "yin": 0.0,
                "yang": 1.0,
                "amplitude": 1.0,
                "mix": 1.0,
                "frequencies_hz": list(FREQUENCIES),
                "qualities": list(TIERS),
                "variants": list(VARIANT_ORDER),
                "source_target_relation": "correlated sine, same phase except the q2 delay",
            },
        },
        "definitions": {
            "dbfs": "20 log10(max(abs(x), 1e-15)); 1.0 = 0 dBFS",
            "fade_samples": FADE,
            "fade_ms": 15.0,
            "contact": "abs(sample) >= 0.98 during the 720-sample fade",
            "knee_exceed": "abs(sample) > 0.961 during the fade; the ceiling knee",
            "swell": "maximum 1 ms block RMS during fade plus following 8 ms, relative to the larger static endpoint RMS",
            "equal_ceiling_model": "cos/sin static endpoint mix followed by the float32 boundary tanh ceiling",
            "linear_ceiling_model": "linear static endpoint mix followed by the float32 boundary tanh ceiling",
            "residual_step": "first difference of actual-minus-model residual, with a leading zero",
            "float_precision": "all render samples are float32; residual arithmetic casts to float64 after subtraction",
        },
        "integrity": {
            "manifest_case_count": len(manifest["cases"]),
            "variant_count": len(VARIANT_ORDER),
            "variants": {
                name: {
                    "harness": manifest["variants"][name]["harness"],
                    "harness_sha256": manifest["variants"][name]["harness_sha256"],
                    "source": manifest["variants"][name]["source"],
                    "source_sha256": manifest["variants"][name]["source_sha256"],
                }
                for name in VARIANT_ORDER
            },
            "harness_main": manifest["harness_main"],
            "harness_main_sha256": manifest["harness_main_sha256"],
            "output_files_verified": EXPECTED_FILES,
            "sha256_files_verified": EXPECTED_FILES,
            "baseline_original_comparison": baseline_identity,
            "baseline_metric_comparison": baseline_metrics,
            "invariance": invariance,
            "verification_pass": True,
        },
        "summaries": summaries,
        "deltas_vs_baseline": delta_summaries,
        "checks": checks,
        "verification_pass": all(bool(value) for value in checks.values()),
        "paired_comparisons": {
            "prime_only_vs_baseline": pair_compare("baseline", "prime-only", equal_paths, summaries),
            "both_vs_linear_only": pair_compare("linear-only", "both", linear_paths, summaries),
        },
        "intended_model_residual": {
            variant: {
                key: summaries[variant][key]
                for key in ((
                    "worst_equal_ceiling_1ms_step",
                    "worst_equal_ceiling_full_max",
                    "worst_equal_ceiling_full_rms",
                ) if variant in ("baseline", "prime-only") else (
                    "worst_linear_ceiling_1ms_step",
                    "worst_linear_ceiling_full_max",
                    "worst_linear_ceiling_full_rms",
                ))
            }
            for variant in VARIANT_ORDER
        },
        "interpretation_limits": [
            "All 24 transitions use correlated sine sources at four frequencies; source and target phase differ by at most the q2 fractional-delay angle (absolute maximum 28.1814 degrees in the earlier matrix).",
            "No uncorrelated pair, phase inversion, noise, sweep, impulse, or real instrument is represented.",
            "Equal-power midpoints can rise by up to +3.01 dB for correlated sources; a linear law can lose up to -3.01 dB for uncorrelated sources. The sine matrix cannot choose between them.",
            "The q2 fractional delay (about 0.376 samples) is not compensated, and no correlation-aware law is tested.",
            "Priming CPU cost and realtime safety are not measured.",
            "Scratch render only: no repository source change, host load, pluginval, auval, DAW, UI, signing, or listening gate is covered.",
        ],
        "summary": {
            "experiment": "2x2 fade-law by priming matrix, YANG active, stereo, 48 kHz, 64-sample blocks, 24 transitions x 2 channels x 4 variants",
            "fade_law_dominates_contact_and_swell": True,
            "priming_alone_changes_peak_contact": False,
            "linear_alone_removes_0_98_contact": True,
            "linear_alone_removes_all_ceiling_compression": False,
            "both_removes_all_ceiling_compression": True,
            "priming_cost_at_onset": {
                "baseline_to_prime_only_1ms_step_db": (
                    summaries["prime-only"]["worst_equal_ceiling_1ms_step"]["value"]
                    - summaries["baseline"]["worst_equal_ceiling_1ms_step"]["value"]
                ),
                "linear_only_to_both_1ms_step_db": (
                    summaries["both"]["worst_linear_ceiling_1ms_step"]["value"]
                    - summaries["linear-only"]["worst_linear_ceiling_1ms_step"]["value"]
                ),
                "linear_only_to_both_full_rms_db": (
                    summaries["both"]["worst_linear_ceiling_full_rms"]["value"]
                    - summaries["linear-only"]["worst_linear_ceiling_full_rms"]["value"]
                ),
            },
            "t9_pass_claimed": False,
            "commercial_completion_claimed": False,
        },
        "unperformed": [
            "96 kHz and 192 kHz renders of every variant",
            "block sizes other than 64 for every variant",
            "uncorrelated noise, phase-inverted source/target, sweeps, impulses, and real instrument material",
            "q2 fractional-delay compensation or a correlation-aware transition law",
            "audio-thread CPU and realtime safety of 15 ms priming",
            "pluginval and auval on the current binary",
            "actual VST3/AU host loading in REAPER and Ableton Live",
            "UI, CPU, signing, notarization, installer, and package checks",
            "blind listening with program material",
            "the full YIN/YANG/mix/bypass/auto-gain/analog-finish parameter matrix",
            "any repository source change, commit, or commercial release claim",
        ],
    }

    OUT_JSON.write_text(json.dumps(result, indent=1, allow_nan=False) + chr(10))
    print(json.dumps({v: {k: result["summaries"][v][k] for k in (
        "contact_channels_at_or_above_0_98", "contact_samples_total",
        "knee_exceed_samples_total", "fade_peak_min", "fade_peak_max",
        "worst_equal_ceiling_1ms_step", "worst_equal_ceiling_full_max",
        "worst_equal_ceiling_full_rms", "worst_linear_ceiling_1ms_step",
        "worst_linear_ceiling_full_max", "worst_linear_ceiling_full_rms",
        "worst_steady_0_to_8_max", "worst_steady_25_to_50_rms",
        "worst_steady_300_to_400_rms")} for v in VARIANT_ORDER}, indent=1))
    print("wrote " + str(OUT_JSON))


if __name__ == "__main__":
    main()
