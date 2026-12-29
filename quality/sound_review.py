#!/usr/bin/env python3
from __future__ import annotations

import argparse
import csv
from datetime import date
from fractions import Fraction
import hashlib
import json
import math
from pathlib import Path
import re
import statistics
import subprocess
import sys
import shutil
from typing import NamedTuple


PROJECT_ROOT = Path(__file__).resolve().parents[1]
AQG_SRC = PROJECT_ROOT / "tools" / "audio-quality-gate" / "src"
SAFE_SOURCE_LABEL = re.compile(r"^[A-Za-z0-9_-]+$")


class RealSource(NamedTuple):
    label: str
    start_seconds: float
    duration_seconds: float
    path: Path

def rms(values: list[float]) -> float:
    if not values:
        return 0.0
    return math.sqrt(math.fsum(value * value for value in values) / len(values))


def rms_channels(channels: list[list[float]]) -> float:
    sample_count = sum(len(channel) for channel in channels)
    if sample_count == 0:
        return 0.0
    energy = math.fsum(value * value for channel in channels for value in channel)
    return math.sqrt(energy / sample_count)


def loudness_match(
    dry: list[float], wet: list[float], *, max_gain_db: float = 12.0
) -> tuple[list[float], float]:
    if len(dry) != len(wet):
        raise ValueError("dry and wet signals must contain the same number of samples")
    dry_rms = rms(dry)
    wet_rms = rms(wet)
    if dry_rms <= 1.0e-12 or wet_rms <= 1.0e-12:
        return list(wet), 0.0
    requested_db = 20.0 * math.log10(dry_rms / wet_rms)
    gain_db = max(-max_gain_db, min(max_gain_db, requested_db))
    gain = 10.0 ** (gain_db / 20.0)
    return [value * gain for value in wet], gain_db


def loudness_match_channels(
    dry: list[list[float]], wet: list[list[float]], *, max_gain_db: float = 12.0
) -> tuple[list[list[float]], float]:
    if not dry or len(dry) != len(wet):
        raise ValueError("dry and wet signals must have the same channel count")
    if any(len(dry_channel) != len(wet_channel) for dry_channel, wet_channel in zip(dry, wet)):
        raise ValueError("dry and wet channels must have matching sample counts")
    dry_rms = rms_channels(dry)
    wet_rms = rms_channels(wet)
    if dry_rms <= 1.0e-12 or wet_rms <= 1.0e-12:
        return [list(channel) for channel in wet], 0.0
    requested_db = 20.0 * math.log10(dry_rms / wet_rms)
    gain_db = max(-max_gain_db, min(max_gain_db, requested_db))
    gain = 10.0 ** (gain_db / 20.0)
    return [[value * gain for value in channel] for channel in wet], gain_db


def parse_real_source_spec(value: str) -> RealSource:
    parts = value.split("|", 3)
    if len(parts) != 4:
        raise ValueError("real source must be label|start_seconds|duration_seconds|path")
    label, start_text, duration_text, path_text = parts
    if not SAFE_SOURCE_LABEL.fullmatch(label):
        raise ValueError(f"unsafe real-source label: {label!r}")
    start_seconds = float(start_text)
    duration_seconds = float(duration_text)
    if not math.isfinite(start_seconds) or start_seconds < 0.0:
        raise ValueError("real-source start must be finite and non-negative")
    if not math.isfinite(duration_seconds) or not 1.0 <= duration_seconds <= 30.0:
        raise ValueError("real-source duration must be between 1 and 30 seconds")
    if not path_text:
        raise ValueError("real-source path is empty")
    return RealSource(label, start_seconds, duration_seconds, Path(path_text).expanduser())


def fold_frequency(frequency_hz: float, sample_rate: float) -> float:
    if sample_rate <= 0.0:
        raise ValueError("sample rate must be positive")
    folded = abs(frequency_hz) % sample_rate
    return sample_rate - folded if folded > sample_rate * 0.5 else folded


# 7-term Blackman-Harris: peak sidelobes below -169 dB, so a non-coherent
# segment does not leak the fundamental into harmonic or intermod bins.
_BLACKMAN_HARRIS = (
    0.27105140069342, -0.43329793923448, 0.21812299954311,
    -0.06592544638803, 0.01081174209837, -0.00077658482522,
    0.00001388721735,
)
_MAX_COHERENT_PERIOD = 262144


