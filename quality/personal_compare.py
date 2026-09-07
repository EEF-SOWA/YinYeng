#!/usr/bin/env python3
"""Compare preserved C++ renderers and create a non-approved listening preview.

Requires numpy and ffmpeg. Uses existing review CSVs and AQG results; never
manufactures listening votes or treats offline measurements as host validation.
"""
from __future__ import annotations

import argparse
import csv
import json
import math
import itertools
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import wave
import zipfile

import numpy as np

from reaper_blind import BlindTrial, digest, make_blind_session
from sound_review import _read_audio, _render_input, _wav_helpers

SETTINGS = ("yin", "yang", "balanced")


def audio(path: Path) -> tuple[int, np.ndarray]:
    rate, values = _read_audio(path)
    data = np.asarray(values, dtype=np.float64)
    if data.ndim != 2 or data.shape[0] != 2 or not np.isfinite(data).all():
        raise ValueError(f"invalid stereo audio: {path}")
    return rate, data


def rms(data: np.ndarray) -> float:
    return float(np.sqrt(np.mean(np.square(data))))


def ratio_db(a: float, b: float) -> float:
    if not math.isfinite(a + b) or a <= 0 or b <= 0:
        raise ValueError("invalid amplitude ratio")
    return 20 * math.log10(a / b)


def lag_near_zero(a: np.ndarray, b: np.ndarray) -> tuple[int, float]:
    # Combined-channel correlation avoids cancelling anti-phase stereo.
    start, size, radius = 4096, 32768, 64
    if min(a.shape[1], b.shape[1]) < start + size + radius:
        raise ValueError("excerpt too short for alignment check")
    ref = a[:, start:start + size]
    scores = {}
    for lag in range(-radius, radius + 1):
        trial = b[:, start + lag:start + lag + size]
        denominator = np.sqrt(np.sum(ref * ref) * np.sum(trial * trial))
        if denominator <= 1e-20:
            raise ValueError("alignment window has no signal")
        scores[lag] = float(np.sum(ref * trial) / denominator)
    best = max(scores, key=scores.get)
    return best, scores[best]


def pcm32(path: Path, rate: int, data: np.ndarray) -> np.ndarray:
    if not np.isfinite(data).all() or np.max(np.abs(data)) >= 1:
        raise ValueError("PCM conversion would clip")
    integers = np.rint(data.T * 2147483647).astype("<i4")
    with wave.open(str(path), "wb") as output:
        output.setnchannels(2)
        output.setsampwidth(4)
        output.setframerate(rate)
        output.writeframes(integers.tobytes())
    return integers.T.astype(np.float64) / 2147483647


def integrated_loudness(ffmpeg: str, path: Path) -> float:
    run = subprocess.run(
        [ffmpeg, "-hide_banner", "-nostats", "-i", str(path),
         "-af", "loudnorm=I=-18:TP=-1:LRA=11:print_format=json",
         "-f", "null", "-"], capture_output=True, text=True,
        check=True, timeout=90)
    start = run.stderr.rfind("{")
    if start < 0:
        raise ValueError("ffmpeg returned no loudness measurement")
    payload, _ = json.JSONDecoder().raw_decode(run.stderr[start:])
    value = float(payload["input_i"])
    if not math.isfinite(value):
        raise ValueError("loudness measurement is not finite")
    return value


def measured_gates(folder: Path) -> dict:
    def rows(name):
        with (folder / "review" / name).open() as handle:
            return list(csv.DictReader(handle))
    tones, imd = rows("tone-sweep.csv"), rows("imd.csv")
    tone_keys = {(r["character"], int(r["quality"]), float(r["frequency_hz"]),
                  float(r["input_amplitude"])) for r in tones}
    expected_tones = set(itertools.product(
        SETTINGS, range(3), (78.125, 218.75, 375, 1000, 3000, 6000, 10000, 14000),
        (0.1, 0.4, 0.8)))
    imd_keys = {(r["character"], int(r["quality"]), float(r["frequency1_hz"]),
                 float(r["frequency2_hz"]), float(r["per_tone_amplitude"])) for r in imd}
    expected_imd = {(s, q, f1, f2, a) for s, q in itertools.product(SETTINGS, range(3))
                    for f1, f2, a in ((60, 7000, 0.25), (18000, 19000, 0.4))}
    if (len(tones) != 216 or len(imd) != 18
            or tone_keys != expected_tones or imd_keys != expected_imd):
        raise ValueError("incomplete tone/IMD grid")
    if (any(not math.isfinite(float(r[k])) for r in tones
            for k in ("folded_harmonic_db", "output_peak"))
            or any(not math.isfinite(float(r["imd_db"])) for r in imd)):
        raise ValueError("non-finite measurement")
    result = {}
    for quality in (0, 1, 2):
        result[f"alias_q{quality}_db"] = max(
            float(r["folded_harmonic_db"]) for r in tones
            if int(r["quality"]) == quality and float(r["frequency_hz"]) >= 6000)
        result[f"imd_18_19_q{quality}_db"] = max(
            float(r["imd_db"]) for r in imd
            if int(r["quality"]) == quality and float(r["frequency1_hz"]) == 18000)
    result["peak"] = max(float(r["output_peak"]) for r in tones)
    if not all(math.isfinite(v) for v in result.values()):
        raise ValueError("non-finite measurement")
    aqg = json.loads((folder / "aqg/report.json").read_text())
    native = [c for c in aqg["checks"] if c["check_id"] == "native.ctest"]
    result["aqg_ctest_passed"] = (
        aqg["overall_status"] == "PASSED" and len(native) == 1
        and native[0]["status"] == "PASS" and native[0]["returncode"] == 0)
    result["numeric_gate_passed"] = (
        result["alias_q1_db"] <= -80 and result["alias_q2_db"] <= -90
        and max(result[f"imd_18_19_q{q}_db"] for q in (0, 1, 2)) <= -29
        and result["peak"] <= 1.24 and result["aqg_ctest_passed"])
    result["renderer_sha256"] = digest(folder / "YinYengQualityRender")
    result["vst3_sha256"] = digest(folder / "YinYeng.vst3/Contents/MacOS/YinYeng")
    return result


