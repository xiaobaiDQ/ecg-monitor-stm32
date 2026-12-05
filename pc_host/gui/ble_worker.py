"""Qt thread wrapper around :class:`pc_host.ble_receiver.EcgBleReceiver`.

The receiver is asyncio based; this worker owns a private event loop so the Qt
GUI thread never blocks.  It emits decoded frames, periodic parser statistics
and a Chinese-friendly failure kind (``not_found`` / ``disconnected``).

Only used when the user switches the GUI to the real BLE source.
"""

from __future__ import annotations

import asyncio
import threading
from typing import Optional

from PySide6.QtCore import QThread, Signal

from ..ble_receiver import (
    BleUnavailableError,
    EcgBleReceiver,
    ReceiverConfig,
)


class BleWorker(QThread):
    """Scan, connect and stream one BLE device in a background thread."""

    frame_received = Signal(object)  # EcgFrame
    stats_changed = Signal(object)  # dict snapshot of ParserStats
    connected = Signal()
    failed = Signal(str, str)  # kind, message

    def __init__(self, config: ReceiverConfig, parent=None) -> None:
        super().__init__(parent)
        self.config = config
        self._loop: Optional[asyncio.AbstractEventLoop] = None
        self._stop_event: Optional[asyncio.Event] = None
        self._stop_requested = False
        self._frames_seen = 0
        self._connected_emitted = False

    # -- called from the GUI thread ----------------------------------------

    def stop(self) -> None:
        """Ask the worker loop to abandon the connection and exit."""

        self._stop_requested = True
        loop = self._loop
        event = self._stop_event
        if loop is not None and event is not None:
            loop.call_soon_threadsafe(event.set)

    # -- receiver callback (worker thread) ---------------------------------

    def _on_frame(self, frame) -> None:
        self._frames_seen += 1
        if not self._connected_emitted:
            self._connected_emitted = True
            self.connected.emit()
        self.frame_received.emit(frame)

    # -- QThread entry point ------------------------------------------------

    def run(self) -> None:  # noqa: D401 - Qt override
        loop = asyncio.new_event_loop()
        self._loop = loop
        asyncio.set_event_loop(loop)
        try:
            loop.run_until_complete(self._main())
        except BleUnavailableError as exc:
            self.failed.emit(self._failure_kind(), str(exc))
        except Exception as exc:  # pragma: no cover - hardware dependent
            self.failed.emit(
                self._failure_kind(), "%s: %s" % (type(exc).__name__, exc)
            )
        finally:
            try:
                loop.run_until_complete(loop.shutdown_asyncgens())
            except Exception:  # pragma: no cover - best effort
                pass
            loop.close()
            self._loop = None

    def _failure_kind(self) -> str:
        return "disconnected" if self._frames_seen else "not_found"

    async def _main(self) -> None:
        self._stop_event = asyncio.Event()
        if self._stop_requested:
            return

        receiver = EcgBleReceiver(config=self.config, on_frame=self._on_frame)
        run_task = asyncio.create_task(receiver.run())
        link_lost = False

        try:
            while not run_task.done():
                await asyncio.sleep(0.25)
                self.stats_changed.emit(receiver.parser.stats.as_dict())
                if self._stop_requested:
                    break
                if receiver.parser.take_link_loss():
                    link_lost = True
                    break

            if run_task.done():
                run_task.result()  # re-raise scan/connect errors
                if self._connected_emitted:
                    self.failed.emit("disconnected", "设备数据流已结束")
                return

            run_task.cancel()
            try:
                await run_task
            except asyncio.CancelledError:
                pass
            if link_lost:
                self.failed.emit("disconnected", "超过 2 秒未收到设备数据")
        finally:
            if not run_task.done():
                run_task.cancel()
                try:
                    await run_task
                except (asyncio.CancelledError, Exception):
                    pass


__all__ = ["BleWorker"]