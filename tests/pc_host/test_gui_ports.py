"""T-017: port labels, Bluetooth name lookup and startup history (no Qt)."""

import json
import os
import tempfile
import unittest
from types import SimpleNamespace

from pc_host.gui.history import (
    LastConnection,
    load_last_connection,
    resolve_initial_connection,
    save_last_connection,
)
from pc_host.gui.ports import (
    BluetoothNameResolver,
    bluetooth_address,
    build_port_choices,
    is_bluetooth_hwid,
    windows_bluetooth_device_name,
)

JDY_HWID = (
    r"BTHENUM\{00001101-0000-1000-8000-00805F9B34FB}_LOCALMFG&0046"
    r"\A&72E0A93&0&220C180B35B0_C00000000"
)
HEADSET_HWID = (
    r"BTHENUM\{00001101-0000-1000-8000-00805F9B34FB}_VID&000105D6_PID&000A"
    r"\A&72E0A93&0&84AC60217928_C00000000"
)
ZERO_HWID = (
    r"BTHENUM\{00001101-0000-1000-8000-00805F9B34FB}_LOCALMFG&0000"
    r"\A&72E0A93&0&000000000000_00000000"
)
USB_HWID = "USB VID:PID=1A86:7523 SER=12345678"


def _port(device, hwid="", description=None):
    if description is None:
        description = "蓝牙链接上的标准串行 (%s)" % device
    return SimpleNamespace(device=device, hwid=hwid, description=description)


class BluetoothAddressTests(unittest.TestCase):
    def test_bluetooth_hwid_is_recognised(self):
        self.assertTrue(is_bluetooth_hwid(JDY_HWID))
        self.assertTrue(is_bluetooth_hwid(HEADSET_HWID))
        self.assertFalse(is_bluetooth_hwid(USB_HWID))
        self.assertFalse(is_bluetooth_hwid(""))

    def test_address_is_extracted_from_the_service_instance(self):
        self.assertEqual(bluetooth_address(JDY_HWID), "220C180B35B0")
        self.assertEqual(bluetooth_address(HEADSET_HWID), "84AC60217928")

    def test_dev_form_is_also_accepted(self):
        hwid = r"BTHENUM\DEV_220c180b35b0\A&1&0&BluetoothDevice_220c180b35b0"
        self.assertEqual(bluetooth_address(hwid), "220C180B35B0")

    def test_placeholder_zero_address_and_non_bluetooth_are_ignored(self):
        self.assertIsNone(bluetooth_address(ZERO_HWID))
        self.assertIsNone(bluetooth_address(USB_HWID))


