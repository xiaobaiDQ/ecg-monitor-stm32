"""ECG uplink byte-stream protocol (engineering plan v2, section 7.1-7.3).

Frame layout (all multi-byte fields little-endian)::

    off   len   field
    0     2     SOF          = AA 55
    2     1     ver_type     0x11 waveform frame / 0x12 status frame
    3     1     seq          0..255, wraps around
    4     1     count        waveform 1..20, status 0
    5     4     start_index  u32, global index of the first sample
    9     2     hr_x10       u16, 0xFFFF means "no valid heart rate"
    11    1     flags
    12    3*n   samples      int24 LE, microvolts, two's complement
    12+3n 2     crc16        u16 LE, CRC-16/MODBUS over ver_type..payload end

Total frame length is ``14 + 3 * count`` bytes: 74 bytes for a full 20-sample
waveform frame, 14 bytes for a status frame.

The receiver never assumes "one BLE notification == one frame"; it keeps a
256-byte sliding buffer and re-synchronises on ``AA 55`` after every rejected
candidate, exactly as described in section 7.3 of the plan.
"""

from __future__ import annotations

import struct
import time
from dataclasses import dataclass
from enum import IntFlag
from typing import Callable, Iterable, Iterator, List, Optional, Sequence, Tuple

# ---------------------------------------------------------------------------
# Protocol constants
# ---------------------------------------------------------------------------

SOF = b"\xAA\x55"
SOF_LEN = len(SOF)

VER_TYPE_WAVE = 0x11
VER_TYPE_STATUS = 0x12
VALID_VER_TYPES = (VER_TYPE_WAVE, VER_TYPE_STATUS)

MIN_WAVE_COUNT = 1
MAX_WAVE_COUNT = 20
STATUS_COUNT = 0

#: Fixed part of a frame before the sample payload (SOF .. flags).
HEADER_LEN = 12
#: A status frame (count == 0) spans 14 bytes including the CRC.
STATUS_FRAME_LEN = 14
#: ``14 + 3 * 20``.
MAX_FRAME_LEN = 14 + 3 * MAX_WAVE_COUNT

HR_INVALID = 0xFFFF

#: Section 7.3: mark the link lost after 2 s without any valid frame.
LINK_TIMEOUT_S = 2.0
#: Section 7.3: receiver buffer size.
RX_BUFFER_SIZE = 256

INT24_MIN = -0x800000
INT24_MAX = 0x7FFFFF

#: Marker returned by :meth:`FrameStreamParser._step` when more bytes are
#: required before a decision can be made.
_NEED_MORE = object()
#: Marker returned when bytes were discarded and the parser should retry.
_REJECTED = object()


# ---------------------------------------------------------------------------
# CRC-16/MODBUS
# ---------------------------------------------------------------------------

def crc16_modbus(data: bytes) -> int:
    """Return the CRC-16/MODBUS of *data*.

    Polynomial 0xA001 (reflected 0x8005), initial value 0xFFFF, no final XOR.
    """

    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 0x0001:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc & 0xFFFF


# ---------------------------------------------------------------------------
# 24-bit signed little-endian helpers
# ---------------------------------------------------------------------------

def decode_int24(data: bytes, offset: int = 0) -> int:
    """Decode a signed 24-bit little-endian integer (two's complement)."""

    raw = data[offset] | (data[offset + 1] << 8) | (data[offset + 2] << 16)
    if raw & 0x800000:
        raw -= 0x1000000
    return raw


def encode_int24(value: int) -> bytes:
    """Encode a signed integer as 24-bit little-endian two's complement."""

    if not INT24_MIN <= value <= INT24_MAX:
        raise ValueError(
            "int24 value out of range: %d (allowed %d..%d)"
            % (value, INT24_MIN, INT24_MAX)
        )
    if value < 0:
        value += 0x1000000
    return bytes((value & 0xFF, (value >> 8) & 0xFF, (value >> 16) & 0xFF))


