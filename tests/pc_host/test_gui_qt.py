"""Qt GUI smoke tests.

These are skipped automatically when PySide6/pyqtgraph are not installed, so
the whole suite still runs on a bare Python (see T-009 acceptance criteria).
"""

import os
import tempfile
import time
import unittest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

try:  # pragma: no cover - environment dependent
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QApplication

    from pc_host.gui.window import MainWindow

    HAS_QT = True
except ImportError:  # pragma: no cover - exercised on the bare interpreter
    HAS_QT = False


@unittest.skipUnless(HAS_QT, "PySide6/pyqtgraph 未安装，跳过界面测试")
class GuiSmokeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def _make_window(self):
        window = MainWindow(source="mock")
        window.resize(1100, 700)
        window.show()
        QTest.qWait(350)
        self.addCleanup(self._close, window)
        return window

    def _close(self, window):
        window._mock_timer.stop()
        window.close()
        window.deleteLater()
        self.app.processEvents()

    def test_mock_waveform_starts_and_rolls(self):
        window = self._make_window()
        first = window._buffer.sample_count
        self.assertGreater(first, 0)
        QTest.qWait(250)
        self.assertGreaterEqual(window._buffer.sample_count, first)
        self.assertGreater(window._stats.frames, 0)
        self.assertTrue(window._curve.xData is not None)

    def test_window_can_save_its_own_screenshot(self):
        window = self._make_window()
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "T-009-test.png")
            saved = window.save_screenshot(path)
            self.assertTrue(os.path.exists(saved))
            self.assertGreater(os.path.getsize(saved), 5000)

    def test_serial_mode_and_failure_states_show_chinese_hints(self):
        window = self._make_window()
        self.assertEqual(window._serial_button.text(), "串口设备")
        window._select_source("serial")
        self.assertEqual(window._state_badge.text(), "未连接")
        self.assertIn("选择串口", window._conn_hint.text())

        window._on_serial_connected("COM5")
        self.assertEqual(window._state_badge.text(), "已连接")
        self.assertIn("COM5", window._conn_hint.text())

        window._on_serial_failed("open_failed", "could not open port")
        self.assertEqual(window._state_badge.text(), "串口打开失败")
        self.assertIn("无法打开", window._conn_hint.text())
        self.assertIn("could not open port", window._detail_label.text())

        window._on_serial_failed("disconnected", "link lost")
        self.assertEqual(window._state_badge.text(), "连接断开")
        self.assertIn("2 秒", window._conn_hint.text())

    def test_port_dropdown_is_editable_and_baud_defaults(self):
        window = self._make_window()
        self.assertTrue(window._port_combo.isEditable())
        self.assertEqual(window._baud_combo.currentText(), "115200")
        choices = [
            window._baud_combo.itemText(index)
            for index in range(window._baud_combo.count())
        ]
        self.assertEqual(
            choices,
            ["9600", "19200", "38400", "57600", "115200", "230400"],
        )

    def test_manual_port_and_baud_are_passed_to_the_worker(self):
        window = self._make_window()
        window._select_source("serial")
        calls = []

        class FakePort:
            def read(self, _size):
                time.sleep(0.01)
                return b""

            def close(self):
                pass

        def opener(port, baud):
            calls.append((port, baud))
            return FakePort()

        window._serial_factory = opener
        window._port_combo.setEditText("COM9")
        window._baud_combo.setCurrentIndex(window._baud_combo.findText("230400"))
        window._connect_serial()
        QTest.qWait(300)

        self.assertEqual(calls, [("COM9", 230400)])
        self.assertEqual(window._state_badge.text(), "已连接")

    def test_manual_missing_port_shows_clear_hint_without_crashing(self):
        window = self._make_window()
        window._select_source("serial")

        def opener(_port, _baud):
            raise OSError("could not open port COM7")

        window._serial_factory = opener
        window._port_combo.setEditText("COM7")
        window._connect_serial()
        QTest.qWait(500)

        self.assertEqual(window._state_badge.text(), "串口打开失败")
        self.assertIn("COM7", window._conn_hint.text())
        self.assertIn("could not open port COM7", window._detail_label.text())

    def test_empty_manual_port_is_rejected_without_crashing(self):
        window = self._make_window()
        window._select_source("serial")
        window._port_combo.setEditText("   ")
        window._connect_serial()

        self.assertEqual(window._state_badge.text(), "串口打开失败")
        self.assertIn("串口名", window._conn_hint.text())

    def test_load_ecg_file_shows_trace_and_duration(self):
        from pc_host.sd_parser import EcgFileHeader, make_blocks, write_ecg_file

        window = self._make_window()
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "ECG0001.ECG")
            write_ecg_file(
                path,
                make_blocks(list(range(200)), hr_x10=660),
                EcgFileHeader(sample_rate=500),
            )
            self.assertTrue(window.load_ecg_file(path))

        self.assertTrue(window._static_view)
        self.assertIn("文件回放", window._plot_title.text())
        self.assertEqual(len(window._curve.xData), 200)
        self.assertEqual(window._hr_x10, 660)


if __name__ == "__main__":
    unittest.main()