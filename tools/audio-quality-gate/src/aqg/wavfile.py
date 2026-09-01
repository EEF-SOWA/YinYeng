from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path
import struct

from .errors import AnalysisError

IEEE_FLOAT_FORMAT = 3
MAX_WAV_BYTES = 256 * 1024 * 1024


@dataclass(frozen=True)
class FloatWav:
    sample_rate: int
    channels: int
    samples: tuple[tuple[float, ...], ...]

    @property
    def frames(self) -> int:
        return len(self.samples[0]) if self.samples else 0


def read_float32_wav(path: str | Path) -> FloatWav:
    source = Path(path)
    try:
        payload = source.read_bytes()
    except OSError as exc:
        raise AnalysisError(f"cannot read WAV {source}: {exc}") from exc
    if len(payload) > MAX_WAV_BYTES:
        raise AnalysisError(f"WAV exceeds {MAX_WAV_BYTES} bytes: {source}")
    if len(payload) < 12 or payload[:4] != b"RIFF" or payload[8:12] != b"WAVE":
        raise AnalysisError(f"not a RIFF/WAVE file: {source}")

    fmt: tuple[int, int, int, int] | None = None
    audio: bytes | None = None
    offset = 12
    while offset + 8 <= len(payload):
        chunk_id = payload[offset : offset + 4]
        chunk_size = struct.unpack_from("<I", payload, offset + 4)[0]
        start = offset + 8
        end = start + chunk_size
        if end > len(payload):
            raise AnalysisError(f"truncated WAV chunk in {source}")
        if chunk_id == b"fmt ":
            if chunk_size < 16:
                raise AnalysisError(f"invalid fmt chunk in {source}")
            format_code, channels, sample_rate, _, _, bits = struct.unpack_from("<HHIIHH", payload, start)
            fmt = (format_code, channels, sample_rate, bits)
        elif chunk_id == b"data":
            audio = payload[start:end]
        offset = end + (chunk_size & 1)

    if fmt is None or audio is None:
        raise AnalysisError(f"WAV is missing fmt or data: {source}")
    format_code, channels, sample_rate, bits = fmt
    if format_code != IEEE_FLOAT_FORMAT or bits != 32:
        raise AnalysisError(f"WAV must be IEEE float32, got format={format_code} bits={bits}")
    if channels < 1 or channels > 32 or sample_rate < 8000 or sample_rate > 768000:
        raise AnalysisError(f"unsupported WAV layout: channels={channels} rate={sample_rate}")
    frame_bytes = channels * 4
    if len(audio) % frame_bytes:
        raise AnalysisError(f"WAV data is not frame-aligned: {source}")

    flat = struct.unpack("<" + "f" * (len(audio) // 4), audio)
    separated = tuple(
        tuple(flat[index] for index in range(channel, len(flat), channels))
        for channel in range(channels)
    )
    return FloatWav(sample_rate=sample_rate, channels=channels, samples=separated)


def write_float32_wav(path: str | Path, sample_rate: int, channels: list[list[float]]) -> None:
    if not channels or any(len(channel) != len(channels[0]) for channel in channels):
        raise ValueError("channels must be non-empty and have equal frame counts")
    interleaved: list[float] = []
    for frame in range(len(channels[0])):
        interleaved.extend(channel[frame] for channel in channels)
    data = struct.pack("<" + "f" * len(interleaved), *interleaved)
    channel_count = len(channels)
    byte_rate = sample_rate * channel_count * 4
    block_align = channel_count * 4
    fmt = struct.pack("<HHIIHH", IEEE_FLOAT_FORMAT, channel_count, sample_rate, byte_rate, block_align, 32)
    riff_size = 4 + 8 + len(fmt) + 8 + len(data)
    payload = b"RIFF" + struct.pack("<I", riff_size) + b"WAVE"
    payload += b"fmt " + struct.pack("<I", len(fmt)) + fmt
    payload += b"data" + struct.pack("<I", len(data)) + data
    target = Path(path)
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_bytes(payload)