def extra_measurements(baseline: Path, candidate: Path, work: Path) -> dict:
    _, write = _wav_helpers()
    renderers = [baseline / "YinYengQualityRender", candidate / "YinYengQualityRender"]
    impulse_results = []
    for rate in (44100, 48000, 96000):
        data = np.zeros((2, rate // 2))
        data[:, 1024] = 0.5
        input_path = work / "impulse.wav"
        write(input_path, rate, data.tolist())
        for quality in (0, 1, 2):
            outputs = []
            for index, renderer in enumerate(renderers):
                output = work / f"impulse-{index}.wav"
                _render_input(renderer, output, input_path, yin=0, yang=0, quality=quality)
                outputs.append(audio(output)[1])
            if not np.array_equal(outputs[0], outputs[1]):
                raise ValueError("zero-macro dry impulse changed")
            impulse_results.append({
                "sample_rate": rate, "quality": quality,
                "dry_identical": True,
                "impulse_peak_delay_samples": int(np.argmax(abs(outputs[0][0]))) - 1024})
    input_path = work / "dc.wav"
    write(input_path, 48000, [[0.5] * 96000] * 2)
    dc = []
    for renderer in renderers:
        signals = []
        for yin, yang in ((0, 0), (0.7, 0.5)):
            output = work / "dc-out.wav"
            _render_input(renderer, output, input_path, yin=yin, yang=yang)
            signals.append(audio(output)[1][:, 48000:])
        dc.append({"dry_mean": float(np.mean(signals[0])),
                   "wet_mean": float(np.mean(signals[1])),
                   "generated_residual_mean": float(np.mean(signals[1] - signals[0]))})
    bench = []
    source = baseline / "review/real-listening/perky/A-dry.wav"
    for quality in (0, 1, 2):
        times = [[], []]
        for repeat in range(4):
            # Alternate order; first pair is a discarded warm-up.
            for index in ((0, 1) if repeat % 2 == 0 else (1, 0)):
                start = time.perf_counter()
                _render_input(renderers[index], work / "bench.wav", source,
                              yin=0.7, yang=0.5, quality=quality)
                elapsed = time.perf_counter() - start
                if repeat:
                    times[index].append(elapsed)
        bench.append({"quality": quality, "stereo_audio_seconds": 10,
                      "baseline_wall_seconds": times[0], "candidate_wall_seconds": times[1],
                      "candidate_median_change_percent":
                      100 * (float(np.median(times[1]) / np.median(times[0])) - 1)})
    return {"dry_impulse": impulse_results, "settled_dc": dc,
            "offline_wall_time_includes_launch_io": bench,
            "host_cpu_validated": False}


def archive_public_session(root: Path, destination: Path) -> None:
    public = [p for p in sorted(root.rglob("*")) if p.is_file()
              and "private" not in p.relative_to(root).parts and p.name != "SHA256.json"]
    inventory = {str(p.relative_to(root)): digest(p) for p in public}
    manifest = root / "SHA256.json"
    manifest.write_text(json.dumps(inventory, indent=2, sort_keys=True) + "\n")
    with zipfile.ZipFile(destination, "x", compression=zipfile.ZIP_DEFLATED) as archive:
        for path in public + [manifest]:
            archive.write(path, "YinYeng-listening/" + str(path.relative_to(root)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    ffmpeg = shutil.which("ffmpeg")
    if not ffmpeg:
        raise ValueError("ffmpeg is required")
    baseline, candidate = args.root / "baseline", args.root / "candidate"
    gates = {name: measured_gates(folder) for name, folder in
             (("baseline", baseline), ("candidate", candidate))}
    if not all(g["numeric_gate_passed"] for g in gates.values()):
        raise ValueError(f"objective screening failed: {gates}")
    args.out.mkdir(parents=True, exist_ok=False)
    catalogs = []
    for folder in (baseline, candidate):
        with (folder / "review/real-listening-match.csv").open() as handle:
            entries = list(csv.DictReader(handle))
        if len(entries) != 12:
            raise ValueError("incomplete source catalog")
        catalogs.append({(r["label"], r["character"], r["source_sha256"],
                          float(r["start_seconds"]), float(r["duration_seconds"]))
                         for r in entries})
    if catalogs[0] != catalogs[1] or len(catalogs[0]) != 12:
        raise ValueError("source hashes or excerpt settings differ")
    sources = sorted({r[0] for r in catalogs[0]})
    if len(sources) != 4:
        raise ValueError("requires four sources")
    records, trials = [], []
    with tempfile.TemporaryDirectory(prefix="yy-pairs-") as temporary:
        work = Path(temporary)
        extra = extra_measurements(baseline, candidate, work)
        for source in sources:
            a_dry = audio(baseline / f"review/real-listening/{source}/A-dry.wav")[1]
            b_dry = audio(candidate / f"review/real-listening/{source}/A-dry.wav")[1]
            lag, correlation = lag_near_zero(a_dry, b_dry)
            if lag != 0 or correlation < 0.999999:
                raise ValueError("dry references are not aligned")
            for setting in SETTINGS:
                a_path = baseline / f"review/real-listening/{source}/B-{setting}-matched.wav"
                b_path = candidate / f"review/real-listening/{source}/B-{setting}-matched.wav"
                rate, a = audio(a_path)
                b_rate, b = audio(b_path)
                if rate != b_rate or a.shape != b.shape:
                    raise ValueError("layout mismatch")
                lag, correlation = lag_near_zero(a, b)
                if lag != 0 or correlation < 0.99:
                    raise ValueError(f"wet alignment unresolved: {source}/{setting}")
                gain = rms(a) / rms(b)
                b = b * gain
                scale = min(1.0, 0.89 / max(float(np.max(abs(a))), float(np.max(abs(b)))))
                final_a, final_b = work / f"{source}-{setting}-a.wav", work / f"{source}-{setting}-b.wav"
                a = pcm32(final_a, rate, a * scale)
                b = pcm32(final_b, rate, b * scale)
                rms_delta = ratio_db(rms(b), rms(a))
                lu_a = integrated_loudness(ffmpeg, final_a)
                lu_b = integrated_loudness(ffmpeg, final_b)
                lu_delta = lu_b - lu_a
                if abs(rms_delta) > 0.05 or abs(lu_delta) > 0.2:
                    raise ValueError(f"level contract failed: {source}/{setting}")
                records.append({"source": source, "setting": setting, "lag_samples": lag,
                                "correlation": correlation, "candidate_match_gain_db": ratio_db(gain, 1),
                                "rms_delta_db": rms_delta, "baseline_lufs": lu_a, "candidate_lufs": lu_b,
                                "loudness_delta_lu": lu_delta,
                                "matched_difference_rms_db": ratio_db(rms(b - a), rms(a))})
                trials.append(BlindTrial(source, setting, final_a, final_b, rms_delta, lu_delta))
        # Host execution, monitoring environment and representative-source
        # coverage remain pending. The pack cannot approve a release.
        session = make_blind_session(trials, args.out / "listening",
                                     objective_passed=False)
    result = {"gates": gates, "extra": extra, "pairs": records,
              "candidate_adopted": False, "reaper_validated": False,
              "live_validated": False, "human_votes": 0,
              "session_path": str(session.root)}
    (args.out / "comparison.json").write_text(json.dumps(result, indent=2, allow_nan=False) + "\n")
    (session.root / "README.txt").write_text(
        "YinYeng 개인용 청취 미리보기 - 최종 승인본 아님\n\n"
        "audio/t01-A.wav와 t01-B.wav처럼 같은 번호의 두 파일을 비교하세요.\n"
        "12쌍 모두 재생 시작점과 음량을 맞췄습니다. 쌍 안에서 볼륨을 바꾸지 마세요.\n"
        "선호 A/B/tie, 확신 1~3, 짧은 메모를 번호별로 남기세요.\n"
        "아이폰 청취는 참고용입니다. 최종 판정은 평소 모니터링 환경에서 합니다.\n"
        "REAPER에서는 빈 프로젝트에서 listen.lua를 실행하지만 컨트롤러 실호스트 검증은 대기 중입니다.\n"
        "소스 네 개는 전체 곡의 발췌입니다. 서로 다른 악기의 단독 스템을 검증한 것은 아닙니다.\n"
        "두 DAW 호환성과 최종 청취 승인은 미완료입니다. 이 팩은 후보를 자동 채택하지 않습니다.\n",
        encoding="utf-8")
    # Only anonymous public files travel in the preview; never include key.json.
    archive_public_session(session.root, args.out / "YinYeng-listening-preview.zip")
    print(json.dumps({"numeric_gates": gates, "pairs": len(records),
                      "preview": str(args.out / "YinYeng-listening-preview.zip")}, indent=2))


if __name__ == "__main__":
    main()