class PortLabelTests(unittest.TestCase):
    def test_bluetooth_port_uses_the_paired_device_name(self):
        choices = build_port_choices(
            [_port("COM5", JDY_HWID)], lambda address: "JDY-31-SPP"
        )
        self.assertEqual(choices[0].device, "COM5")
        self.assertEqual(choices[0].label, "COM5 · JDY-31-SPP")

    def test_same_generic_description_is_disambiguated_by_device_name(self):
        names = {"220C180B35B0": "JDY-31-SPP", "84AC60217928": "QCY H3S"}
        choices = build_port_choices(
            [_port("COM3", HEADSET_HWID), _port("COM5", JDY_HWID)],
            lambda address: names.get(address),
        )
        self.assertEqual(
            [choice.label for choice in choices],
            ["COM3 · QCY H3S", "COM5 · JDY-31-SPP"],
        )

    def test_non_bluetooth_port_keeps_its_own_description(self):
        choices = build_port_choices(
            [
                _port(
                    "COM7",
                    USB_HWID,
                    "USB-SERIAL CH340 (COM7)",
                )
            ],
            lambda _address: self.fail("USB ports must not be looked up"),
        )
        self.assertEqual(choices[0].label, "COM7 · USB-SERIAL CH340 (COM7)")

    def test_lookup_failure_still_lists_every_port_as_bare_names(self):
        def broken(_address):
            raise OSError("access denied")

        choices = build_port_choices(
            [
                _port("COM3", HEADSET_HWID),
                _port("COM5", JDY_HWID),
                _port("COM7", USB_HWID, "USB-SERIAL CH340"),
            ],
            broken,
        )
        self.assertEqual([choice.device for choice in choices], ["COM3", "COM5", "COM7"])
        self.assertEqual(choices[0].label, "COM3")
        self.assertEqual(choices[1].label, "COM5")
        self.assertEqual(choices[2].label, "COM7 · USB-SERIAL CH340")

    def test_placeholder_bluetooth_port_does_not_show_the_generic_text(self):
        choices = build_port_choices([_port("COM4", ZERO_HWID)], lambda _a: "nope")
        self.assertEqual(choices[0].label, "COM4")

    def test_no_reader_falls_back_to_bare_names_without_raising(self):
        choices = build_port_choices([_port("COM5", JDY_HWID)])
        self.assertEqual(choices[0].device, "COM5")
        self.assertTrue(choices[0].label.startswith("COM5"))

    def test_non_windows_platform_returns_no_name(self):
        self.assertIsNone(
            windows_bluetooth_device_name("220C180B35B0", platform="linux")
        )

    def test_registry_open_failure_returns_no_name(self):
        def failing_open(*_args, **_kwargs):
            raise OSError("no such key")

        self.assertIsNone(
            windows_bluetooth_device_name(
                "220C180B35B0", platform="win32", open_key=failing_open
            )
        )

    def test_lookup_budget_stops_calling_a_slow_reader(self):
        times = iter([0.0, 10.0])
        calls = []

        def lookup(address):
            calls.append(address)
            return "name-" + address

        resolver = BluetoothNameResolver(
            lookup, budget_s=0.75, clock=lambda: next(times)
        )
        self.assertEqual(resolver("220C180B35B0"), "name-220C180B35B0")
        self.assertIsNone(resolver("84AC60217928"))
        self.assertEqual(calls, ["220C180B35B0"])

    def test_lookup_is_cached(self):
        calls = []
        resolver = BluetoothNameResolver(
            lambda address: calls.append(address) or "JDY-31-SPP"
        )
        self.assertEqual(resolver("220C180B35B0"), "JDY-31-SPP")
        self.assertEqual(resolver("220C180B35B0"), "JDY-31-SPP")
        self.assertEqual(calls, ["220C180B35B0"])


class HistoryTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)
        self.path = os.path.join(self._tmp.name, "nested", "last_connection.json")

    def test_round_trip(self):
        self.assertTrue(save_last_connection(LastConnection("COM5", 115200), self.path))
        self.assertEqual(
            load_last_connection(self.path), LastConnection("COM5", 115200)
        )
        with open(self.path, "r", encoding="utf-8") as handle:
            self.assertEqual(
                json.load(handle), {"port": "COM5", "baudrate": 115200}
            )

    def test_missing_file_means_no_history(self):
        self.assertIsNone(load_last_connection(self.path))

    def test_corrupt_file_means_no_history(self):
        os.makedirs(os.path.dirname(self.path))
        with open(self.path, "w", encoding="utf-8") as handle:
            handle.write("{not json")
        self.assertIsNone(load_last_connection(self.path))

    def test_invalid_saved_values_are_ignored(self):
        os.makedirs(os.path.dirname(self.path))
        with open(self.path, "w", encoding="utf-8") as handle:
            json.dump({"port": "COM5", "baudrate": 12345}, handle)
        self.assertIsNone(load_last_connection(self.path))

        with open(self.path, "w", encoding="utf-8") as handle:
            json.dump({"port": "", "baudrate": 115200}, handle)
        self.assertIsNone(load_last_connection(self.path))

    def test_invalid_connection_is_not_written(self):
        self.assertFalse(save_last_connection(LastConnection("", 115200), self.path))
        self.assertFalse(load_last_connection(self.path))

    def test_no_history_and_no_cli_selects_nothing(self):
        initial = resolve_initial_connection(None, 115200, None)
        self.assertIsNone(initial.port)
        self.assertEqual(initial.baudrate, 115200)
        self.assertFalse(initial.auto_connect)

    def test_history_preselects_port_and_baud_without_auto_connecting(self):
        initial = resolve_initial_connection(
            None, 115200, LastConnection("COM5", 9600)
        )
        self.assertEqual((initial.port, initial.baudrate), ("COM5", 9600))
        self.assertFalse(initial.auto_connect)

    def test_command_line_port_wins_over_history_and_auto_connects(self):
        initial = resolve_initial_connection(
            "COM7", 230400, LastConnection("COM5", 9600)
        )
        self.assertEqual((initial.port, initial.baudrate), ("COM7", 230400))
        self.assertTrue(initial.auto_connect)


if __name__ == "__main__":
    unittest.main()