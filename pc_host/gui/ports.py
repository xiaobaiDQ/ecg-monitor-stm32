"""Serial-port labels and Windows Bluetooth device-name lookup (no Qt).

The GUI shows one dropdown entry per serial port.  For a Bluetooth SPP port
(the JDY-31 link) the Windows description is the same generic string for every
paired device, so the label uses the paired Bluetooth device's friendly name
instead.  For example::

    COM5 · JDY-31-SPP

``pyserial`` reports the Bluetooth address inside ``ListPortInfo.hwid``.  On
Windows the paired device lives under
``HKLM\\SYSTEM\\CurrentControlSet\\Enum\\BTHENUM\\Dev_<address>`` and its
``FriendlyName`` value is what Device Manager shows.

Everything in this module is Qt independent so the parsing and the fallback
rules can be unit-tested on any platform.  The Windows registry is never
touched on other systems, and any lookup error degrades to the plain port name.
"""

from __future__ import annotations

import re
import sys
import time
from dataclasses import dataclass
from typing import Callable, Iterable, List, Optional

#: Registry root that holds paired Bluetooth device nodes.
_BTHENUM_REGISTRY_ROOT = r"SYSTEM\CurrentControlSet\Enum\BTHENUM"

#: ``DEV_220C180B35B0`` form of a Bluetooth hardware id.
_BT_DEV_RE = re.compile(r"DEV_([0-9A-Fa-f]{12})", re.IGNORECASE)
#: SPP service instance form: ``...&0&220C180B35B0_C00000000``.
_BT_INSTANCE_RE = re.compile(r"&0&([0-9A-Fa-f]{12})(?:_|$)")
#: The all-zero address Windows uses for local/placeholder adapters.
_BT_ZERO_ADDRESS = "000000000000"

#: Give the whole dropdown at most this long to resolve names at startup.
DEFAULT_LOOKUP_BUDGET_S = 0.75

DeviceNameReader = Callable[[str], Optional[str]]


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


def is_bluetooth_hwid(hwid: str) -> bool:
    """Return ``True`` when *hwid* belongs to a Bluetooth serial service."""

    return "BTHENUM" in (hwid or "").upper()


def bluetooth_address(hwid: str) -> Optional[str]:
    """Extract the paired device address from a Bluetooth serial ``hwid``.

    Returns ``None`` for a non-Bluetooth port or for the placeholder all-zero
    address Windows reports for some virtual adapters.
    """

    if not is_bluetooth_hwid(hwid):
        return None
    match = _BT_DEV_RE.search(hwid) or _BT_INSTANCE_RE.search(hwid)
    if match is None:
        return None
    address = match.group(1).upper()
    if address == _BT_ZERO_ADDRESS:
        return None
    return address


def _read_friendly_name(key) -> Optional[str]:
    """Read ``FriendlyName`` from an open registry key, if present."""

    import winreg

    try:
        value, _kind = winreg.QueryValueEx(key, "FriendlyName")
    except OSError:
        return None
    text = str(value).strip()
    return text or None


def windows_bluetooth_device_name(
    address: str,
    *,
    platform: Optional[str] = None,
    open_key: Optional[Callable[..., object]] = None,
) -> Optional[str]:
    """Return the Windows friendly name for paired Bluetooth *address*.

    ``platform`` and ``open_key`` are injectable so the failure paths can be
    tested without a real Windows device.  Any exception is swallowed: the
    caller shows the plain port name instead of failing to start.
    """

    if (platform or sys.platform) != "win32":
        return None
    if not re.fullmatch(r"[0-9A-Fa-f]{12}", address or ""):
        return None
    address = address.upper()

    try:
        import winreg

        opener = open_key or winreg.OpenKey
        path = "%s\\Dev_%s" % (_BTHENUM_REGISTRY_ROOT, address)
        with opener(winreg.HKEY_LOCAL_MACHINE, path) as key:
            name = _read_friendly_name(key)
            if name:
                return name
            # Device Manager stores the name on the child instance node.
            for index in range(winreg.QueryInfoKey(key)[0]):
                with opener(key, winreg.EnumKey(key, index)) as child:
                    name = _read_friendly_name(child)
                    if name:
                        return name
    except Exception:  # noqa: BLE001 - missing key, denied access, API error
        return None
    return None


class BluetoothNameResolver:
    """Callable wrapper that caches names and respects a startup time budget."""

    def __init__(
        self,
        lookup: Optional[DeviceNameReader] = None,
        *,
        budget_s: float = DEFAULT_LOOKUP_BUDGET_S,
        clock: Callable[[], float] = time.monotonic,
    ) -> None:
        self._lookup = lookup or windows_bluetooth_device_name
        self._budget_s = float(budget_s)
        self._clock = clock
        self._started_at: Optional[float] = None
        self._cache = {}

    def __call__(self, address: str) -> Optional[str]:
        key = (address or "").upper()
        if not key:
            return None
        if key in self._cache:
            return self._cache[key]
        now = self._clock()
        if self._started_at is None:
            self._started_at = now
        elif now - self._started_at > self._budget_s:
            # Do not let a slow/instrumented lookup delay every startup.
            return None
        try:
            name = self._lookup(key)
        except Exception:  # noqa: BLE001 - a failed name lookup is only cosmetic
            name = None
        name = name.strip() if isinstance(name, str) and name.strip() else None
        self._cache[key] = name
        return name


def build_port_choices(
    ports: Iterable[object],
    device_name_reader: Optional[DeviceNameReader] = None,
) -> List[PortChoice]:
    """Convert pyserial ``ListPortInfo`` objects into sorted dropdown entries.

    Bluetooth ports use the paired device name when one can be read; every
    other port keeps its pyserial description.  If the Bluetooth name cannot
    be resolved the entry is the bare port name (``COM5``), never an error.
    """

    reader = device_name_reader or BluetoothNameResolver()
    choices = []
    for port in ports:
        device = getattr(port, "device", "")
        if not device:
            continue
        hwid = getattr(port, "hwid", "") or ""
        if is_bluetooth_hwid(hwid):
            address = bluetooth_address(hwid)
            name = None
            if address:
                try:
                    name = reader(address)
                except Exception:  # noqa: BLE001 - display must never fail
                    name = None
            choices.append(describe_port(device, name or ""))
        else:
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


def resolve_port_device(text: str, choices: Iterable[PortChoice]) -> str:
    """Return the device behind *text*, which may be a label or a typed name."""

    raw = (text or "").strip()
    for choice in choices:
        if raw == choice.label:
            return choice.device
    return normalize_port_text(raw)


__all__ = [
    "BluetoothNameResolver",
    "DEFAULT_LOOKUP_BUDGET_S",
    "PortChoice",
    "bluetooth_address",
    "build_port_choices",
    "describe_port",
    "is_bluetooth_hwid",
    "list_serial_ports",
    "normalize_port_text",
    "resolve_port_device",
    "windows_bluetooth_device_name",
]