def _coherent_period(sample_rate: float, frequencies: tuple[float, ...]) -> int:
    """Samples in one exact common period, or 0 when the tones are not rational."""
    period = 1
    for frequency_hz in frequencies:
        ratio = Fraction(frequency_hz).limit_denominator(1_000_000) / Fraction(sample_rate)
        if abs(float(ratio) - frequency_hz / sample_rate) > 1e-12:
            return 0
        period = math.lcm(period, ratio.denominator)
        if period > _MAX_COHERENT_PERIOD:
            return 0
    return period


def _analysis_window(
    signal: list[float], sample_rate: float, frequencies: tuple[float, ...]
) -> tuple[list[float], float]:
    """Trim to whole common periods when exact; otherwise apply Blackman-Harris."""
    period = _coherent_period(sample_rate, frequencies)
    if period and len(signal) >= period:
        count = len(signal) // period * period
        samples = [float(value) for value in signal[:count]]
        return samples, float(count)
    count = len(signal)
    if count == 0:
        return [], 0.0
    if count == 1:
        return [float(signal[0])], 1.0
    denominator = count - 1
    windowed: list[float] = []
    weight_sum = 0.0
    for index, value in enumerate(signal):
        angle = 2.0 * math.pi * index / denominator
        weight = math.fsum(
            coefficient * math.cos(angle * order)
            for order, coefficient in enumerate(_BLACKMAN_HARRIS)
        )
        weight_sum += weight
        windowed.append(float(value) * weight)
    return windowed, weight_sum


def _windowed_tone_magnitude(
    samples: list[float], weight_sum: float, sample_rate: float, frequency_hz: float
) -> float:
    if not samples or weight_sum <= 0.0:
        return 0.0
    angular = 2.0 * math.pi * frequency_hz / sample_rate
    sine = math.fsum(value * math.sin(angular * index) for index, value in enumerate(samples))
    cosine = math.fsum(value * math.cos(angular * index) for index, value in enumerate(samples))
    return 2.0 * math.hypot(sine, cosine) / weight_sum


def analyse_tone(
    signal: list[float], sample_rate: float, frequency_hz: float,
    *, harmonic_limit: int | None = None,
) -> dict[str, float]:
    if frequency_hz <= 0.0 or frequency_hz >= sample_rate * 0.5:
        raise ValueError("fundamental must be between zero and Nyquist")
    samples, weight_sum = _analysis_window(signal, sample_rate, (frequency_hz,))
    fundamental = _windowed_tone_magnitude(samples, weight_sum, sample_rate, frequency_hz)
    if harmonic_limit is None:
        # Up to 64th order or Nyquist: high-order even terms are real harmonics,
        # not floor, and dropping them understated YANG's THD.
        harmonic_limit = min(64, int(math.floor(sample_rate * 0.5 / frequency_hz)))
    harmonic_energy = 0.0
    shorter_energy = 0.0
    for order in range(2, harmonic_limit + 1):
        harmonic_hz = frequency_hz * order
        if harmonic_hz >= sample_rate * 0.5:
            break
        magnitude = _windowed_tone_magnitude(samples, weight_sum, sample_rate, harmonic_hz)
        harmonic_energy += magnitude * magnitude
        shorter_energy += (order * order / 4.0) * magnitude * magnitude
    thd_ratio = math.sqrt(harmonic_energy) / max(fundamental, 1.0e-12)
    shorter_ratio = math.sqrt(shorter_energy) / max(fundamental, 1.0e-12)
    return {
        "fundamental": fundamental,
        "thd_ratio": thd_ratio,
        "thd_db": 20.0 * math.log10(max(thd_ratio, 1.0e-12)),
        # Shorter 1950 weighting (n^2/4) tracks perceived harshness better than
        # plain THD because it weighs high orders more heavily.
        "shorter_thd_ratio": shorter_ratio,
        "shorter_thd_db": 20.0 * math.log10(max(shorter_ratio, 1.0e-12)),
    }


