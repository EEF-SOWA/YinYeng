#!/usr/bin/env python3
"""Find dropouts, discontinuities, and periodic phase drift in a WAV bounce.

Silence runs are frames where every channel is below 1e-4 for at least 64
samples. Clicks are measured per channel as sample-to-sample steps above
max(8 * p99.9(delta), 0.02).

The reference period is found by autocorrelation in its first 4096 samples.
The bounce is correlated with a periodic template over one analysis segment at
the start and end. Drift is the phase difference in samples, modulo the period;
a duplicated whole period is invisible to this check.
"""

import argparse
import array
import json
import math


SILENCE_LEVEL = 1e-4
SILENCE_MIN_SAMPLES = 64
DELTA_PERCENTILE = 0.999
DELTA_MULTIPLIER = 8.0
DELTA_FLOOR = 0.02
PERIOD_WINDOW = 4096
MAX_PERIOD = 2048
MAX_REPORTED_STEPS = 20
_LITTLE_ENDIAN = array.array("H", [1]).tobytes() == b"\x01\x00"


def _uint(data, offset, size):
    return int.from_bytes(data[offset : offset + size], "little")


def _array(raw, typecode):
    values = array.array(typecode)
    values.frombytes(raw)
    if not _LITTLE_ENDIAN:
        values.byteswap()
    return values


def read_wav(path):
    """Read packed 16/24-bit PCM or 32/64-bit IEEE-float WAV."""
    with open(path, "rb") as source:
        blob = source.read()
    if len(blob) < 12 or blob[:4] != b"RIFF" or blob[8:12] != b"WAVE":
        raise ValueError(f"{path}: not a RIFF/WAVE file")

    fmt = None
    data_chunks = []
    offset = 12
    while offset + 8 <= len(blob):
        chunk_id = blob[offset : offset + 4]
        size = _uint(blob, offset + 4, 4)
        start = offset + 8
        end = start + size
        if end > len(blob):
            raise ValueError(f"{path}: truncated {chunk_id!r} chunk")
        if chunk_id == b"fmt " and fmt is None:
            fmt = blob[start:end]
        elif chunk_id == b"data":
            data_chunks.append(blob[start:end])
        offset = end + (size & 1)

    if fmt is None or len(fmt) < 16:
        raise ValueError(f"{path}: missing fmt chunk")
    if not data_chunks:
        raise ValueError(f"{path}: missing data chunk")

    format_tag = _uint(fmt, 0, 2)
    channels = _uint(fmt, 2, 2)
    sample_rate = _uint(fmt, 4, 4)
    block_align = _uint(fmt, 12, 2)
    bits = _uint(fmt, 14, 2)
    if format_tag == 0xFFFE:
        if len(fmt) < 40:
            raise ValueError(f"{path}: truncated extensible fmt chunk")
        format_tag = _uint(fmt, 24, 2)
    if channels == 0 or sample_rate == 0:
        raise ValueError(f"{path}: invalid channel count or sample rate")

    bytes_per_sample = (bits + 7) // 8
    frame_bytes = channels * bytes_per_sample
    if block_align != frame_bytes:
        raise ValueError(f"{path}: unsupported block alignment {block_align}")
    raw = b"".join(data_chunks)
    frames = len(raw) // frame_bytes
    if frames == 0:
        raise ValueError(f"{path}: no complete frames")
    raw = raw[: frames * frame_bytes]

    values = None
    pcm24 = False
    if format_tag == 1 and bits == 16:
        values = _array(raw, "h")
        scale = 1.0 / 32768.0
    elif format_tag == 1 and bits == 24:
        pcm24 = True
        scale = 1.0 / 8388608.0
    elif format_tag == 3 and bits in (32, 64):
        values = _array(raw, "f" if bits == 32 else "d")
        scale = 1.0
    else:
        raise ValueError(f"{path}: unsupported WAV tag {format_tag}, {bits} bits")

    samples = [array.array("d") for _ in range(channels)]
    for frame in range(frames):
        frame_index = frame * channels
        for channel in range(channels):
            sample_index = frame_index + channel
            if pcm24:
                pos = sample_index * 3
                value = raw[pos] | (raw[pos + 1] << 8) | (raw[pos + 2] << 16)
                if value & 0x800000:
                    value -= 0x1000000
            else:
                value = values[sample_index]
            value *= scale
            if not math.isfinite(value):
                raise ValueError(f"{path}: non-finite float sample")
            samples[channel].append(value)

    return {
        "channels": samples,
        "channel_count": channels,
        "sample_rate": sample_rate,
        "frames": frames,
    }


