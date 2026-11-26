"""Deterministic synthetic ECG stream for offline testing and demos.

The generator emits :class:`~pc_host.protocol.EcgFrame` objects shaped like the
firmware uplink (20 samples per waveform frame, 250 SPS, periodic status
frames). The CLI encodes them back to wire bytes and pushes them through the
real :class:`~pc_host.protocol.FrameStreamParser`, optionally fragmented, so
the mock path exercises the same code as a live BLE link.
"""

from __future__ import annotations

import math
import random
from typing import Iterator, List

from .protocol import (
    HR_INVALID,
    VER_TYPE_STATUS,
    VER_TYPE_WAVE,
    EcgFrame,
)

DEFAULT_SAMPLE_RATE = 250
DEFAULT_SAMPLES_PER_FRAME = 20
DEFAULT_HEART_RATE_BPM = 72.0
DEFAULT_AMPLITUDE_UV = 1000.0
DEFAULT_FLAGS = 0x02  # RECORDING


def synthetic_waveform(
    sample_count: int,
    *,
    sample_rate: int = DEFAULT_SAMPLE_RATE,
    heart_rate_bpm: float = DEFAULT_HEART_RATE_BPM,
    amplitude_uv: float = DEFAULT_AMPLITUDE_UV,
) -> List[int]:
    """Return a deterministic, ECG-like microvolt trace.

    This is a shape for plumbing tests, not a physiological model: a slow
    baseline wander, a narrow QRS-like spike and a rounded T-like wave.
    """

    if sample_rate <= 0:
        raise ValueError("sample_rate must be positive")
    if heart_rate_bpm <= 0:
        raise ValueError("heart_rate_bpm must be positive")

    period = sample_rate * 60.0 / heart_rate_bpm
    values: List[int] = []
    for index in range(sample_count):
        phase = (index % period) / period
        value = 60.0 * math.sin(2.0 * math.pi * index / sample_rate * 0.33)
        if abs(phase - 0.20) < 0.020:
            value += amplitude_uv * 0.8
        elif abs(phase - 0.23) < 0.015:
            value -= amplitude_uv * 0.3
        value += amplitude_uv * 0.15 * math.exp(-((phase - 0.45) / 0.06) ** 2)
        values.append(int(round(value)))
    return values


def generate_mock_frames(
    duration_s: float = 10.0,
    *,
    sample_rate: int = DEFAULT_SAMPLE_RATE,
    samples_per_frame: int = DEFAULT_SAMPLES_PER_FRAME,
    heart_rate_bpm: float = DEFAULT_HEART_RATE_BPM,
    flags: int = DEFAULT_FLAGS,
    status_every: int = 10,
) -> Iterator[EcgFrame]:
    """Yield waveform frames plus periodic status frames for *duration_s*.

    ``seq`` is a single counter across both frame types, matching the firmware
    link. ``hr_x10`` is fixed at ``heart_rate_bpm * 10``.
    """

    if not 1 <= samples_per_frame <= 20:
        raise ValueError("samples_per_frame must be 1..20")
    if duration_s < 0:
        raise ValueError("duration_s must be >= 0")

    total_samples = int(round(duration_s * sample_rate))
    samples = synthetic_waveform(
        total_samples, sample_rate=sample_rate, heart_rate_bpm=heart_rate_bpm
    )
    hr_x10 = int(round(heart_rate_bpm * 10.0)) & 0xFFFF

    seq = 0
    waveform_frames = 0
    position = 0
    while position < total_samples:
        chunk = samples[position:position + samples_per_frame]
        yield EcgFrame(
            frame_type=VER_TYPE_WAVE,
            seq=seq,
            count=len(chunk),
            start_index=position,
            hr_x10=hr_x10,
            flags=flags,
            samples=tuple(chunk),
        )
        seq = (seq + 1) & 0xFF
        waveform_frames += 1
        position += len(chunk)

        if status_every > 0 and waveform_frames % status_every == 0:
            yield EcgFrame(
                frame_type=VER_TYPE_STATUS,
                seq=seq,
                count=0,
                start_index=position,
                hr_x10=hr_x10,
                flags=flags,
            )
            seq = (seq + 1) & 0xFF


def fragment_bytes(
    data: bytes,
    *,
    rng: random.Random,
    max_chunk: int = 20,
) -> Iterator[bytes]:
    """Split *data* into pieces of 1..*max_chunk* bytes, like BLE MTU payloads."""

    if max_chunk < 1:
        raise ValueError("max_chunk must be >= 1")
    offset = 0
    while offset < len(data):
        size = rng.randint(1, max_chunk)
        yield data[offset:offset + size]
        offset += size


__all__ = [
    "DEFAULT_SAMPLE_RATE",
    "DEFAULT_SAMPLES_PER_FRAME",
    "DEFAULT_HEART_RATE_BPM",
    "synthetic_waveform",
    "generate_mock_frames",
    "fragment_bytes",
]