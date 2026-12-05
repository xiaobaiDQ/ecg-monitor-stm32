"""Qt-independent logic behind the PC host GUI.

Everything here is plain Python so it can be unit-tested on a machine without
Qt (see ``tests/pc_host/test_gui_core.py``).  Protocol parsing, mock data,
statistics, CSV export and ``.ECG`` parsing are delegated to the existing
``pc_host`` modules; nothing is re-implemented here.
"""

from __future__ import annotations

import re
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
SOURCE_SERIAL = "serial"

STATE_MOCK = "mock"
STATE_SERIAL_IDLE = "serial_idle"
STATE_CONNECTING = "connecting"
STATE_CONNECTED = "connected"
STATE_OPEN_FAILED = "open_failed"
STATE_DISCONNECTED = "disconnected"
STATE_FILE = "file"

#: JDY-31 SPP serial link defaults (see ADR-005).  Data bits, stop bits and
#: parity stay fixed at 8N1; only the baud rate is selectable.
SERIAL_BAUDRATE = 115200
SERIAL_BYTESIZE = 8
SERIAL_PARITY = "N"
SERIAL_STOPBITS = 1

#: Baud rates offered by the GUI (default :data:`SERIAL_BAUDRATE`).
BAUDRATE_CHOICES = (9600, 19200, 38400, 57600, 115200, 230400)


# ---------------------------------------------------------------------------
# Serial port choices
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class PortChoice:
    """One entry of the serial device dropdown."""

    device: str
    description: str = ""

    @property
    def label(self) -> str:
        """Human-readable ``COM5 · 设备描述`` used in the combo box."""

        description = self.description.strip()
        if not description or description.lower() == "n/a":
            return self.device
        return "%s · %s" % (self.device, description)


def describe_port(device: str, description: str = "") -> PortChoice:
    """Normalise a pyserial port entry for display."""

    device = (device or "").strip()
    if not device:
        raise ValueError("serial port device name must not be empty")
    return PortChoice(device=device, description=(description or "").strip())


def _port_sort_key(port: PortChoice):
    match = re.match(r"^([A-Za-z]*)(\d+)$", port.device)
    if match:
        return (match.group(1).upper(), int(match.group(2)), port.device)
    return (port.device.upper(), 0, port.device)


def build_port_choices(ports: Iterable[object]) -> List[PortChoice]:
    """Convert pyserial ``ListPortInfo`` objects into sorted dropdown entries."""

    choices = []
    for port in ports:
        device = getattr(port, "device", "")
        if not device:
            continue
        choices.append(describe_port(device, getattr(port, "description", "")))
    return sorted(choices, key=_port_sort_key)


def list_serial_ports() -> List[PortChoice]:
    """Enumerate serial ports via ``pyserial.tools.list_ports``.

    ``pyserial`` is imported lazily so importing this module (and its unit
    tests) still works on a bare Python without the optional runtime package.
    """

    try:
        from serial.tools import list_ports  # type: ignore[import-not-found]
    except ImportError as exc:  # pragma: no cover - environment dependent
        raise RuntimeError(
            "未安装 pyserial，无法列举串口；请先安装 pc_host/requirements.txt"
        ) from exc
    return build_port_choices(list_ports.comports())


def normalize_port_text(text: str) -> str:
    """Turn a combo-box label or a hand-typed name into a serial port name.

    The port dropdown is editable so an operator can type ``COM7`` even when
    the device is not enumerated yet.  A selected entry shows ``COM5 · 描述``;
    only the part before the middle dot is the actual port name.
    """

    value = (text or "").strip()
    if "·" in value:
        value = value.split("·", 1)[0].strip()
    if not value:
        raise ValueError("请选择或手动输入串口名（例如 COM7）")
    if any(character.isspace() for character in value):
        raise ValueError("串口名不能包含空格：%r" % text)
    if len(value) > 260:
        raise ValueError("串口名过长：%r" % value)

    match = re.fullmatch(r"(?i)com(\d+)", value)
    if match:
        return "COM%d" % int(match.group(1))
    return value


def resolve_port_device(text: str, choices: Sequence[PortChoice]) -> str:
    """Return the device behind *text*, which may be a label or a typed name."""

    raw = (text or "").strip()
    for choice in choices:
        if raw == choice.label:
            return choice.device
    return normalize_port_text(raw)


