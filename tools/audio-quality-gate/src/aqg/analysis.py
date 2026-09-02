from __future__ import annotations

import math
from pathlib import Path
from typing import Any

from .errors import AnalysisError
from .wavfile import read_float32_wav


def _rms(values: list[float]) -> float:
    if not values:
        return 0.0
    return math.sqrt(math.fsum(value * value for value in values) / len(values))


def _peak(values: list[float]) -> float:
    return max((abs(value) for value in values), default=0.0)


def _tone_magnitude(
    signal: list[float], start: int, count: int, frequency_hz: float, sample_rate: float
) -> float:
    if count <= 0 or start < 0 or start + count > len(signal):
        raise AnalysisError("invalid Goertzel analysis window")
    omega = 2.0 * math.pi * frequency_hz / sample_rate
    coefficient = 2.0 * math.cos(omega)
    s1 = 0.0
    s2 = 0.0
    for value in signal[start : start + count]:
        s0 = value + coefficient * s1 - s2
        s2 = s1
        s1 = s0
    real = s1 - s2 * math.cos(omega)
    imag = s2 * math.sin(omega)
    return math.sqrt(max(0.0, real * real + imag * imag)) / count


def _dry_fixture(case: dict[str, Any], frames: int, sample_rate: float) -> list[float] | None:
    fixture = case.get("fixture")
    amplitude = float(case.get("amplitude", 1.0))
    frequency = float(case.get("frequency_hz", 0.0))
    if fixture == "silence":
        return [0.0] * frames
    if fixture == "sine":
        return [
            amplitude * math.sin(2.0 * math.pi * frequency * index / sample_rate)
            for index in range(frames)
        ]
    if fixture == "decaying_sine":
        decay = float(case.get("decay_per_duration", 3.0))
        return [
            amplitude
            * math.exp(-decay * index / max(frames, 1))
            * math.sin(2.0 * math.pi * frequency * index / sample_rate)
            for index in range(frames)
        ]
    return None


def analyze_case(case: dict[str, Any], wav_path: str | Path) -> dict[str, float | bool | int]:
    wav = read_float32_wav(wav_path)
    expected_rate = int(case["sample_rate"])
    expected_frames = int(case["duration_samples"])
    if wav.sample_rate != expected_rate:
        raise AnalysisError(f"sample-rate mismatch: expected {expected_rate}, got {wav.sample_rate}")
    if wav.frames != expected_frames:
        raise AnalysisError(f"frame-count mismatch: expected {expected_frames}, got {wav.frames}")

    # Analyze all channels and aggregate
    all_finite = True
    total_non_finite = 0
    all_peaks: list[float] = []
    all_rms: list[float] = []
    all_dc: list[float] = []
    for channel_samples in wav.samples:
        channel = list(channel_samples)
        finite_vals = [v for v in channel if math.isfinite(v)]
        non_finite = len(channel) - len(finite_vals)
        total_non_finite += non_finite
        if non_finite:
            all_finite = False
        all_peaks.append(_peak(finite_vals))
        all_rms.append(_rms(finite_vals))
        all_dc.append(math.fsum(finite_vals) / len(finite_vals) if finite_vals else 0.0)

    # Use first channel for detailed harmonic/transient analysis (matches existing behavior)
    signal = list(wav.samples[0])
    finite_values = [value for value in signal if math.isfinite(value)]
    metrics: dict[str, float | bool | int] = {
        "samples.finite": all_finite,
        "samples.non_finite_count": total_non_finite,
        "samples.channels": wav.channels,
        "amplitude.peak": max(all_peaks) if all_peaks else 0.0,
        "amplitude.rms": math.sqrt(math.fsum(r * r for r in all_rms) / len(all_rms)) if all_rms else 0.0,
        "amplitude.dc": max(abs(d) for d in all_dc) if all_dc else 0.0,
    }
    if not all_finite:
        return metrics

    warmup = int(case.get("warmup_samples", 0))
    analysis_count = len(signal) - warmup
    frequency = float(case.get("frequency_hz", 0.0))
    if frequency > 0.0 and analysis_count > 0:
        harmonics = {
            order: _tone_magnitude(signal, warmup, analysis_count, frequency * order, wav.sample_rate)
            for order in range(1, 8)
            if frequency * order < wav.sample_rate * 0.5
        }
        for order, value in harmonics.items():
            metrics[f"harmonics.h{order}"] = value
        h2 = harmonics.get(2, 0.0)
        h3 = harmonics.get(3, 0.0)
        metrics["harmonics.h3_over_h2"] = h3 / max(h2, 1.0e-12)
        metrics["harmonics.h2_over_h3"] = h2 / max(h3, 1.0e-12)
        harmonic_energy = math.fsum(value * value for order, value in harmonics.items() if order >= 2)
        metrics["harmonics.density_h2_h7"] = math.sqrt(harmonic_energy) / max(
            harmonics.get(1, 0.0), 1.0e-12
        )

    dry = _dry_fixture(case, len(signal), wav.sample_rate)
    if dry is not None:
        residual = [wet - source for wet, source in zip(signal, dry, strict=True)]
        metrics["residual.rms"] = _rms(residual[warmup:])
        if case.get("fixture") == "decaying_sine":
            attack_count = int(case.get("attack_samples", 256))
            sustain_start = int(case.get("sustain_start", len(signal) // 2))
            sustain_count = int(case.get("sustain_samples", len(signal) - sustain_start))
            attack_dry = dry[:attack_count]
            attack_residual = residual[:attack_count]
            sustain_dry = dry[sustain_start : sustain_start + sustain_count]
            sustain_residual = residual[sustain_start : sustain_start + sustain_count]
            attack_density = _rms(attack_residual) / max(_rms(attack_dry), 1.0e-12)
            sustain_density = _rms(sustain_residual) / max(_rms(sustain_dry), 1.0e-12)
            metrics["transient.attack_peak_ratio"] = _peak(signal[:attack_count]) / max(
                _peak(attack_dry), 1.0e-12
            )
            metrics["transient.attack_density"] = attack_density
            metrics["transient.sustain_density"] = sustain_density
            metrics["transient.attack_density_over_sustain_density"] = attack_density / max(
                sustain_density, 1.0e-12
            )
    return metrics