def analyse_alias(
    signal: list[float], sample_rate: float, frequency_hz: float, *, harmonic_limit: int = 32
) -> dict[str, float]:
    if frequency_hz <= 0.0 or frequency_hz >= sample_rate * 0.5:
        raise ValueError("fundamental must be between zero and Nyquist")
    samples, weight_sum = _analysis_window(signal, sample_rate, (frequency_hz,))
    fundamental = _windowed_tone_magnitude(samples, weight_sum, sample_rate, frequency_hz)
    alias_energy = 0.0
    measured: set[float] = set()
    # Exclude every legitimate in-band harmonic, not only the first
    # ``harmonic_limit`` orders. A high-order folded component can land on a
    # real H10+ bin and must not be counted as alias energy just because the
    # measurement's alias scan is wider than the old H1-H9 report.
    in_band = set()
    order = 1
    while frequency_hz * order < sample_rate * 0.5:
        in_band.add(round(frequency_hz * order, 6))
        order += 1
    for order in range(2, harmonic_limit + 1):
        harmonic_hz = frequency_hz * order
        if harmonic_hz <= sample_rate * 0.5:
            continue
        alias_hz = fold_frequency(harmonic_hz, sample_rate)
        if alias_hz <= 0.0 or alias_hz >= sample_rate * 0.5:
            continue
        key = round(alias_hz, 6)
        if key in measured or any(abs(alias_hz - candidate) < 1.0 for candidate in in_band):
            continue
        measured.add(key)
        magnitude = _windowed_tone_magnitude(samples, weight_sum, sample_rate, alias_hz)
        alias_energy += magnitude * magnitude
    alias_ratio = math.sqrt(alias_energy) / max(fundamental, 1.0e-12)
    return {
        "fundamental": fundamental,
        "alias_ratio": alias_ratio,
        "alias_db": 20.0 * math.log10(max(alias_ratio, 1.0e-12)),
    }


def analyse_imd(
    signal: list[float], sample_rate: float, frequency1_hz: float, frequency2_hz: float
) -> dict[str, float]:
    nyquist = sample_rate * 0.5
    if not (0.0 < frequency1_hz < nyquist and 0.0 < frequency2_hz < nyquist):
        raise ValueError("input tones must be between zero and Nyquist")
    if frequency1_hz == frequency2_hz:
        raise ValueError("input tones must differ")
    samples, weight_sum = _analysis_window(signal, sample_rate, (frequency1_hz, frequency2_hz))
    input1 = _windowed_tone_magnitude(samples, weight_sum, sample_rate, frequency1_hz)
    input2 = _windowed_tone_magnitude(samples, weight_sum, sample_rate, frequency2_hz)
    candidates = (
        abs(frequency2_hz - frequency1_hz),
        abs(2.0 * frequency1_hz - frequency2_hz),
        abs(2.0 * frequency2_hz - frequency1_hz),
    )
    product_energy = 0.0
    measured: set[float] = set()
    for product_hz in candidates:
        product_hz = fold_frequency(product_hz, sample_rate)
        if product_hz <= 0.0 or product_hz >= nyquist:
            continue
        if min(abs(product_hz - frequency1_hz), abs(product_hz - frequency2_hz)) < 1.0:
            continue
        key = round(product_hz, 6)
        if key in measured:
            continue
        measured.add(key)
        magnitude = _windowed_tone_magnitude(samples, weight_sum, sample_rate, product_hz)
        product_energy += magnitude * magnitude
    reference = math.hypot(input1, input2)
    imd_ratio = math.sqrt(product_energy) / max(reference, 1.0e-12)
    return {
        "input_reference": reference,
        "imd_ratio": imd_ratio,
        "imd_db": 20.0 * math.log10(max(imd_ratio, 1.0e-12)),
    }


def _wav_helpers():
    if str(AQG_SRC) not in sys.path:
        sys.path.insert(0, str(AQG_SRC))
    from aqg.wavfile import read_float32_wav, write_float32_wav

    return read_float32_wav, write_float32_wav


def _render(
    renderer: Path,
    output: Path,
    fixture: str,
    *,
    sample_rate: int = 48_000,
    duration_samples: int = 16_384,
    frequency_hz: float = 0.0,
    frequency2_hz: float = 0.0,
    amplitude: float = 1.0,
    yin: float = 0.0,
    yang: float = 0.0,
    quality: int = 2,
) -> None:
    command = [
        str(renderer),
        "--output", str(output),
        "--fixture", fixture,
        "--sample-rate", str(sample_rate),
        "--duration-samples", str(duration_samples),
        "--block-pattern", "64,127,256",
        "--frequency-hz", str(frequency_hz),
        "--frequency2-hz", str(frequency2_hz),
        "--amplitude", str(amplitude),
        "--yin", str(yin),
        "--yang", str(yang),
        "--input-db", "0",
        "--mix", "1",
        "--output-db", "0",
        "--auto-gain", "false",
        "--bypass", "false",
        "--quality", str(quality),
    ]
    completed = subprocess.run(command, text=True, capture_output=True, timeout=60, check=False)
    if completed.returncode != 0:
        raise RuntimeError(
            f"renderer failed for {fixture}: {completed.stderr.strip() or completed.stdout.strip()}"
        )


