#!/usr/bin/env python3
"""Synthetic self-test for analyze_live.py."""

import array
import json
import math
import struct
import subprocess
import sys
import tempfile
import wave


RATE = 48000
AMPLITUDE = 0.8
HERE = "/".join(__file__.split("/")[:-1])
ANALYZER = f"{HERE}/analyze_live.py"


def tone(seconds, frequency=1000.0):
    count = int(RATE * seconds)
    return [AMPLITUDE * math.sin(2.0 * math.pi * frequency * index / RATE)
            for index in range(count)]


def write_pcm16(path, samples, channels=1):
    values = array.array("h")
    for value in samples:
        values.append(max(-32768, min(32767, int(round(value * 32768.0)))))
    if array.array("H", [1]).tobytes() != b"\x01\x00":
        values.byteswap()
    with wave.open(path, "wb") as output:
        output.setnchannels(channels)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(values.tobytes())


def write_pcm24(path, samples):
    payload = bytearray()
    for value in samples:
        integer = max(-8388608, min(8388607, int(round(value * 8388608.0))))
        payload += (integer & 0xFFFFFF).to_bytes(3, "little")
    with wave.open(path, "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(3)
        output.setframerate(RATE)
        output.writeframes(payload)


def write_float32(path, samples):
    payload = b"".join(struct.pack("<f", value) for value in samples)
    fmt = struct.pack("<HHIIHH", 3, 1, RATE, RATE * 4, 4, 32)
    riff_size = 4 + (8 + len(fmt)) + (8 + len(payload))
    with open(path, "wb") as output:
        output.write(b"RIFF" + struct.pack("<I", riff_size) + b"WAVE")
        output.write(b"fmt " + struct.pack("<I", len(fmt)) + fmt)
        output.write(b"data" + struct.pack("<I", len(payload)) + payload)


def run_analyzer(wav_path, reference_path, label):
    json_path = wav_path.rsplit(".", 1)[0] + "-analysis.json"
    command = [
        sys.executable,
        ANALYZER,
        "--wav", wav_path,
        "--ref", reference_path,
        "--sr", str(RATE),
        "--json-out", json_path,
    ]
    completed = subprocess.run(command, capture_output=True, text=True, check=False)
    if completed.returncode:
        raise AssertionError(
            f"{label}: analyzer failed ({completed.returncode})\n{completed.stderr}"
        )
    result = json.loads(completed.stdout)
    with open(json_path, encoding="utf-8") as saved:
        assert json.load(saved) == result
    print(
        f"{label}: verdict={result['verdict']} "
        f"reasons={result['reasons']} "
        f"silence_runs={result['silence']['count']} "
        f"discontinuities={result['discontinuities']['count']} "
        f"drift={result['periodicity']['drift_samples']}"
    )
    return result


def main():
    directory = tempfile.mkdtemp(prefix="yinyeng-dropout-selftest-", dir="/tmp")
    print(f"artifacts={directory}")
    reference_samples = tone(1.0)
    clean_samples = tone(3.0)
    reference_path = f"{directory}/reference.wav"
    clean_path = f"{directory}/clean.wav"
    write_pcm16(reference_path, reference_samples)
    write_pcm16(clean_path, clean_samples)

    middle = 72000
    gap_samples = list(clean_samples)
    gap_samples[middle : middle + 128] = [0.0] * 128
    gap_path = f"{directory}/gap.wav"
    write_pcm16(gap_path, gap_samples)

    click_samples = list(clean_samples)
    click_samples[middle] = 0.9
    click_path = f"{directory}/click.wav"
    write_pcm16(click_path, click_samples)

    stall_samples = (
        clean_samples[:middle]
        + clean_samples[middle - 200 : middle]
        + clean_samples[middle:]
    )
    stall_path = f"{directory}/stall.wav"
    write_pcm16(stall_path, stall_samples)

    clean = run_analyzer(clean_path, reference_path, "clean")
    assert clean["verdict"] == "clean", clean
    assert clean["reasons"] == [], clean

    gap = run_analyzer(gap_path, reference_path, "gap")
    assert gap["verdict"] == "suspect", gap
    assert "silence_runs" in gap["reasons"], gap
    assert gap["silence"]["count"] >= 1, gap

    click = run_analyzer(click_path, reference_path, "click")
    assert click["verdict"] == "suspect", click
    assert "discontinuities" in click["reasons"], click

    stall = run_analyzer(stall_path, reference_path, "stall")
    assert stall["verdict"] == "suspect", stall
    assert "phase_drift" in stall["reasons"], stall
    assert abs(stall["periodicity"]["drift_samples"]) >= 2.0, stall

    pcm24_path = f"{directory}/clean-24.wav"
    float_path = f"{directory}/clean-float32.wav"
    stereo_path = f"{directory}/clean-stereo.wav"
    write_pcm24(pcm24_path, clean_samples)
    write_float32(float_path, clean_samples)
    write_pcm16(stereo_path, [value for value in clean_samples for _ in range(2)], 2)

    pcm24 = run_analyzer(pcm24_path, reference_path, "clean-24bit")
    float32 = run_analyzer(float_path, reference_path, "clean-float32")
    stereo = run_analyzer(stereo_path, reference_path, "clean-stereo")
    assert pcm24["verdict"] == "clean", pcm24
    assert float32["verdict"] == "clean", float32
    assert stereo["file"]["channels"] == 2 and stereo["verdict"] == "clean", stereo

    fractional_reference = f"{directory}/reference-1234.5.wav"
    fractional_path = f"{directory}/clean-1234.5-10s.wav"
    write_pcm16(fractional_reference, tone(1.0, 1234.5))
    write_pcm16(fractional_path, tone(10.0, 1234.5))
    fractional = run_analyzer(fractional_path, fractional_reference, "clean-1234.5-10s")
    assert fractional["verdict"] == "clean", fractional
    assert abs(fractional["periodicity"]["drift_samples"]) < 2.0, fractional
    print("SELFTEST PASS")


if __name__ == "__main__":
    main()
