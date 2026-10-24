#!/usr/bin/env python3
"""T8 dual-mono downmix / mono-bus loss measurement (offline renderer)."""
import json
import pathlib
import sys
import wave

import numpy as np


def read_wav(path):
    with wave.open(path, "rb") as handle:
        channels = handle.getnchannels()
        rate = handle.getframerate()
        frames = handle.getnframes()
        width = handle.getsampwidth()
        raw = handle.readframes(frames)
    if width != 4:
        raise SystemExit(f"{path}: expected float32 WAV, got {width * 8}-bit")
    data = np.frombuffer(raw, dtype="<f4").astype(np.float64)
    data = data.reshape(-1, channels).T
    return rate, data


def db(value):
    return 20.0 * np.log10(max(value, 1e-30))


def rms(signal):
    return float(np.sqrt(np.mean(np.square(signal))))


def measure(path, start_s, end_s):
    rate, data = read_wav(path)
    begin = int(round(start_s * rate))
    end = int(round(end_s * rate))
    window = data[:, begin:end]
    left = window[0]
    if data.shape[0] > 1:
        right = window[1]
    else:
        right = left.copy()
    return {
        "path": path,
        "sample_rate": rate,
        "channels": int(data.shape[0]),
        "window_s": [start_s, end_s],
        "frames": int(window.shape[1]),
        "l_rms_dbfs": db(rms(left)),
        "r_rms_dbfs": db(rms(right)),
        "peak_dbfs": db(float(np.max(np.abs(window)))),
        "l_peak_dbfs": db(float(np.max(np.abs(left)))),
        "r_peak_dbfs": db(float(np.max(np.abs(right)))),
        "_left": left,
        "_right": right,
    }


def compare(name, stereo_path, mono_path, mono_input_path, start_s=1.0, end_s=3.0):
    product = measure(stereo_path, start_s, end_s)
    mono = measure(mono_path, start_s, end_s)
    left, right = product.pop("_left"), product.pop("_right")
    mono_input = measure(mono_input_path, start_s, end_s)
    mono_input_left = mono_input.pop("_left")
    mono.pop("_left")
    mono.pop("_right")
    mono_input.pop("_right")
    sum_signal = 0.5 * (left + right)
    diff = left - right
    product["downmix_rms_dbfs"] = db(rms(sum_signal))
    product["downmix_peak_dbfs"] = db(float(np.max(np.abs(sum_signal))))
    product["downmix_loss_db_rel_l"] = product["downmix_rms_dbfs"] - product["l_rms_dbfs"]
    product["mono_bus_loss_db_rel_l"] = mono["l_rms_dbfs"] - product["l_rms_dbfs"]
    product["mono_bus_peak_delta_db"] = mono["peak_dbfs"] - product["l_peak_dbfs"]
    product["l_r_diff_rms_dbfs"] = db(rms(diff))
    product["l_r_max_abs_diff"] = float(np.max(np.abs(diff)))
    product["l_r_correlation"] = float(np.corrcoef(left, right)[0, 1])
    product["one_ch_input_vs_stereo_left_max_abs_diff"] = float(
        np.max(np.abs(mono_input_left - left))
    )
    product["one_ch_input_vs_stereo_left_rms_diff_dbfs"] = db(
        rms(mono_input_left - left)
    )
    verdict = (
        product["downmix_loss_db_rel_l"] <= 1.0
        and product["mono_bus_loss_db_rel_l"] <= 1.0
    )
    return {
        "case": name,
        "window_s": [start_s, end_s],
        "product_renderer": product,
        "mono_bus_renderer": mono,
        "product_one_ch_input": mono_input,
        "pass_downmix_le_1db": bool(product["downmix_loss_db_rel_l"] <= 1.0),
        "pass_mono_bus_le_1db": bool(product["mono_bus_loss_db_rel_l"] <= 1.0),
        "pass": bool(verdict),
    }


def stereo_downmix(name, path, start_s=1.0, end_s=3.0):
    """Downmix loss only, for cases where the mono-bus render was not made."""
    product = measure(path, start_s, end_s)
    left, right = product.pop("_left"), product.pop("_right")
    product.pop("channels")
    sum_signal = 0.5 * (left + right)
    diff = left - right
    product["downmix_rms_dbfs"] = db(rms(sum_signal))
    product["downmix_peak_dbfs"] = db(float(np.max(np.abs(sum_signal))))
    product["downmix_loss_db_rel_l"] = product["downmix_rms_dbfs"] - product["l_rms_dbfs"]
    product["l_r_diff_rms_dbfs"] = db(rms(diff))
    product["l_r_max_abs_diff"] = float(np.max(np.abs(diff)))
    product["l_r_correlation"] = float(np.corrcoef(left, right)[0, 1])
    return {
        "case": name,
        "window_s": [start_s, end_s],
        "product_renderer": product,
        "pass_downmix_le_1db": bool(product["downmix_loss_db_rel_l"] <= 1.0),
        "note": "downmix only; mono-bus render not measured for this case",
    }


if __name__ == "__main__":
    root = sys.argv[1] if len(sys.argv) > 1 else "/tmp/yinyeng-t8"
    cases = [
        compare(
            "yin0.8_yang0.3",
            f"{root}/fidelity-product.wav",
            f"{root}/A_mono.wav",
            f"{root}/A_product.wav",
        ),
        compare(
            "yin0.3_yang0.8",
            f"{root}/B_stereo.wav",
            f"{root}/B_mono.wav",
            f"{root}/B_product.wav",
        ),
    ]
    for name, path in [
        ("supplemental_yang1_1k", f"{root}/in1k-out.wav"),
        ("supplemental_yang1_10k", f"{root}/in10k-out.wav"),
    ]:
        if pathlib.Path(path).exists():
            cases.append(stereo_downmix(name, path))
    print(json.dumps(cases, indent=2))
    with open(f"{root}/t8-results.json", "w") as handle:
        json.dump(cases, handle, indent=2)
