"""Qt-independent logic behind the PC host GUI.

Everything here is plain Python so it can be unit-tested on a machine without
Qt (see ``tests/pc_host/test_gui_core.py``).  Protocol parsing, mock data,
statistics, CSV export and ``.ECG`` parsing are delegated to the existing
``pc_host`` modules; nothing is re-implemented here.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, Iterable, List, Optional, Sequence

from ..mock import DEFAULT_HEART_RATE_BPM, DEFAULT_SAMPLE_RATE, generate_mock_frames
from ..protocol import (
    HR_INVALID,
    EcgFrame,
    FrameStreamParser,
    ParserStats,
    encode_frame,
    frames_to_sample_rows,
)
from ..sd_parser import iter_sample_rows, parse_ecg_file, write_csv_rows

# ---------------------------------------------------------------------------
# Display constants
# ---------------------------------------------------------------------------

WINDOW_SECONDS = 10.0

SOURCE_MOCK = "mock"
SOURCE_BLE = "ble"

STATE_MOCK = "mock"
STATE_CONNECTING = "connecting"
STATE_CONNECTED = "connected"
STATE_NOT_FOUND = "not_found"
STATE_DISCONNECTED = "disconnected"
STATE_FILE = "file"


# ---------------------------------------------------------------------------
# Session statistics
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class SessionSummary:
    """The four numbers the status panel shows for the current session."""

    frames: int = 0
    crc_errors: int = 0
    dropped_frames: int = 0
    valid_samples: int = 0

    @classmethod
    def from_stats(cls, stats) -> "SessionSummary":
        """Build from :class:`ParserStats` or the dict snapshot of a worker."""

        data: Dict[str, int]
        if hasattr(stats, "as_dict"):
            data = stats.as_dict()  # type: ignore[union-attr]
        else:
            data = dict(stats)  # type: ignore[arg-type]
        return cls(
            frames=int(data.get("frames_total", 0)),
            crc_errors=int(data.get("crc_errors", 0)),
            dropped_frames=int(data.get("dropped_frames", 0)),
            valid_samples=int(data.get("samples_total", 0)),
        )


# ---------------------------------------------------------------------------
# Connection state descriptions
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class ConnectionView:
    label: str
    hint: str
    color: str


_STATE_VIEWS = {
    STATE_MOCK: ConnectionView(
        "模拟数据", "当前使用内置模拟心电流，无需连接设备。", "#39d98a"
    ),
    STATE_CONNECTING: ConnectionView(
        "正在连接…", "正在扫描 HC-08 设备并订阅数据，请稍候。", "#f5b94a"
    ),
    STATE_CONNECTED: ConnectionView(
        "已连接", "已订阅设备 Notify，正在接收真实心电数据。", "#39d98a"
    ),
    STATE_NOT_FOUND: ConnectionView(
        "未找到设备",
        "未扫描到 HC-08。请确认设备已上电并在附近，然后重新点击“真实蓝牙”。",
        "#ff7a6b",
    ),
    STATE_DISCONNECTED: ConnectionView(
        "连接断开",
        "设备连接中断，或超过 2 秒没有收到数据。可重新点击“真实蓝牙”重连。",
        "#ff7a6b",
    ),
    STATE_FILE: ConnectionView(
        "文件回放", "正在显示 .ECG 文件内容，点击“模拟数据”恢复实时波形。", "#4ea1ff"
    ),
}


def describe_connection(state: str) -> ConnectionView:
    """Return the Chinese label, hint and accent colour for *state*."""

    try:
        return _STATE_VIEWS[state]
    except KeyError:
        raise ValueError("unknown connection state %r" % (state,)) from None


# ---------------------------------------------------------------------------
# Rolling 10 s waveform buffer
# ---------------------------------------------------------------------------

class WaveformBuffer:
    """Keep only the most recent ``window_s`` seconds of microvolt samples."""

    def __init__(
        self,
        sample_rate: int = DEFAULT_SAMPLE_RATE,
        window_s: float = WINDOW_SECONDS,
    ) -> None:
        if sample_rate <= 0:
            raise ValueError("sample_rate must be positive")
        if window_s <= 0:
            raise ValueError("window_s must be positive")
        self.sample_rate = int(sample_rate)
        self.window_s = float(window_s)
        self.capacity = int(round(self.sample_rate * self.window_s))
        self._mv: List[float] = []

    def clear(self) -> None:
        self._mv.clear()

    def extend(self, samples_uv: Iterable[int]) -> None:
        self._mv.extend(value / 1000.0 for value in samples_uv)
        overflow = len(self._mv) - self.capacity
        if overflow > 0:
            del self._mv[:overflow]

    def append_frame(self, frame: EcgFrame) -> bool:
        """Append a waveform frame; status frames are ignored."""

        if not frame.is_waveform:
            return False
        self.extend(frame.samples)
        return True

    @property
    def sample_count(self) -> int:
        return len(self._mv)

    @property
    def window_seconds(self) -> float:
        return self.sample_count / float(self.sample_rate)

    @property
    def values(self) -> Sequence[float]:
        return self._mv


# ---------------------------------------------------------------------------
# Heart-rate formatting
# ---------------------------------------------------------------------------

def hr_display(hr_x10: Optional[int]) -> tuple[str, bool]:
    """Return ``(text, valid)`` for the big heart-rate number."""

    if hr_x10 is None or hr_x10 == HR_INVALID:
        return "—", False
    return "%g" % (hr_x10 / 10.0), True


# ---------------------------------------------------------------------------
# Mock source: existing generator -> encoder -> real parser
# ---------------------------------------------------------------------------

class MockEcgSource:
    """Continuously replay :func:`generate_mock_frames` through the parser.

    The bytes really go through :class:`FrameStreamParser`, so the counters and
    waveform shown in the GUI come from the same path as a live BLE link.
    """

    def __init__(
        self,
        duration_s: float = 1800.0,
        sample_rate: int = DEFAULT_SAMPLE_RATE,
        heart_rate_bpm: float = DEFAULT_HEART_RATE_BPM,
    ) -> None:
        self.sample_rate = int(sample_rate)
        self.heart_rate_bpm = float(heart_rate_bpm)
        self._duration_s = float(duration_s)
        self.parser = FrameStreamParser()
        self._frames = self._make_frames()

    def _make_frames(self):
        return generate_mock_frames(
            duration_s=self._duration_s,
            sample_rate=self.sample_rate,
            heart_rate_bpm=self.heart_rate_bpm,
        )

    def reset(self) -> None:
        self.parser = FrameStreamParser()
        self._frames = self._make_frames()

    def step(self) -> List[EcgFrame]:
        """Emit the next simulated frame and return decoded frames."""

        try:
            frame = next(self._frames)
        except StopIteration:
            # A demo can run for hours; restart the deterministic stream and
            # let the parser resynchronise.
            self._frames = self._make_frames()
            frame = next(self._frames)
        return self.parser.feed(encode_frame(frame))

    @property
    def stats(self) -> ParserStats:
        return self.parser.stats


# ---------------------------------------------------------------------------
# CSV export (delegates to sd_parser.write_csv_rows)
# ---------------------------------------------------------------------------

def export_frames_csv(frames: Iterable[EcgFrame], path: str) -> int:
    """Write every waveform sample of *frames* to *path*, return row count."""

    return write_csv_rows(frames_to_sample_rows(frames), path)


# ---------------------------------------------------------------------------
# .ECG file playback
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class FileTrace:
    """Flattened samples and metadata for the ``.ECG`` playback view."""

    path: str
    samples_mv: List[float]
    duration_s: float
    sample_rate: int
    hr_x10: Optional[int]
    total_samples: int
    bad_blocks: int

    @property
    def hr_text(self) -> str:
        return hr_display(self.hr_x10)[0]


def build_file_trace(path: str) -> FileTrace:
    """Parse a ``.ECG`` file with :func:`parse_ecg_file` for display."""

    parsed = parse_ecg_file(path)
    rows = list(iter_sample_rows(parsed.blocks))
    samples_mv = [uv / 1000.0 for _index, uv, _flags, _hr in rows]
    hr_x10: Optional[int] = None
    if parsed.blocks:
        last = max(parsed.blocks, key=lambda block: block.start_index)
        if last.hr_valid:
            hr_x10 = last.hr_x10
    return FileTrace(
        path=path,
        samples_mv=samples_mv,
        duration_s=parsed.duration_s,
        sample_rate=parsed.header.sample_rate,
        hr_x10=hr_x10,
        total_samples=parsed.total_samples,
        bad_blocks=parsed.bad_blocks,
    )


__all__ = [
    "ConnectionView",
    "FileTrace",
    "MockEcgSource",
    "SOURCE_BLE",
    "SOURCE_MOCK",
    "STATE_CONNECTED",
    "STATE_CONNECTING",
    "STATE_DISCONNECTED",
    "STATE_FILE",
    "STATE_MOCK",
    "STATE_NOT_FOUND",
    "SessionSummary",
    "WINDOW_SECONDS",
    "WaveformBuffer",
    "build_file_trace",
    "describe_connection",
    "export_frames_csv",
    "hr_display",
]