def _render_input(
    renderer: Path,
    output: Path,
    input_path: Path,
    *,
    yin: float,
    yang: float,
    quality: int = 2,
) -> None:
    command = [
        str(renderer),
        "--output", str(output),
        "--input", str(input_path),
        "--block-pattern", "64,127,256",
        "--yin", str(yin),
        "--yang", str(yang),
        "--input-db", "0",
        "--mix", "1",
        "--output-db", "0",
        "--auto-gain", "false",
        "--bypass", "false",
        "--quality", str(quality),
    ]
    completed = subprocess.run(command, text=True, capture_output=True, timeout=60, check=False)
    if completed.returncode != 0:
        raise RuntimeError(
            f"renderer failed for input {input_path}: "
            f"{completed.stderr.strip() or completed.stdout.strip()}"
        )


def _read_mono(path: Path) -> tuple[int, list[float]]:
    sample_rate, channels = _read_audio(path)
    if len(channels) != 1:
        raise RuntimeError(f"expected mono review render, got {len(channels)} channels: {path}")
    return sample_rate, channels[0]


def _read_audio(path: Path) -> tuple[int, list[list[float]]]:
    read_float32_wav, _ = _wav_helpers()
    wav = read_float32_wav(path)
    if wav.channels not in (1, 2):
        raise RuntimeError(f"expected mono or stereo review render, got {wav.channels}: {path}")
    return wav.sample_rate, [list(channel) for channel in wav.samples]


def _db_ratio(numerator: float, denominator: float) -> float:
    return 20.0 * math.log10(max(numerator, 1.0e-12) / max(denominator, 1.0e-12))


def _write_csv(path: Path, rows: list[dict[str, object]]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0]), lineterminator="\n")
        writer.writeheader()
        writer.writerows(rows)


