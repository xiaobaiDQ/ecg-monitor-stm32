"""Qt background thread that reads the ECG byte stream from a serial port.

JDY-31 (Bluetooth 3.0 SPP) appears to Windows as a normal COM port, so the GUI
opens it with ``pyserial`` instead of ``bleak``.  The worker only ever reads:
no byte is written to the device.

The 2 s link-timeout judgement is not re-implemented here; it comes from
:meth:`pc_host.protocol.FrameStreamParser.poll_link_timeout`, the same code the
BLE receiver and the offline tests use.
"""

from __future__ import annotations

import threading
import time
from typing import Callable, Optional

from PySide6.QtCore import QThread, Signal

from ..protocol import LINK_TIMEOUT_S, FrameStreamParser
from .core import (
    SERIAL_BAUDRATE,
    SERIAL_BYTESIZE,
    SERIAL_PARITY,
    SERIAL_STOPBITS,
)

__all__ = ["SerialWorker"]


class SerialWorker(QThread):
    """Open one serial port and stream decoded frames to the GUI thread."""

    frame_received = Signal(object)  # EcgFrame
    stats_changed = Signal(object)  # dict snapshot of ParserStats
    connected = Signal(str)  # port name
    failed = Signal(str, str)  # kind ("open_failed" / "disconnected"), message

    def __init__(
        self,
        port: str,
        baudrate: int = SERIAL_BAUDRATE,
        read_timeout_s: float = 0.1,
        stats_interval_s: float = 0.25,
        serial_factory: Optional[Callable[[str, int], object]] = None,
        time_source: Optional[Callable[[], float]] = None,
        parent=None,
    ) -> None:
        super().__init__(parent)
        self.port = port
        self.baudrate = int(baudrate)
        self.read_timeout_s = float(read_timeout_s)
        self.stats_interval_s = float(stats_interval_s)
        self._serial_factory = serial_factory
        self._time_source = time_source or time.monotonic
        self._stop_requested = False
        self._handle = None
        self._handle_lock = threading.Lock()

    # -- called from the GUI thread ----------------------------------------

    def stop(self) -> None:
        """Ask the read loop to close the port and exit as soon as possible."""

        self._stop_requested = True

    def force_close(self) -> None:
        """Close the port handle from any thread.

        Used as a last resort when the read thread does not finish in time
        (for example a driver that blocks during ``serial.Serial(...)``).
        Closing an already closed handle is harmless.
        """

        with self._handle_lock:
            handle = self._handle
        if handle is not None:
            try:
                handle.close()
            except Exception:  # pragma: no cover - best effort
                pass

    def _set_handle(self, handle) -> None:
        with self._handle_lock:
            self._handle = handle

    # -- serial plumbing ----------------------------------------------------

    def _open_port(self):
        if self._serial_factory is not None:
            return self._serial_factory(self.port, self.baudrate)

        import serial  # imported lazily so the rest of the GUI stays usable

        return serial.Serial(
            port=self.port,
            baudrate=self.baudrate,
            bytesize=SERIAL_BYTESIZE,
            parity=SERIAL_PARITY,
            stopbits=SERIAL_STOPBITS,
            timeout=self.read_timeout_s,
            write_timeout=self.read_timeout_s,
        )

    # -- QThread entry point ------------------------------------------------

    def run(self) -> None:  # noqa: D401 - Qt override
        try:
            handle = self._open_port()
        except ModuleNotFoundError as exc:
            self.failed.emit(
                "open_failed",
                "未安装 pyserial（%s）；请先安装 pc_host/requirements.txt" % exc,
            )
            return
        except Exception as exc:  # serial.SerialException / OSError / ValueError
            self.failed.emit(
                "open_failed", "%s: %s" % (type(exc).__name__, exc)
            )
            return

        self._set_handle(handle)
        parser = FrameStreamParser()
        opened_at = self._time_source()
        self.connected.emit(self.port)
        try:
            self._read_loop(handle, parser, opened_at)
        except Exception as exc:  # unplugged adapter, driver reset, ...
            self.failed.emit(
                "disconnected", "%s: %s" % (type(exc).__name__, exc)
            )
        finally:
            try:
                handle.close()
            except Exception:  # pragma: no cover - best effort
                pass
            self.stats_changed.emit(parser.stats.as_dict())

    def _read_loop(
        self,
        handle,
        parser: FrameStreamParser,
        opened_at: float,
    ) -> None:
        last_stats = self._time_source()
        while not self._stop_requested:
            chunk = handle.read(256)
            now = self._time_source()

            if chunk:
                for frame in parser.feed(bytes(chunk), now):
                    self.frame_received.emit(frame)
            else:
                # ``feed`` also polls the timeout, but a silent link sends no
                # data to feed, so it has to be polled on every idle read.
                parser.poll_link_timeout(now)

            if parser.take_link_loss():
                self.failed.emit("disconnected", "超过 2 秒未收到有效数据")
                return

            # ``poll_link_timeout()`` only arms itself after the first valid
            # frame, so a port that opens but never delivers data would stay
            # "connected" forever.  Measure the silence from the successful
            # open as well, using the same protocol timeout constant.
            if (
                parser.stats.frames_total == 0
                and now - opened_at > LINK_TIMEOUT_S
            ):
                self.failed.emit(
                    "disconnected",
                    "串口已打开，但超过 2 秒没有收到有效数据",
                )
                return

            if now - last_stats >= self.stats_interval_s:
                self.stats_changed.emit(parser.stats.as_dict())
                last_stats = now
