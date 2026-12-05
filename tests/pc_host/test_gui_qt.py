"""Qt GUI smoke tests.

These are skipped automatically when PySide6/pyqtgraph are not installed, so
the whole suite still runs on a bare Python (see T-009 acceptance criteria).
"""

import os
import tempfile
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

    def test_ble_failure_states_show_chinese_hints(self):
        window = self._make_window()
        window._on_ble_failed("not_found", "no device found")
        self.assertEqual(window._state_badge.text(), "未找到设备")
        self.assertIn("未扫描到", window._conn_hint.text())

        window._on_ble_failed("disconnected", "link lost")
        self.assertEqual(window._state_badge.text(), "连接断开")
        self.assertIn("连接中断", window._conn_hint.text())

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