def normalize_baudrate(value) -> int:
    """Validate a baud rate against :data:`BAUDRATE_CHOICES`."""

    try:
        baudrate = int(str(value).strip())
    except (TypeError, ValueError):
        raise ValueError("波特率必须是整数：%r" % (value,)) from None
    if baudrate not in BAUDRATE_CHOICES:
        allowed = "、".join(str(item) for item in BAUDRATE_CHOICES)
        raise ValueError("不支持的波特率 %d；可选：%s" % (baudrate, allowed))
    return baudrate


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
        "内置数据", "当前使用内置心电流，无需连接设备。", "#39d98a"
    ),
    STATE_SERIAL_IDLE: ConnectionView(
        "未连接", "请选择串口设备，然后点击“连接”。", "#93a6b9"
    ),
    STATE_CONNECTING: ConnectionView(
        "正在连接", "正在打开串口，请稍候。", "#f5b94a"
    ),
    STATE_CONNECTED: ConnectionView(
        "已连接", "串口已打开，正在接收真实心电数据。", "#39d98a"
    ),
    STATE_OPEN_FAILED: ConnectionView(
        "串口打开失败",
        "无法打开所选串口。请确认串口号正确、设备已上电，且没有被其他程序占用，然后重试。",
        "#ff7a6b",
    ),
    STATE_DISCONNECTED: ConnectionView(
        "连接断开",
        "超过 2 秒没有收到有效数据，串口已自动关闭。可重新点击“连接”重连。",
        "#ff7a6b",
    ),
    STATE_FILE: ConnectionView(
        "文件回放",
        "正在显示 .ECG 文件内容，点击“串口设备”或“连接”返回实时波形。",
        "#4ea1ff",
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
# Display decimation
# ---------------------------------------------------------------------------

def decimate_min_max(
    values: Sequence[float], max_points: int
) -> tuple[List[int], List[float]]:
    """Reduce *values* to at most *max_points* samples, keeping every extreme.

    The 10 s buffer holds 2500 samples but the plot is only about a thousand
    pixels wide.  Each bucket keeps its minimum and maximum in time order, so
    peaks and troughs are never lost; the first and last samples are always
    kept so the trace still reaches both edges of the window.
    """

    if max_points < 2:
        raise ValueError("max_points must be at least 2")
    count = len(values)
    if count <= max_points:
        return list(range(count)), list(values)

    # Reserve room for the two edge samples so the result still satisfies the
    # ``max_points`` contract.
    buckets = max(1, (max_points - 2) // 2)
    size = -(-count // buckets)  # ceil(count / buckets)
    indices: List[int] = []
    reduced: List[float] = []
    for start in range(0, count, size):
        chunk = values[start:start + size]
        if not chunk:
            continue
        low = high = 0
        for offset in range(1, len(chunk)):
            if chunk[offset] < chunk[low]:
                low = offset
            if chunk[offset] > chunk[high]:
                high = offset
        for offset in (low, high) if low <= high else (high, low):
            indices.append(start + offset)
            reduced.append(chunk[offset])

    if indices[0] != 0:
        indices.insert(0, 0)
        reduced.insert(0, values[0])
    if indices[-1] != count - 1:
        indices.append(count - 1)
        reduced.append(values[count - 1])
    return indices[:max_points], reduced[:max_points]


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
    "BAUDRATE_CHOICES",
    "MockEcgSource",
    "PortChoice",
    "SERIAL_BAUDRATE",
    "SERIAL_BYTESIZE",
    "SERIAL_PARITY",
    "SERIAL_STOPBITS",
    "SOURCE_MOCK",
    "SOURCE_SERIAL",
    "STATE_CONNECTED",
    "STATE_CONNECTING",
    "STATE_DISCONNECTED",
    "STATE_FILE",
    "STATE_MOCK",
    "STATE_OPEN_FAILED",
    "STATE_SERIAL_IDLE",
    "SessionSummary",
    "WINDOW_SECONDS",
    "WaveformBuffer",
    "build_file_trace",
    "build_port_choices",
    "describe_connection",
    "describe_port",
    "decimate_min_max",
    "export_frames_csv",
    "hr_display",
    "list_serial_ports",
    "normalize_baudrate",
    "normalize_port_text",
    "resolve_port_device",
]