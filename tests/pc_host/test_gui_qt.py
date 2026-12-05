"""Qt GUI smoke tests.

These are skipped automatically when PySide6/pyqtgraph are not installed, so
the whole suite still runs on a bare Python (see T-009 acceptance criteria).
The GUI itself offers the serial data source only; the synthetic stream lives
in ``pc_host.mock`` and the ``python -m pc_host mock`` subcommand.
"""

import math
import os
import shutil
import tempfile
import time
import unittest

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

try:  # pragma: no cover - environment dependent
    from PySide6.QtCore import Qt
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QAbstractButton, QApplication, QLabel

    from pc_host.gui.core import describe_port
    from pc_host.gui.history import LastConnection, load_last_connection, save_last_connection
    from pc_host.gui.window import MainWindow
    from pc_host.protocol import (
        HR_INVALID,
        VER_TYPE_WAVE,
        FrameFlags,
        FrameStreamParser,
        build_frame,
    )

    HAS_QT = True
except ImportError:  # pragma: no cover - exercised on the bare interpreter
    HAS_QT = False


def _decoded_wave_frame(seq=0, start_index=0):
    parser = FrameStreamParser()
    frames = parser.feed(
        build_frame(
            frame_type=VER_TYPE_WAVE,
            seq=seq,
            start_index=start_index,
            hr_x10=720,
            flags=0x02,
            samples=list(range(20)),
        )
    )
    return frames[0]


def _decoded_frame(hr_x10=720, flags=0x02):
    parser = FrameStreamParser()
    frames = parser.feed(
        build_frame(
            frame_type=VER_TYPE_WAVE,
            seq=0,
            start_index=0,
            hr_x10=hr_x10,
            flags=flags,
            samples=list(range(20)),
        )
    )
    return frames[0]


