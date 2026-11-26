"""BLE receiver skeleton for the ECG uplink, built on ``bleak``.

Design notes (engineering plan v2, section 7.5):

* ``bleak`` is imported lazily. The protocol and SD modules, the offline
  ``--mock`` mode and the unit tests must keep working when it is absent.
* Service / characteristic UUIDs of the HC-08 module are **not** hard-coded.
  The real UUIDs must be confirmed against a physical scan, so the receiver
  walks every service and subscribes to each characteristic that advertises
  the ``notify`` property.
* The host only receives; it never writes control commands back to the device.
"""

from __future__ import annotations

import asyncio
from dataclasses import dataclass
from typing import Callable, List, Optional

from .protocol import EcgFrame, FrameStreamParser, ParserStats

DEFAULT_NAME_PREFIX = "HC-08"


class BleUnavailableError(RuntimeError):
    """Raised when ``bleak`` is missing or no notify characteristic is found."""


def _import_bleak():
    try:  # pragma: no cover - exercised only with the optional dependency
        import bleak  # type: ignore
    except ImportError as exc:  # pragma: no cover
        raise BleUnavailableError(
            "bleak is not installed; run: "
            "python -m pip install -r pc_host/requirements.txt"
        ) from exc
    return bleak


@dataclass
class ReceiverConfig:
    """Connection parameters; UUIDs are discovered, never assumed."""

    name_prefix: str = DEFAULT_NAME_PREFIX
    scan_timeout_s: float = 10.0
    poll_interval_s: float = 0.25


class EcgBleReceiver:
    """Discover an ECG device and pipe notifications into the parser."""

    def __init__(
        self,
        config: Optional[ReceiverConfig] = None,
        parser: Optional[FrameStreamParser] = None,
        on_frame: Optional[Callable[[EcgFrame], None]] = None,
    ) -> None:
        self.config = config or ReceiverConfig()
        self.parser = parser or FrameStreamParser()
        self.on_frame = on_frame
        self.frames: List[EcgFrame] = []

    # -- notification plumbing ---------------------------------------------

    def handle_notification(self, _characteristic, data) -> None:
        """Callback passed to ``start_notify``; may receive partial frames."""

        for frame in self.parser.feed(bytes(data)):
            self.frames.append(frame)
            if self.on_frame is not None:
                self.on_frame(frame)

    @staticmethod
    def notify_characteristics(client):
        """Yield every characteristic advertising the ``notify`` property."""

        for service in client.services:
            for characteristic in service.characteristics:
                if "notify" in characteristic.properties:
                    yield characteristic

    # -- async entry point --------------------------------------------------

    async def run(self, duration_s: Optional[float] = None) -> ParserStats:
        """Scan, connect, subscribe, and receive for *duration_s* seconds.

        ``duration_s=None`` runs until the client disconnects or the caller
        cancels the task.
        """

        bleak = _import_bleak()

        device = await bleak.BleakScanner.find_device_by_filter(
            lambda dev, _advertisement: bool(dev.name)
            and dev.name.startswith(self.config.name_prefix),
            timeout=self.config.scan_timeout_s,
        )
        if device is None:
            raise BleUnavailableError(
                "no BLE device with name prefix %r found"
                % self.config.name_prefix
            )

        stopped = asyncio.Event()
        watchdog = asyncio.create_task(self._watchdog(stopped))

        try:
            async with bleak.BleakClient(device) as client:
                subscribed = []
                for characteristic in self.notify_characteristics(client):
                    await client.start_notify(
                        characteristic, self.handle_notification
                    )
                    subscribed.append(characteristic)
                if not subscribed:
                    raise BleUnavailableError(
                        "device %r exposes no notify characteristic"
                        % self.config.name_prefix
                    )

                if duration_s is None:
                    await stopped.wait()
                else:
                    await asyncio.sleep(duration_s)

                for characteristic in subscribed:
                    try:
                        await client.stop_notify(characteristic)
                    except Exception:  # pragma: no cover - best-effort cleanup
                        pass
        finally:
            stopped.set()
            watchdog.cancel()
            try:
                await watchdog
            except asyncio.CancelledError:  # pragma: no cover
                pass

        return self.parser.stats

    async def _watchdog(self, stopped: asyncio.Event) -> None:
        """Fire the 2 s link-loss check while the notification stream runs."""

        while not stopped.is_set():
            self.parser.poll_link_timeout()
            try:
                await asyncio.wait_for(
                    stopped.wait(), timeout=self.config.poll_interval_s
                )
            except asyncio.TimeoutError:
                continue


__all__ = [
    "BleUnavailableError",
    "DEFAULT_NAME_PREFIX",
    "EcgBleReceiver",
    "ReceiverConfig",
]