# ---------------------------------------------------------------------------
# Flags and frames
# ---------------------------------------------------------------------------

class FrameFlags(IntFlag):
    """Bit meanings of the ``flags`` byte (plan section 7.1)."""

    NONE = 0x00
    ELECTRODE_OFF = 1 << 0
    RECORDING = 1 << 1
    HR_ALARM = 1 << 2
    ALARM_MUTED = 1 << 3
    SD_FAULT = 1 << 4
    OVERFLOW = 1 << 5


@dataclass(frozen=True)
class EcgFrame:
    """A decoded waveform or status frame."""

    frame_type: int
    seq: int
    count: int
    start_index: int
    hr_x10: int
    flags: int
    samples: Tuple[int, ...] = ()

    @property
    def is_waveform(self) -> bool:
        return self.frame_type == VER_TYPE_WAVE

    @property
    def is_status(self) -> bool:
        return self.frame_type == VER_TYPE_STATUS

    @property
    def hr_valid(self) -> bool:
        return self.hr_x10 != HR_INVALID

    @property
    def hr_bpm(self) -> Optional[float]:
        """Heart rate in BPM, or ``None`` when ``hr_x10 == 0xFFFF``."""

        if not self.hr_valid:
            return None
        return self.hr_x10 / 10.0

    @property
    def flag_bits(self) -> FrameFlags:
        return FrameFlags(self.flags)

    @property
    def mv(self) -> List[float]:
        return [uv / 1000.0 for uv in self.samples]

    def encode(self) -> bytes:
        return build_frame(
            frame_type=self.frame_type,
            seq=self.seq,
            start_index=self.start_index,
            hr_x10=self.hr_x10,
            flags=self.flags,
            samples=self.samples,
        )


def build_frame(
    frame_type: int,
    seq: int,
    start_index: int,
    hr_x10: int,
    flags: int,
    samples: Sequence[int] = (),
) -> bytes:
    """Encode one protocol frame, including SOF and CRC.

    Used by the tests and the offline mock stream.
    """

    if frame_type not in VALID_VER_TYPES:
        raise ValueError("unknown frame type 0x%02X" % frame_type)
    count = len(samples)
    if frame_type == VER_TYPE_WAVE:
        if not MIN_WAVE_COUNT <= count <= MAX_WAVE_COUNT:
            raise ValueError(
                "waveform frame needs 1..%d samples, got %d"
                % (MAX_WAVE_COUNT, count)
            )
    elif count != STATUS_COUNT:  # status frame
        raise ValueError("status frame must not carry samples, got %d" % count)

    body = bytearray()
    body.append(frame_type & 0xFF)
    body.append(seq & 0xFF)
    body.append(count & 0xFF)
    body += struct.pack("<I", start_index & 0xFFFFFFFF)
    body += struct.pack("<H", hr_x10 & 0xFFFF)
    body.append(flags & 0xFF)
    for sample in samples:
        body += encode_int24(int(sample))

    crc = crc16_modbus(body)
    return SOF + bytes(body) + struct.pack("<H", crc)


def encode_frame(frame: EcgFrame) -> bytes:
    """Encode a decoded :class:`EcgFrame` back into wire bytes."""

    return frame.encode()


# ---------------------------------------------------------------------------
# Parser statistics
# ---------------------------------------------------------------------------

@dataclass
class ParserStats:
    """Counters for link quality reporting (plan section 7.3 step 7)."""

    frames_total: int = 0
    frames_waveform: int = 0
    frames_status: int = 0
    samples_total: int = 0
    crc_errors: int = 0
    invalid_type: int = 0
    invalid_count: int = 0
    rejected_frames: int = 0
    discarded_bytes: int = 0
    dropped_frames: int = 0
    dropped_samples: int = 0
    link_losses: int = 0

    def as_dict(self) -> dict:
        return dict(self.__dict__)