def _feed_samples(window, samples, start_index=0):
    parser = FrameStreamParser()
    for offset in range(0, len(samples), 20):
        chunk = samples[offset:offset + 20]
        for frame in parser.feed(
            build_frame(
                frame_type=VER_TYPE_WAVE,
                seq=(offset // 20) % 256,
                start_index=start_index + offset,
                hr_x10=720,
                flags=0x02,
                samples=chunk,
            )
        ):
            window._consume_frames([frame])


@unittest.skipUnless(HAS_QT, "PySide6/pyqtgraph 未安装，跳过界面测试")
class GuiSmokeTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def _make_window(self, **kwargs):
        # Never read the owner's real history during tests.
        if "history_path" not in kwargs:
            tmp = tempfile.mkdtemp(prefix="ecg-t017-")
            self.addCleanup(shutil.rmtree, tmp, True)
            kwargs["history_path"] = os.path.join(tmp, "last_connection.json")
        window = MainWindow(**kwargs)
        window.resize(1100, 700)
        window.show()
        QTest.qWait(350)
        self.addCleanup(self._close, window)
        return window

    def _close(self, window):
        window.close()
        window.deleteLater()
        self.app.processEvents()

    def test_startup_is_unconnected_with_empty_waveform(self):
        window = self._make_window()

        self.assertEqual(window._state_badge.text(), "未连接")
        self.assertEqual(window._buffer.sample_count, 0)
        self.assertIsNone(window._curve.xData)
        self.assertTrue(window._plot_hint.isVisible())
        self.assertIn("请选择串口后点击连接", window._plot_hint.toPlainText())
        self.assertEqual(window._hr_value.text(), "无数据")
        self.assertEqual(window._hr_state.text(), "无数据")
        self.assertEqual(
            {label.text() for label in window._stat_values.values()}, {"—"}
        )

        self.assertFalse(hasattr(window, "_mock_button"))
        self.assertEqual(window._serial_button.text(), "串口设备")
        self.assertNotIn("演示", window.windowTitle())
        app_title = window.findChild(QLabel, "appTitle")
        self.assertIsNotNone(app_title)
        self.assertNotIn("演示", app_title.text())

    def test_no_mock_data_wording_is_visible_anywhere(self):
        window = self._make_window()
        texts = [window.windowTitle()]
        texts.extend(
            label.text()
            for label in window.findChildren(QLabel)
            if label.text()
        )
        texts.append(window._conn_hint.text())
        joined = "\n".join(texts)
        self.assertNotIn("模拟数据", joined)
        self.assertNotIn("模拟数据", window._plot_hint.toPlainText())

    def test_port_dropdown_wide_enough_for_a_full_port_description(self):
        window = self._make_window()
        self.assertGreaterEqual(window._port_combo.minimumWidth(), 400)

    def test_large_fast_signal_draws_fewer_points_without_losing_extremes(self):
        window = self._make_window()
        samples = [1500 if (i % 5) < 2.5 else -1500 for i in range(2500)]
        _feed_samples(window, samples)
        window._refresh_plot()

        budget = max(400, 2 * int(window._plot.width()))
        self.assertLessEqual(len(window._curve.xData), budget)
        self.assertEqual(len(window._curve.xData), len(window._glow_curve.xData))
        self.assertEqual(min(window._curve.yData), min(window._buffer.values))
        self.assertEqual(max(window._curve.yData), max(window._buffer.values))
        self.assertTrue(window._fast_render)
        self.assertFalse(window._glow_curve.isVisible())

    def test_smooth_signal_keeps_the_normal_antialiased_glow(self):
        window = self._make_window()
        samples = [
            int(round(1000 * math.sin(2.0 * math.pi * i / 250.0)))
            for i in range(2500)
        ]
        _feed_samples(window, samples)
        window._refresh_plot()

        self.assertFalse(window._fast_render)
        self.assertTrue(window._glow_curve.isVisible())

    def test_fast_render_returns_to_normal_after_a_reset(self):
        window = self._make_window()
        _feed_samples(
            window,
            [1500 if (i % 5) < 2.5 else -1500 for i in range(2500)],
        )
        window._refresh_plot()
        self.assertTrue(window._fast_render)

        window._reset_session()
        _feed_samples(
            window,
            [int(round(1000 * math.sin(2.0 * math.pi * i / 250.0)))
             for i in range(2500)],
        )
        window._refresh_plot()

        self.assertFalse(window._fast_render)
        self.assertTrue(window._glow_curve.isVisible())
        self.assertTrue(window._curve.opts["antialias"])
        self.assertTrue(window._glow_curve.opts["antialias"])

    def test_window_can_save_its_own_screenshot(self):
        window = self._make_window()
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "T-011-test.png")
            saved = window.save_screenshot(path)
            self.assertTrue(os.path.exists(saved))
            self.assertGreater(os.path.getsize(saved), 5000)

    def test_serial_mode_and_failure_states_show_chinese_hints(self):
        window = self._make_window()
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

        window._on_serial_failed("disconnected", "超过 2 秒未收到串口数据")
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

    def _sample_ports(self):
        return [
            describe_port("COM3", "QCY H3S"),
            describe_port("COM5", "JDY-31-SPP"),
            describe_port("COM7", "USB-SERIAL CH340"),
        ]

    def test_clicking_the_port_text_area_opens_the_list(self):
        window = self._make_window(port_provider=self._sample_ports)
        line_edit = window._port_combo.lineEdit()
        self.assertIsNotNone(line_edit)
        self.assertFalse(window._port_combo.view().isVisible())

        QTest.mouseClick(line_edit, Qt.MouseButton.LeftButton)
        QTest.qWait(150)

        self.assertTrue(window._port_combo.view().isVisible())
        window._port_combo.hidePopup()

    def test_without_history_no_port_is_preselected(self):
        window = self._make_window(port_provider=self._sample_ports)

        self.assertEqual(window._port_combo.currentIndex(), -1)
        self.assertEqual(window._port_combo.currentText(), "")

    def test_history_preselects_the_last_good_port_and_baudrate(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "last_connection.json")
            self.assertTrue(
                save_last_connection(LastConnection("COM5", 9600), path)
            )
            window = self._make_window(
                port_provider=self._sample_ports, history_path=path
            )

        self.assertEqual(window._port_combo.currentData(), "COM5")
        self.assertEqual(window._port_combo.currentText(), "COM5 · JDY-31-SPP")
        self.assertEqual(window._baud_combo.currentText(), "9600")
        # A remembered port is only preselected; it must not auto-connect.
        self.assertEqual(window._state_badge.text(), "未连接")

    def test_first_received_frame_remembers_port_and_baudrate(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "last_connection.json")
            window = self._make_window(
                port_provider=self._sample_ports, history_path=path
            )
            window._active_port = "COM5"
            window._active_baudrate = 9600
            window._on_serial_frame(_decoded_wave_frame())

            self.assertEqual(
                load_last_connection(path), LastConnection("COM5", 9600)
            )

    def test_port_list_contains_the_paired_bluetooth_name(self):
        window = self._make_window(port_provider=self._sample_ports)
        labels = [
            window._port_combo.itemText(index)
            for index in range(window._port_combo.count())
        ]
        self.assertIn("COM3 · QCY H3S", labels)
        self.assertIn("COM5 · JDY-31-SPP", labels)
        self.assertNotIn("蓝牙链接上的标准串行", "\n".join(labels))

    def test_clear_button_stays_left_of_the_drop_down_arrow(self):
        window = self._make_window(port_provider=self._sample_ports)
        combo = window._port_combo
        combo.setCurrentIndex(combo.findData("COM5"))
        QTest.qWait(100)

        button = combo.lineEdit().findChild(QAbstractButton)
        self.assertIsNotNone(button)
        button_right = combo.lineEdit().geometry().x() + button.geometry().right()
        arrow_left = combo.width() - combo.ARROW_WIDTH
        self.assertLess(button_right, arrow_left)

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
        self.assertIn("230400", window._plot_sub.text())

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

    def test_silent_port_shows_disconnected_after_two_seconds(self):
        window = self._make_window()
        window._select_source("serial")

        class SilentPort:
            def __init__(self):
                self.closed = False

            def read(self, _size):
                time.sleep(0.02)
                return b""

            def close(self):
                self.closed = True

        port = SilentPort()
        window._serial_factory = lambda _port, _baud: port
        window._port_combo.setEditText("COM6")
        window._connect_serial()
        deadline = time.monotonic() + 5.0
        while (
            window._state_badge.text() != "连接断开"
            and time.monotonic() < deadline
        ):
            QTest.qWait(100)

        self.assertEqual(window._state_badge.text(), "连接断开")
        self.assertIn("没有收到有效数据", window._detail_label.text() or
                      window._conn_hint.text())
        self.assertTrue(port.closed)

    def test_disconnect_keeps_the_last_waveform(self):
        window = self._make_window()
        window._select_source("serial")
        window._on_serial_frame(_decoded_wave_frame())

        self.assertEqual(window._buffer.sample_count, 20)
        self.assertFalse(window._plot_hint.isVisible())

        window._on_disconnect_clicked()

        self.assertEqual(window._state_badge.text(), "连接断开")
        self.assertEqual(window._buffer.sample_count, 20)
        self.assertEqual(len(window._curve.xData), 20)
        self.assertTrue(window._plot_hint.isVisible())
        self.assertEqual(window._plot_hint.toPlainText(), "连接断开")

    def test_plot_subtitle_uses_the_currently_selected_baudrate(self):
        window = self._make_window()
        window._baud_combo.setCurrentIndex(window._baud_combo.findText("9600"))
        window._select_source("serial")

        self.assertIn("9600", window._plot_sub.text())

        class SilentPort:
            def read(self, _size):
                time.sleep(0.01)
                return b""

            def close(self):
                pass

        window._serial_factory = lambda _port, _baud: SilentPort()
        window._port_combo.setEditText("COM8")
        window._connect_serial()
        QTest.qWait(200)
        self.assertIn("COM8 · 9600 8N1", window._plot_sub.text())

    def test_close_during_slow_open_still_closes_the_port(self):
        window = self._make_window()
        window.STOP_TIMEOUT_MS = 200

        class SlowPort:
            def __init__(self):
                self.closed = False

            def read(self, _size):
                return b""

            def close(self):
                self.closed = True

        port = SlowPort()

        def slow_opener(_port, _baud):
            time.sleep(0.6)
            return port

        window._serial_factory = slow_opener
        window._select_source("serial")
        window._port_combo.setEditText("COM8")
        window._connect_serial()
        QTest.qWait(50)
        window.close()

        self.assertTrue(port.closed)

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
        self.assertEqual(window._plot_hint.isVisible(), False)
        self.assertEqual(window._hr_x10, 660)


