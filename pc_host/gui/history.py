"""Remember the last serial port that actually delivered data (no Qt).

The GUI records the port and baud rate on the first decoded frame and selects
them again on the next start.  The file is per-user and machine-local, so the
same code still works when the worktree is copied or moved.  Every read/write
is best effort: a missing, unreadable or corrupt file simply means "no
history", never a startup failure.
"""

from __future__ import annotations

import json
import os
import sys
from dataclasses import dataclass
from typing import Optional

from .core import SERIAL_BAUDRATE, normalize_baudrate, normalize_port_text

_HISTORY_FILENAME = "last_connection.json"


@dataclass(frozen=True)
class LastConnection:
    """One successful ``(port, baudrate)`` pair."""

    port: str
    baudrate: int


@dataclass(frozen=True)
class InitialConnection:
    """What the window should select before the operator touches anything."""

    port: Optional[str] = None
    baudrate: int = SERIAL_BAUDRATE
    auto_connect: bool = False


def default_history_path() -> str:
    """Return the per-user history file for this machine."""

    if sys.platform == "win32":
        base = os.environ.get("LOCALAPPDATA") or os.environ.get("APPDATA")
        if base:
            return os.path.join(base, "ECG Monitor", _HISTORY_FILENAME)
        return os.path.join(os.path.expanduser("~"), ".ecg_monitor", _HISTORY_FILENAME)
    return os.path.join(
        os.path.expanduser("~"), ".config", "ecg_monitor", _HISTORY_FILENAME
    )


def load_last_connection(path: Optional[str] = None) -> Optional[LastConnection]:
    """Load the saved connection, returning ``None`` for any bad input."""

    target = path or default_history_path()
    try:
        with open(target, "r", encoding="utf-8") as handle:
            data = json.load(handle)
        if not isinstance(data, dict):
            return None
        port = normalize_port_text(str(data.get("port", "")))
        baudrate = normalize_baudrate(data.get("baudrate"))
    except (OSError, ValueError, TypeError, json.JSONDecodeError):
        return None
    return LastConnection(port=port, baudrate=baudrate)


def save_last_connection(
    connection: LastConnection, path: Optional[str] = None
) -> bool:
    """Write *connection* atomically; return ``False`` if it cannot be saved."""

    target = path or default_history_path()
    try:
        port = normalize_port_text(connection.port)
        baudrate = normalize_baudrate(connection.baudrate)
    except (ValueError, TypeError):
        return False

    directory = os.path.dirname(os.path.abspath(target))
    temporary = target + ".tmp"
    try:
        os.makedirs(directory, exist_ok=True)
        with open(temporary, "w", encoding="utf-8") as handle:
            json.dump(
                {"port": port, "baudrate": baudrate},
                handle,
                ensure_ascii=False,
                indent=2,
            )
            handle.write("\n")
        os.replace(temporary, target)
    except OSError:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        return False
    return True


def resolve_initial_connection(
    cli_port: Optional[str] = None,
    cli_baudrate: int = SERIAL_BAUDRATE,
    history: Optional[LastConnection] = None,
) -> InitialConnection:
    """Decide the startup selection.

    The command line always wins (and keeps its auto-connect behaviour).  With
    no ``--port`` a saved history preselects the last good port, but never
    connects by itself.  Without history nothing is preselected.
    """

    try:
        baudrate = normalize_baudrate(cli_baudrate)
    except (ValueError, TypeError):
        baudrate = SERIAL_BAUDRATE

    port = (cli_port or "").strip()
    if port:
        return InitialConnection(port=port, baudrate=baudrate, auto_connect=True)
    if history is not None:
        return InitialConnection(
            port=history.port, baudrate=history.baudrate, auto_connect=False
        )
    return InitialConnection(port=None, baudrate=baudrate, auto_connect=False)


__all__ = [
    "InitialConnection",
    "LastConnection",
    "default_history_path",
    "load_last_connection",
    "resolve_initial_connection",
    "save_last_connection",
]