def _create_listening_pack(renderer: Path, output_dir: Path) -> list[dict[str, object]]:
    _, write_float32_wav = _wav_helpers()
    fixtures = ("vocal", "kick", "snare", "drumbus")
    characters = {
        "yin": (0.8, 0.0),
        "yang": (0.0, 0.8),
        "balanced": (0.7, 0.5),
    }
    records: list[dict[str, object]] = []
    render_root = output_dir / ".work-listening"
    for fixture in fixtures:
        dry_path = render_root / f"{fixture}-dry.wav"
        _render(renderer, dry_path, fixture, yin=0.0, yang=0.0, quality=2)
        sample_rate, dry = _read_mono(dry_path)
        matched_signals: dict[str, list[float]] = {}
        gains: dict[str, float] = {}
        for character, (yin, yang) in characters.items():
            wet_path = render_root / f"{fixture}-{character}.wav"
            _render(renderer, wet_path, fixture, yin=yin, yang=yang, quality=2)
            wet_rate, wet = _read_mono(wet_path)
            if wet_rate != sample_rate or len(wet) != len(dry):
                raise RuntimeError(f"render layout mismatch for {fixture}/{character}")
            analysis_start = min(4096, len(dry) // 4)
            _, gain_db = loudness_match(dry[analysis_start:], wet[analysis_start:])
            gain = 10.0 ** (gain_db / 20.0)
            matched_signals[character] = [value * gain for value in wet]
            gains[character] = gain_db

        peak = max(
            [abs(value) for value in dry]
            + [abs(value) for signal in matched_signals.values() for value in signal]
            + [1.0e-12]
        )
        safety_scale = min(1.0, 0.95 / peak)
        fixture_root = output_dir / "listening" / fixture
        scaled_dry = [value * safety_scale for value in dry]
        write_float32_wav(fixture_root / "A-dry.wav", sample_rate, [scaled_dry])
        for character, signal in matched_signals.items():
            scaled_wet = [value * safety_scale for value in signal]
            write_float32_wav(fixture_root / f"B-{character}-matched.wav", sample_rate, [scaled_wet])
            analysis_start = min(4096, len(signal) // 4)
            mismatch_db = _db_ratio(rms(scaled_wet[analysis_start:]), rms(scaled_dry[analysis_start:]))
            records.append(
                {
                    "fixture": fixture,
                    "character": character,
                    "match_gain_db": round(gains[character], 6),
                    "post_match_difference_db": round(mismatch_db, 9),
                    "safety_scale": round(safety_scale, 9),
                }
            )
    return records


def _file_sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        while chunk := stream.read(1024 * 1024):
            digest.update(chunk)
    return digest.hexdigest()


def _decode_excerpt(ffmpeg: str, source: RealSource, output: Path) -> None:
    if not source.path.is_file():
        raise RuntimeError(f"real source is missing: {source.path}")
    output.parent.mkdir(parents=True, exist_ok=True)
    command = [
        ffmpeg,
        "-v", "error",
        "-y",
        "-ss", str(source.start_seconds),
        "-t", str(source.duration_seconds),
        "-i", str(source.path),
        "-map", "0:a:0",
        "-map_metadata", "-1",
        "-ar", "48000",
        "-ac", "2",
        "-c:a", "pcm_f32le",
        str(output),
    ]
    completed = subprocess.run(command, text=True, capture_output=True, timeout=60, check=False)
    if completed.returncode != 0:
        raise RuntimeError(
            f"ffmpeg failed for {source.path.name}: "
            f"{completed.stderr.strip() or completed.stdout.strip()}"
        )


def _create_real_listening_pack(
    renderer: Path,
    output_dir: Path,
    sources: list[RealSource],
    ffmpeg: str,
) -> list[dict[str, object]]:
    _, write_float32_wav = _wav_helpers()
    characters = {
        "yin": (0.8, 0.0),
        "yang": (0.0, 0.8),
        "balanced": (0.7, 0.5),
    }
    records: list[dict[str, object]] = []
    work = output_dir / ".work-real"
    for source in sources:
        decoded = work / f"{source.label}-decoded.wav"
        _decode_excerpt(ffmpeg, source, decoded)
        dry_path = work / f"{source.label}-dry.wav"
        _render_input(renderer, dry_path, decoded, yin=0.0, yang=0.0)
        sample_rate, dry = _read_audio(dry_path)
        analysis_start = min(4096, len(dry[0]) // 4)
        matched_signals: dict[str, list[list[float]]] = {}
        gains: dict[str, float] = {}
        for character, (yin, yang) in characters.items():
            wet_path = work / f"{source.label}-{character}.wav"
            _render_input(renderer, wet_path, decoded, yin=yin, yang=yang)
            wet_rate, wet = _read_audio(wet_path)
            if wet_rate != sample_rate or len(wet) != len(dry):
                raise RuntimeError(f"real-source render layout mismatch for {source.label}/{character}")
            _, gain_db = loudness_match_channels(
                [channel[analysis_start:] for channel in dry],
                [channel[analysis_start:] for channel in wet],
            )
            gain = 10.0 ** (gain_db / 20.0)
            matched_signals[character] = [
                [value * gain for value in channel]
                for channel in wet
            ]
            gains[character] = gain_db

        peak = max(
            max(abs(value) for channel in dry for value in channel),
            max(
                abs(value)
                for signal in matched_signals.values()
                for channel in signal
                for value in channel
            ),
            1.0e-12,
        )
        safety_scale = min(1.0, 0.95 / peak)
        destination = output_dir / "real-listening" / source.label
        scaled_dry = [[value * safety_scale for value in channel] for channel in dry]
        write_float32_wav(destination / "A-dry.wav", sample_rate, scaled_dry)
        source_sha256 = _file_sha256(source.path)
        for character, signal in matched_signals.items():
            scaled_wet = [
                [value * safety_scale for value in channel]
                for channel in signal
            ]
            write_float32_wav(destination / f"B-{character}-matched.wav", sample_rate, scaled_wet)
            mismatch_db = _db_ratio(
                rms_channels([channel[analysis_start:] for channel in scaled_wet]),
                rms_channels([channel[analysis_start:] for channel in scaled_dry]),
            )
            records.append(
                {
                    "label": source.label,
                    "source_basename": source.path.name,
                    "source_sha256": source_sha256,
                    "start_seconds": source.start_seconds,
                    "duration_seconds": source.duration_seconds,
                    "character": character,
                    "match_gain_db": round(gains[character], 6),
                    "post_match_difference_db": round(mismatch_db, 9),
                    "safety_scale": round(safety_scale, 9),
                }
            )
    return records


def _measure_tones(renderer: Path, output_dir: Path) -> list[dict[str, object]]:
    characters = {
        "yin": (1.0, 0.0),
        "yang": (0.0, 1.0),
        "balanced": (0.7, 0.5),
    }
    frequencies = (78.125, 218.75, 375.0, 1000.0, 3000.0, 6000.0, 10_000.0, 14_000.0)
    amplitudes = (0.1, 0.4, 0.8)
    rows: list[dict[str, object]] = []
    work = output_dir / ".work-tones"
    for character, (yin, yang) in characters.items():
        for quality in (0, 1, 2):
            for frequency in frequencies:
                for amplitude in amplitudes:
                    name = f"{character}-q{quality}-{frequency:g}-{amplitude:g}.wav"
                    path = work / name
                    _render(
                        renderer,
                        path,
                        "sine",
                        frequency_hz=frequency,
                        amplitude=amplitude,
                        yin=yin,
                        yang=yang,
                        quality=quality,
                    )
                    sample_rate, signal = _read_mono(path)
                    analysed = signal[4096:]
                    tone = analyse_tone(analysed, sample_rate, frequency)
                    alias = analyse_alias(analysed, sample_rate, frequency)
                    rows.append(
                        {
                            "character": character,
                            "quality": quality,
                            "frequency_hz": frequency,
                            "input_amplitude": amplitude,
                            "output_rms": round(rms(analysed), 9),
                            "output_peak": round(max(abs(value) for value in analysed), 9),
                            "thd_ratio": round(tone["thd_ratio"], 9),
                            "thd_db": round(tone["thd_db"], 6),
                            "folded_harmonic_ratio": round(alias["alias_ratio"], 9),
                            "folded_harmonic_db": round(alias["alias_db"], 6),
                        }
                    )
    return rows


def _measure_imd(renderer: Path, output_dir: Path) -> list[dict[str, object]]:
    characters = {
        "yin": (1.0, 0.0),
        "yang": (0.0, 1.0),
        "balanced": (0.7, 0.5),
    }
    pairs = ((60.0, 7000.0, 0.25), (18_000.0, 19_000.0, 0.4))
    rows: list[dict[str, object]] = []
    work = output_dir / ".work-imd"
    for character, (yin, yang) in characters.items():
        for quality in (0, 1, 2):
            for frequency1, frequency2, amplitude in pairs:
                path = work / f"{character}-q{quality}-{frequency1:g}-{frequency2:g}.wav"
                _render(
                    renderer,
                    path,
                    "two_tone",
                    frequency_hz=frequency1,
                    frequency2_hz=frequency2,
                    amplitude=amplitude,
                    yin=yin,
                    yang=yang,
                    quality=quality,
                )
                sample_rate, signal = _read_mono(path)
                analysed = signal[4096:]
                metrics = analyse_imd(analysed, sample_rate, frequency1, frequency2)
                rows.append(
                    {
                        "character": character,
                        "quality": quality,
                        "frequency1_hz": frequency1,
                        "frequency2_hz": frequency2,
                        "per_tone_amplitude": amplitude,
                        "imd_ratio": round(metrics["imd_ratio"], 9),
                        "imd_db": round(metrics["imd_db"], 6),
                    }
                )
    return rows


def _quality_name(value: int) -> str:
    return ("Eco", "Normal", "High")[value]


def _write_report(
    output_dir: Path,
    renderer: Path,
    configuration: str,
    listening: list[dict[str, object]],
    tones: list[dict[str, object]],
    imd: list[dict[str, object]],
    real_listening: list[dict[str, object]],
    has_aqg_report: bool,
) -> None:
    high_frequency = [row for row in tones if float(row["frequency_hz"]) >= 6000.0]
    worst_alias_by_quality = {
        quality: max(
            float(row["folded_harmonic_db"])
            for row in high_frequency
            if int(row["quality"]) == quality
        )
        for quality in (0, 1, 2)
    }
    maximum_peak = max(float(row["output_peak"]) for row in tones)
    programme_imd = max(
        float(row["imd_db"])
        for row in imd
        if float(row["frequency1_hz"]) == 60.0
    )
    ultrasonic_imd = max(
        float(row["imd_db"])
        for row in imd
        if float(row["frequency1_hz"]) == 18_000.0
    )
    lines = [
        "# YinYeng sound-quality review",
        "",
        f"Date: {date.today().isoformat()}",
        f"Renderer: `{renderer}`",
        f"Configuration: {configuration}",
        "",
        "## Evidence boundary",
        "",
        "This pack uses deterministic synthetic mono fixtures plus selected stereo excerpts from the local Music folder. It proves repeatable offline behavior through the plug-in processor path; it does not prove DAW loading or subjective listening quality until a human auditions the files.",
        "",
        "## Objective assessment",
        "",
        "Normal and High have the worst measured high-frequency folded harmonic at "
        f"{worst_alias_by_quality[1]:.2f} dB and {worst_alias_by_quality[2]:.2f} dB, while Eco reaches {worst_alias_by_quality[0]:.2f} dB under hot synthetic tones. "
        f"The 60 Hz + 7 kHz IMD case peaks at {programme_imd:.2f} dB, but the deliberately severe 18/19 kHz pair reaches {ultrasonic_imd:.2f} dB. "
        f"With Auto Gain disabled, the sweep reaches {maximum_peak:.2f} peak, so output headroom remains a user-facing concern. "
        "These measurements do not establish that CTest or AQG passed. Consult their separate reports. RMS matching is not an integrated-loudness measurement; host behavior and listening preference remain unverified.",
        "",
        "## Loudness-matched A/B pack",
        "",
        "Each fixture contains one High-quality dry reference and three processed alternatives. Matching uses post-warm-up RMS; all four files then receive one shared peak-safety scale.",
        "",
        "| Fixture | Character | Match gain (dB) | Residual mismatch (dB) |",
        "|---|---:|---:|---:|",
    ]
    for row in listening:
        lines.append(
            f"| {row['fixture']} | {row['character']} | {float(row['match_gain_db']):.3f} | {float(row['post_match_difference_db']):.6f} |"
        )
    if real_listening:
        lines += [
            "",
            "## Real-source stereo A/B pack",
            "",
            "The source files were read without modification. Only bounded excerpts were decoded into the review pack; absolute source paths are intentionally omitted.",
            "",
            "| Source label | Source file | Character | Match gain (dB) | Residual mismatch (dB) |",
            "|---|---|---:|---:|---:|",
        ]
        for row in real_listening:
            lines.append(
                f"| {row['label']} | {row['source_basename']} | {row['character']} | "
                f"{float(row['match_gain_db']):.3f} | {float(row['post_match_difference_db']):.6f} |"
            )
    lines += [
        "",
        "## Tone sweep summary",
        "",
        "THD is the intended harmonic character here, so lower is not automatically better. Folded-harmonic level is an alias-risk estimate; more-negative values are cleaner.",
        "",
        "| Character | Quality | Median THD (dB) | Worst HF folded harmonic (dB) |",
        "|---|---:|---:|---:|",
    ]
    for character in ("yin", "yang", "balanced"):
        for quality in (0, 1, 2):
            selected = [
                row for row in tones
                if row["character"] == character and int(row["quality"]) == quality
            ]
            alias_selected = [
                row for row in high_frequency
                if row["character"] == character and int(row["quality"]) == quality
            ]
            median_thd = statistics.median(float(row["thd_db"]) for row in selected)
            worst_alias = max(float(row["folded_harmonic_db"]) for row in alias_selected)
            lines.append(
                f"| {character} | {_quality_name(quality)} | {median_thd:.2f} | {worst_alias:.2f} |"
            )
    improvements: list[float] = []
    for eco in high_frequency:
        if int(eco["quality"]) != 0:
            continue
        matching = next(
            row for row in high_frequency
            if int(row["quality"]) == 2
            and row["character"] == eco["character"]
            and row["frequency_hz"] == eco["frequency_hz"]
            and row["input_amplitude"] == eco["input_amplitude"]
        )
        improvements.append(float(eco["folded_harmonic_db"]) - float(matching["folded_harmonic_db"]))
    lines += [
        "",
        f"Across matched 6–14 kHz cases, High improves the median folded-harmonic estimate over Eco by {statistics.median(improvements):.2f} dB (positive means cleaner).",
        "",
        "## IMD summary",
        "",
        "The table reports the strongest measured case per character and quality. IMD is also partly intentional in a nonlinear colour processor; compare modes and levels rather than treating it as a transparent-device pass/fail.",
        "",
        "| Character | Quality | Worst IMD (dB) |",
        "|---|---:|---:|",
    ]
    for character in ("yin", "yang", "balanced"):
        for quality in (0, 1, 2):
            selected = [
                float(row["imd_db"])
                for row in imd
                if row["character"] == character and int(row["quality"]) == quality
            ]
            lines.append(f"| {character} | {_quality_name(quality)} | {max(selected):.2f} |")
    lines += [
        "",
        "## Files",
        "",
        "- `listening/`: loudness-matched WAV pairs",
        "- `tone-sweep.csv`: per-case THD and folded-harmonic measurements",
        "- `imd.csv`: two-tone intermodulation measurements",
        "- `listening-match.csv`: exact A/B gain and mismatch values",
        "- `real-listening/`: stereo excerpts from selected Music-folder sources",
        "- `real-listening-match.csv`: source hashes, excerpt bounds, and exact A/B matching",
        "- `manifest.json`: SHA-256 inventory of deliverable files",
    ]
    if has_aqg_report:
        lines.append("- `AQG-report.md`: canonical core quality-gate summary")
    lines.append("")
    (output_dir / "REPORT.md").write_text("\n".join(lines), encoding="utf-8")


def _write_manifest(output_dir: Path) -> None:
    files = []
    for path in sorted(output_dir.rglob("*")):
        if (not path.is_file() or path.name == "manifest.json"
                or any(part.startswith(".work-") for part in path.parts)):
            continue
        payload = path.read_bytes()
        files.append(
            {
                "path": path.relative_to(output_dir).as_posix(),
                "bytes": len(payload),
                "sha256": hashlib.sha256(payload).hexdigest(),
            }
        )
    (output_dir / "manifest.json").write_text(
        json.dumps({"files": files}, indent=2, sort_keys=True) + "\n", encoding="utf-8"
    )


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description="Build a repeatable YinYeng sound-review evidence pack")
    parser.add_argument("--renderer", required=True, type=Path)
    parser.add_argument("--output-dir", required=True, type=Path, help="new directory for this run")
    parser.add_argument("--configuration", default="unspecified local build")
    parser.add_argument("--aqg-report", type=Path)
    parser.add_argument(
        "--real-source",
        action="append",
        default=[],
        help="repeatable label|start_seconds|duration_seconds|path specification",
    )
    parser.add_argument("--ffmpeg", default=shutil.which("ffmpeg"))
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    renderer = args.renderer.expanduser().resolve()
    output_dir = args.output_dir.expanduser()
    if not renderer.is_file():
        print(f"sound-review: renderer is missing: {renderer}", file=sys.stderr)
        return 2
    try:
        real_sources = [parse_real_source_spec(value) for value in args.real_source]
        if real_sources and not args.ffmpeg:
            raise RuntimeError("ffmpeg is required for real-source excerpts")
        aqg_report = args.aqg_report.expanduser().resolve() if args.aqg_report is not None else None
        if aqg_report is not None and not aqg_report.is_file():
            raise RuntimeError(f"AQG report is missing: {aqg_report}")
        output_dir.mkdir(parents=True, exist_ok=False)
        output_dir = output_dir.resolve()
        listening = _create_listening_pack(renderer, output_dir)
        tones = _measure_tones(renderer, output_dir)
        imd = _measure_imd(renderer, output_dir)
        real_listening = (
            _create_real_listening_pack(renderer, output_dir, real_sources, args.ffmpeg)
            if real_sources else []
        )
        _write_csv(output_dir / "listening-match.csv", listening)
        _write_csv(output_dir / "tone-sweep.csv", tones)
        _write_csv(output_dir / "imd.csv", imd)
        if real_listening:
            _write_csv(output_dir / "real-listening-match.csv", real_listening)
        if aqg_report is not None:
            shutil.copyfile(aqg_report, output_dir / "AQG-report.md")
        _write_report(
            output_dir,
            renderer,
            args.configuration,
            listening,
            tones,
            imd,
            real_listening,
            args.aqg_report is not None,
        )
        for work_dir in (".work-listening", ".work-tones", ".work-imd", ".work-real"):
            shutil.rmtree(output_dir / work_dir, ignore_errors=True)
        _write_manifest(output_dir)
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as exc:
        print(f"sound-review: {exc}", file=sys.stderr)
        return 3
    print(output_dir)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