@unittest.skipUnless(HAS_QT, "PySide6/pyqtgraph 未安装，跳过界面测试")
class AlarmGuiTests(unittest.TestCase):
    """T-013: device-driven heart-rate alarm prompt and sound switch."""

    @classmethod
    def setUpClass(cls):
        cls.app = QApplication.instance() or QApplication([])

    def _make_window(self, **kwargs):
        # Never read the owner's real history during tests.
        if "history_path" not in kwargs:
            tmp = tempfile.mkdtemp(prefix="ecg-t017-")
            self.addCleanup(shutil.rmtree, tmp, True)
            kwargs["history_path"] = os.path.join(tmp, "last_connection.json")
        window = MainWindow(**kwargs)
        window.resize(1100, 700)
        window.show()
        QTest.qWait(350)
        self.addCleanup(self._close, window)
        return window

    def _close(self, window):
        window.close()
        window.deleteLater()
        self.app.processEvents()

    def test_sound_switch_defaults_off_and_alarm_banner_is_hidden(self):
        window = self._make_window()
        self.assertFalse(window._sound_button.isChecked())
        self.assertFalse(window._sound_enabled)
        self.assertEqual(window._sound_button.text(), "提示音：关")
        self.assertFalse(window._alarm_banner.isVisible())

        window._sound_button.setChecked(True)
        self.assertTrue(window._sound_enabled)
        self.assertEqual(window._sound_button.text(), "提示音：开")

    def test_high_device_alarm_shows_red_banner_and_card(self):
        window = self._make_window()
        window._on_serial_frame(
            _decoded_frame(1320, 0x02 | int(FrameFlags.HR_ALARM))
        )

        self.assertTrue(window._alarm_banner.isVisible())
        self.assertEqual(window._alarm_banner.text(), "心率过高 · 当前 132 BPM")
        self.assertEqual(window._hr_state.text(), "心率过高")
        self.assertIn("#ff6b5e", window._hr_value.styleSheet())

    def test_low_device_alarm_shows_low_banner(self):
        window = self._make_window()
        window._on_serial_frame(
            _decoded_frame(440, 0x02 | int(FrameFlags.HR_ALARM))
        )

        self.assertTrue(window._alarm_banner.isVisible())
        self.assertEqual(window._alarm_banner.text(), "心率过低 · 当前 44 BPM")
        self.assertEqual(window._hr_state.text(), "心率过低")

    def test_invalid_rate_shows_invalid_not_high_or_low(self):
        window = self._make_window()
        window._on_serial_frame(
            _decoded_frame(HR_INVALID, 0x02 | int(FrameFlags.HR_ALARM))
        )

        self.assertTrue(window._alarm_banner.isVisible())
        self.assertIn("心率无效", window._alarm_banner.text())
        self.assertNotIn("过高", window._alarm_banner.text())
        self.assertNotIn("过低", window._alarm_banner.text())
        self.assertEqual(window._hr_state.text(), "心率无效")
        self.assertFalse(window._alarm_status.active)

    def test_device_normal_wins_over_a_high_reading(self):
        window = self._make_window()
        window._on_serial_frame(_decoded_frame(1310, 0x02))

        self.assertFalse(window._alarm_banner.isVisible())
        self.assertEqual(window._hr_state.text(), "心率有效")

    def test_device_alarm_holds_through_the_hysteresis_band(self):
        window = self._make_window()
        alarm_flag = 0x02 | int(FrameFlags.HR_ALARM)
        window._on_serial_frame(_decoded_frame(1310, alarm_flag))
        window._on_serial_frame(_decoded_frame(1180, alarm_flag))

        self.assertTrue(window._alarm_banner.isVisible())
        self.assertEqual(window._alarm_banner.text(), "心率过高 · 当前 118 BPM")

        window._on_serial_frame(_decoded_frame(1140, 0x02))
        self.assertFalse(window._alarm_banner.isVisible())
        self.assertEqual(window._hr_state.text(), "心率有效")

    def test_disconnect_clears_the_alarm_prompt(self):
        window = self._make_window()
        window._on_serial_frame(
            _decoded_frame(1320, 0x02 | int(FrameFlags.HR_ALARM))
        )
        self.assertTrue(window._alarm_banner.isVisible())

        window._on_disconnect_clicked()

        self.assertFalse(window._alarm_banner.isVisible())
        self.assertEqual(window._hr_state.text(), "无数据")
        self.assertEqual(window._hr_value.text(), "无数据")
        self.assertFalse(window._alarm_status.active)

    def test_sound_beeps_once_when_an_alarm_starts_and_is_off_by_default(self):
        beeps = []
        window = self._make_window(beep=lambda: beeps.append(1))
        alarm_flag = 0x02 | int(FrameFlags.HR_ALARM)

        # Off by default: a new alarm must not make a sound.
        window._on_serial_frame(_decoded_frame(1320, alarm_flag))
        self.assertEqual(beeps, [])

        window._on_serial_frame(_decoded_frame(800, 0x02))
        window._sound_button.setChecked(True)
        window._on_serial_frame(_decoded_frame(1320, alarm_flag))
        window._on_serial_frame(_decoded_frame(1330, alarm_flag))
        self.assertEqual(beeps, [1])

        window._on_serial_frame(_decoded_frame(800, 0x02))
        window._on_serial_frame(_decoded_frame(440, alarm_flag))
        self.assertEqual(beeps, [1, 1])


if __name__ == "__main__":
    unittest.main()