# ---------------------------------------------------------------------------
# Stream parser
# ---------------------------------------------------------------------------

class FrameStreamParser:
    """Sliding-buffer state machine for the ECG uplink byte stream.

    Feed arbitrary byte chunks (1 byte up to a full notification) through
    :meth:`feed`; decoded frames are returned in arrival order.

    Link supervision: call :meth:`poll_link_timeout` on a timer (or rely on
    :meth:`feed` calling it) to detect the 2 s silence window. On timeout the
    receive buffer and sequence state are cleared so the next stream
    re-synchronises on a fresh ``AA 55``.
    """

    def __init__(
        self,
        link_timeout_s: float = LINK_TIMEOUT_S,
        clock: Optional[Callable[[], float]] = None,
    ) -> None:
        self.link_timeout_s = link_timeout_s
        self._clock = clock or time.monotonic
        self._buf = bytearray()
        self.stats = ParserStats()
        self.link_lost = False
        self.pending_link_loss = False
        self._last_frame_at: Optional[float] = None
        self._last_seq: Optional[int] = None
        self._last_wave_start: Optional[int] = None
        self._last_wave_count: Optional[int] = None

    # -- public API ---------------------------------------------------------

    @property
    def buffered_bytes(self) -> int:
        """Number of bytes currently held in the receive buffer."""

        return len(self._buf)

    def reset(self) -> None:
        """Clear the buffer and all synchronisation state (keeps counters)."""

        self.stats.discarded_bytes += len(self._buf)
        self._buf.clear()
        self._last_frame_at = None
        self._last_seq = None
        self._last_wave_start = None
        self._last_wave_count = None

    def poll_link_timeout(self, now: Optional[float] = None) -> bool:
        """Return ``True`` if the link just timed out during this call.

        Only fires once per silent period; a new valid frame clears
        :attr:`link_lost` and arms the timer again.
        """

        if now is None:
            now = self._clock()
        if self._last_frame_at is None:
            return False
        if now - self._last_frame_at <= self.link_timeout_s:
            return False

        self.reset()
        self.link_lost = True
        self.pending_link_loss = True
        self.stats.link_losses += 1
        return True

    def take_link_loss(self) -> bool:
        """Consume the pending link-loss event set by a timeout."""

        event = self.pending_link_loss
        self.pending_link_loss = False
        return event

    def feed(self, data: bytes, now: Optional[float] = None) -> List[EcgFrame]:
        """Append *data* to the buffer and return every frame now available."""

        if not isinstance(data, (bytes, bytearray, memoryview)):
            raise TypeError("feed() expects a bytes-like object, got %r" % type(data))
        raw = bytes(data)

        if now is None:
            now = self._clock()
        self.poll_link_timeout(now)

        if raw:
            self._buf.extend(raw)

        frames: List[EcgFrame] = []
        while True:
            result = self._step(now)
            if result is _NEED_MORE:
                break
            if result is _REJECTED:
                continue
            frames.append(result)  # type: ignore[arg-type]

        if len(self._buf) > RX_BUFFER_SIZE:
            drop = len(self._buf) - RX_BUFFER_SIZE
            del self._buf[:drop]
            self.stats.discarded_bytes += drop

        return frames

    # -- internals ----------------------------------------------------------

    def _reject(self, byte_count: int) -> object:
        """Discard *byte_count* bytes from the head and ask for a resync."""

        byte_count = min(byte_count, len(self._buf))
        if byte_count:
            del self._buf[:byte_count]
            self.stats.discarded_bytes += byte_count
        self.stats.rejected_frames += 1
        return _REJECTED

    def _step(self, now: float) -> object:
        """Try to extract one frame from the buffer head."""

        buf = self._buf

        # 1. Find the SOF; keep the last byte because a split ``AA 55`` may
        #    have only delivered its first byte so far.
        idx = buf.find(SOF)
        if idx < 0:
            if len(buf) > 1:
                drop = len(buf) - 1
                del buf[:drop]
                self.stats.discarded_bytes += drop
            return _NEED_MORE
        if idx > 0:
            del buf[:idx]
            self.stats.discarded_bytes += idx

        # 2. Need ver_type, seq and count before the length is known.
        if len(buf) < 5:
            return _NEED_MORE

        ver_type = buf[2]
        if ver_type not in VALID_VER_TYPES:
            self.stats.invalid_type += 1
            return self._reject(1)

        count = buf[4]
        if ver_type == VER_TYPE_WAVE:
            if not MIN_WAVE_COUNT <= count <= MAX_WAVE_COUNT:
                self.stats.invalid_count += 1
                return self._reject(1)
        else:
            if count != STATUS_COUNT:
                self.stats.invalid_count += 1
                return self._reject(1)

        frame_len = 14 + 3 * count
        if frame_len > MAX_FRAME_LEN:  # defensive: mirrors the spec wording
            self.stats.invalid_count += 1
            return self._reject(1)

        # 3. Wait for the whole frame.
        if len(buf) < frame_len:
            return _NEED_MORE

        payload_end = 12 + 3 * count
        crc_calc = crc16_modbus(bytes(buf[2:payload_end]))
        crc_recv = buf[payload_end] | (buf[payload_end + 1] << 8)
        if crc_calc != crc_recv:
            self.stats.crc_errors += 1
            return self._reject(1)

        # 4. Valid frame: consume it and decode.
        raw = bytes(buf[:frame_len])
        del buf[:frame_len]
        return self._decode(raw, ver_type, count, now)

    def _decode(self, raw: bytes, ver_type: int, count: int, now: float) -> EcgFrame:
        seq = raw[3]
        start_index = struct.unpack_from("<I", raw, 5)[0]
        hr_x10 = struct.unpack_from("<H", raw, 9)[0]
        flags = raw[11]
        samples = tuple(
            decode_int24(raw, 12 + 3 * i) for i in range(count)
        )
        frame = EcgFrame(
            frame_type=ver_type,
            seq=seq,
            count=count,
            start_index=start_index,
            hr_x10=hr_x10,
            flags=flags,
            samples=samples,
        )
        self._accept(frame, now)
        return frame

    def _accept(self, frame: EcgFrame, now: float) -> None:
        stats = self.stats
        stats.frames_total += 1
        stats.samples_total += frame.count
        if frame.is_waveform:
            stats.frames_waveform += 1
        else:
            stats.frames_status += 1

        # Frame loss from the 8-bit sequence number.
        if self._last_seq is not None:
            expected = (self._last_seq + 1) & 0xFF
            gap = (frame.seq - expected) & 0xFF
            # Ignore large "gaps" that are really reordering / a device reset.
            if 0 < gap <= 127:
                stats.dropped_frames += gap
        self._last_seq = frame.seq

        # Sample loss from the global start_index of waveform frames only;
        # a status frame reports "latest sample" and must not skew this.
        if frame.is_waveform:
            if self._last_wave_start is not None and self._last_wave_count is not None:
                expected_start = self._last_wave_start + self._last_wave_count
                if frame.start_index > expected_start:
                    stats.dropped_samples += frame.start_index - expected_start
            self._last_wave_start = frame.start_index
            self._last_wave_count = frame.count

        self._last_frame_at = now
        self.link_lost = False


# ---------------------------------------------------------------------------
# CSV row helper (shared by BLE and SD export paths)
# ---------------------------------------------------------------------------

def frames_to_sample_rows(
    frames: Iterable[EcgFrame],
) -> Iterator[Tuple[int, int, int, int]]:
    """Yield ``(start_index, uv, flags, hr_x10)`` for every waveform sample."""

    for frame in frames:
        if not frame.is_waveform:
            continue
        for offset, uv in enumerate(frame.samples):
            yield frame.start_index + offset, uv, frame.flags, frame.hr_x10