def mono_mix(wav):
    channels = wav["channels"]
    count = len(channels)
    return [sum(channel[index] for channel in channels) / count
            for index in range(wav["frames"])]


def refine_period_by_crossings(reference, coarse_period):
    """Tighten a tone period from interpolated upward mean crossings."""
    length = min(PERIOD_WINDOW, len(reference))
    mean = sum(reference[:length]) / length
    crossings = []
    previous = reference[0] - mean
    for index in range(1, length):
        current = reference[index] - mean
        if previous < 0.0 <= current:
            fraction = -previous / (current - previous)
            crossings.append(index - 1 + fraction)
        previous = current
    if len(crossings) < 3:
        return coarse_period
    expected_intervals = (length - 1) / coarse_period
    if abs((len(crossings) - 1) - expected_intervals) > 1.5:
        return coarse_period
    refined = (crossings[-1] - crossings[0]) / (len(crossings) - 1)
    if abs(refined - coarse_period) > 0.2 * coarse_period:
        return coarse_period
    return refined


def estimate_period(reference):
    """Return the smallest strong autocorrelation period, or None."""
    length = min(PERIOD_WINDOW, len(reference))
    if length < 64:
        return None
    mean = sum(reference[:length]) / length
    signal = [reference[index] - mean for index in range(length)]
    prefix_energy = [0.0]
    for value in signal:
        prefix_energy.append(prefix_energy[-1] + value * value)
    total_energy = prefix_energy[-1]
    if total_energy <= 1e-20:
        return None

    max_lag = min(MAX_PERIOD, length // 2)
    correlations = [0.0] * (max_lag + 1)
    for lag in range(2, max_lag + 1):
        dot = 0.0
        limit = length - lag
        for index in range(limit):
            dot += signal[index] * signal[index + lag]
        first_energy = prefix_energy[limit]
        second_energy = total_energy - prefix_energy[lag]
        denominator = math.sqrt(first_energy * second_energy)
        if denominator <= 1e-20:
            continue
        correlation = max(-1.0, min(1.0, dot / denominator))
        correlations[lag] = correlation

    best_correlation = max(correlations)
    if best_correlation < 0.8:
        return None
    peak = None
    for lag in range(3, max_lag):
        if (correlations[lag] >= best_correlation - 0.01
                and correlations[lag] > correlations[lag - 1]
                and correlations[lag] >= correlations[lag + 1]):
            peak = lag
            break
    if peak is None:
        return None

    left = correlations[peak - 1]
    center = correlations[peak]
    right = correlations[peak + 1]
    denominator = left - 2.0 * center + right
    offset = 0.5 * (left - right) / denominator if abs(denominator) > 1e-12 else 0.0
    offset = max(-0.5, min(0.5, offset))
    period = refine_period_by_crossings(reference, peak + offset)
    return {"samples": period, "correlation": round(center, 9)}


def periodic_values(reference, period, start, count):
    """Sample one reference cycle at absolute phases start..start+count-1."""
    phase = start % period
    values = []
    for _ in range(count):
        index = int(phase)
        fraction = phase - index
        value = reference[index] + (reference[index + 1] - reference[index]) * fraction
        values.append(value)
        phase += 1.0
        if phase >= period:
            phase -= period
    return values


def phase_shift(signal, reference, period, start, width):
    window = signal[start : start + width]
    mean = sum(window) / width
    window = [value - mean for value in window]
    window_energy = sum(value * value for value in window)
    if window_energy <= 1e-20:
        return None

    padding = math.ceil(period / 2.0) + 1
    expected = periodic_values(
        reference, period, start - padding, width + 2 * padding + 1
    )
    prefix = [0.0]
    prefix_squared = [0.0]
    for value in expected:
        prefix.append(prefix[-1] + value)
        prefix_squared.append(prefix_squared[-1] + value * value)

    scores = []
    for shift in range(-padding, padding + 1):
        offset = padding + shift
        dot = 0.0
        for index, value in enumerate(window):
            dot += value * expected[offset + index]
        expected_sum = prefix[offset + width] - prefix[offset]
        expected_energy = (prefix_squared[offset + width]
                           - prefix_squared[offset]
                           - expected_sum * expected_sum / width)
        denominator = math.sqrt(window_energy * max(0.0, expected_energy))
        score = dot / denominator if denominator > 1e-20 else 0.0
        scores.append(max(-1.0, min(1.0, score)))

    best_index = max(range(len(scores)), key=scores.__getitem__)
    best_score = scores[best_index]
    if best_score < 0.5:
        return None

    left = scores[max(0, best_index - 1)]
    right = scores[min(len(scores) - 1, best_index + 1)]
    denominator = left - 2.0 * best_score + right
    offset = 0.5 * (left - right) / denominator if abs(denominator) > 1e-12 else 0.0
    offset = max(-0.5, min(0.5, offset))
    shift = wrap_phase(best_index - padding + offset, period)
    return {"samples": shift,
            "correlation": round(best_score, 9)}


def wrap_phase(delta, period):
    return (delta + period / 2.0) % period - period / 2.0


def find_silence_runs(channels):
    frames = len(channels[0])
    runs = []
    run_start = None
    for frame in range(frames):
        quiet = all(abs(channel[frame]) < SILENCE_LEVEL for channel in channels)
        if quiet and run_start is None:
            run_start = frame
        elif not quiet and run_start is not None:
            if frame - run_start >= SILENCE_MIN_SAMPLES:
                runs.append([run_start, frame - run_start])
            run_start = None
    if run_start is not None and frames - run_start >= SILENCE_MIN_SAMPLES:
        runs.append([run_start, frames - run_start])
    return {
        "threshold": SILENCE_LEVEL,
        "minimum_samples": SILENCE_MIN_SAMPLES,
        "count": len(runs),
        "total_samples": sum(length for _, length in runs),
        "runs": runs,
    }


def find_discontinuities(channels, sample_rate):
    channels_out = []
    total = 0
    for channel_index, channel in enumerate(channels):
        deltas = [abs(channel[index] - channel[index - 1])
                  for index in range(1, len(channel))]
        if deltas:
            ordered = sorted(deltas)
            percentile_index = min(
                len(ordered) - 1,
                max(0, math.ceil(DELTA_PERCENTILE * len(ordered)) - 1),
            )
            percentile_delta = ordered[percentile_index]
        else:
            percentile_delta = 0.0
        threshold = max(DELTA_MULTIPLIER * percentile_delta, DELTA_FLOOR)
        positions = [round((index + 1) / sample_rate, 9)
                     for index, delta in enumerate(deltas) if delta > threshold]
        total += len(positions)
        channels_out.append({
            "channel": channel_index,
            "percentile_delta": round(percentile_delta, 9),
            "threshold": round(threshold, 9),
            "count": len(positions),
            "positions_seconds": positions[:MAX_REPORTED_STEPS],
        })
    return {
        "percentile": DELTA_PERCENTILE,
        "multiplier": DELTA_MULTIPLIER,
        "floor": DELTA_FLOOR,
        "count": total,
        "channels": channels_out,
    }


def rms_per_second(channels, sample_rate):
    frames = len(channels[0])
    seconds = math.ceil(frames / sample_rate)
    levels = []
    for second in range(seconds):
        start = second * sample_rate
        end = min(frames, start + sample_rate)
        energy = sum(value * value
                     for channel in channels
                     for value in channel[start:end])
        count = (end - start) * len(channels)
        levels.append(round(math.sqrt(energy / count), 9) if count else 0.0)
    return levels


def analyze(wav_path, reference_path, expected_rate, segment_samples):
    wav = read_wav(wav_path)
    reference = read_wav(reference_path)
    if expected_rate is not None and wav["sample_rate"] != expected_rate:
        raise ValueError(
            f"{wav_path}: sample rate {wav['sample_rate']} != --sr {expected_rate}"
        )
    if wav["sample_rate"] != reference["sample_rate"]:
        raise ValueError(
            "bounce and reference sample rates differ: "
            f"{wav['sample_rate']} != {reference['sample_rate']}"
        )
    if expected_rate is not None and reference["sample_rate"] != expected_rate:
        raise ValueError(
            f"{reference_path}: sample rate {reference['sample_rate']} != --sr "
            f"{expected_rate}"
        )

    channels = wav["channels"]
    frames = wav["frames"]
    sample_rate = wav["sample_rate"]
    silence = find_silence_runs(channels)
    discontinuities = find_discontinuities(channels, sample_rate)

    energy = sum(value * value for channel in channels for value in channel)
    peak = max(abs(value) for channel in channels for value in channel)
    rms = math.sqrt(energy / (frames * len(channels)))

    reference_mono = mono_mix(reference)
    period = estimate_period(reference_mono)
    periodicity = {
        "reference_period_samples": None,
        "periodicity_correlation": None,
        "analysis_window_samples": None,
        "start_shift_samples": None,
        "end_shift_samples": None,
        "start_correlation": None,
        "end_correlation": None,
        "drift_samples": None,
    }
    periodicity_ok = False
    if period is not None:
        period_samples = period["samples"]
        periodicity["reference_period_samples"] = round(period_samples, 6)
        periodicity["periodicity_correlation"] = period["correlation"]
        required_width = math.ceil(2.0 * period_samples)
        width = min(frames // 2, max(segment_samples, required_width))
        if width >= required_width:
            periodicity["analysis_window_samples"] = width
            bounce_mono = mono_mix(wav)
            start = phase_shift(bounce_mono, reference_mono, period_samples, 0, width)
            end = phase_shift(
                bounce_mono, reference_mono, period_samples, frames - width, width
            )
            if start is not None and end is not None:
                periodicity_ok = True
                periodicity["start_shift_samples"] = round(start["samples"], 3)
                periodicity["end_shift_samples"] = round(end["samples"], 3)
                periodicity["start_correlation"] = start["correlation"]
                periodicity["end_correlation"] = end["correlation"]
                periodicity["drift_samples"] = round(
                    wrap_phase(end["samples"] - start["samples"], period_samples), 3
                )

    reasons = []
    if silence["count"]:
        reasons.append("silence_runs")
    if discontinuities["count"]:
        reasons.append("discontinuities")
    if not periodicity_ok:
        reasons.append("periodicity_unavailable")
    elif abs(periodicity["drift_samples"]) >= 2.0:
        reasons.append("phase_drift")

    return {
        "file": {
            "channels": len(channels),
            "sample_rate": sample_rate,
            "frames": frames,
            "duration_seconds": round(frames / sample_rate, 6),
        },
        "peak": round(peak, 9),
        "rms": round(rms, 9),
        "silence": silence,
        "discontinuities": discontinuities,
        "rms_per_second": rms_per_second(channels, sample_rate),
        "analysis_segment_samples": segment_samples,
        "periodicity": periodicity,
        "verdict": "clean" if not reasons else "suspect",
        "reasons": reasons,
    }


def main():
    parser = argparse.ArgumentParser(
        description="Analyze a DAW bounce for silence, clicks, and periodic drift."
    )
    parser.add_argument("--wav", required=True, help="live-output bounce WAV")
    parser.add_argument("--ref", required=True, help="reference source tone WAV")
    parser.add_argument("--sr", type=int, help="expected sample rate (default: WAV header)")
    parser.add_argument("--seg", type=int, default=2048,
                        help="analysis segment length in samples (default: 2048)")
    parser.add_argument("--json-out", help="also write the JSON report to this path")
    args = parser.parse_args()
    if args.sr is not None and args.sr <= 0:
        parser.error("--sr must be positive")
    if args.seg <= 0:
        parser.error("--seg must be positive")
    try:
        result = analyze(args.wav, args.ref, args.sr, args.seg)
    except (OSError, ValueError) as error:
        parser.error(str(error))

    payload = json.dumps(result, ensure_ascii=False, indent=2)
    print(payload)
    if args.json_out:
        with open(args.json_out, "w", encoding="utf-8") as output:
            output.write(payload + "\n")


if __name__ == "__main__":
    main()
