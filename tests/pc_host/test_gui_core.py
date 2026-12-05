"""Unit tests for the Qt-independent GUI core (no Qt required)."""

import csv
import os
import tempfile
import unittest
from types import SimpleNamespace

from pc_host.gui.core import (
    BAUDRATE_CHOICES,
    SERIAL_BAUDRATE,
    SOURCE_MOCK,
    SOURCE_SERIAL,
    STATE_CONNECTED,
    STATE_CONNECTING,
    STATE_DISCONNECTED,
    STATE_FILE,
    STATE_MOCK,
    STATE_OPEN_FAILED,
    STATE_SERIAL_IDLE,
    MockEcgSource,
    SessionSummary,
    WaveformBuffer,
    build_file_trace,
    build_port_choices,
    decimate_min_max,
    describe_connection,
    describe_port,
    export_frames_csv,
    hr_display,
    normalize_baudrate,
    normalize_port_text,
    resolve_port_device,
)
from pc_host.protocol import HR_INVALID, ParserStats
from pc_host.sd_parser import EcgFileHeader, make_blocks, write_ecg_file


class WaveformBufferTests(unittest.TestCase):
    def test_keeps_only_last_window(self):
        buffer = WaveformBuffer(sample_rate=250, window_s=10.0)
        buffer.extend(range(3000))

        self.assertEqual(buffer.capacity, 2500)
        self.assertEqual(buffer.sample_count, 2500)
        self.assertAlmostEqual(buffer.window_seconds, 10.0)
        self.assertAlmostEqual(buffer.values[0], 0.5)  # 500 microvolt / 1000
        self.assertAlmostEqual(buffer.values[-1], 2.999)

    def test_extend_converts_microvolts_to_millivolts(self):
        buffer = WaveformBuffer()
        buffer.extend([1000, -250])
        self.assertEqual(list(buffer.values), [1.0, -0.25])

    def test_clear(self):
        buffer = WaveformBuffer()
        buffer.extend([1, 2, 3])
        buffer.clear()
        self.assertEqual(buffer.sample_count, 0)
        self.assertEqual(list(buffer.values), [])


class DecimationTests(unittest.TestCase):
    def test_short_input_is_returned_unchanged(self):
        values = [0.0, 1.0, -2.0, 3.0]
        indices, reduced = decimate_min_max(values, 10)
        self.assertEqual(indices, [0, 1, 2, 3])
        self.assertEqual(reduced, values)

    def test_caps_points_and_keeps_peaks_troughs_and_edges(self):
        values = [1500.0 if (i % 5) < 2.5 else -1500.0 for i in range(2500)]
        indices, reduced = decimate_min_max(values, 1000)

        self.assertLessEqual(len(reduced), 1000)
        self.assertEqual(len(indices), len(reduced))
        self.assertEqual(indices[0], 0)
        self.assertEqual(indices[-1], len(values) - 1)
        self.assertEqual(indices, sorted(indices))
        self.assertEqual(min(reduced), min(values))
        self.assertEqual(max(reduced), max(values))

    def test_keeps_an_isolated_spike(self):
        values = [0.0] * 2000
        values[777] = 9.0
        values[1234] = -7.0
        _, reduced = decimate_min_max(values, 400)
        self.assertIn(9.0, reduced)
        self.assertIn(-7.0, reduced)

    def test_rejects_limits_below_two(self):
        with self.assertRaises(ValueError):
            decimate_min_max([1.0, 2.0], 1)


class SessionSummaryTests(unittest.TestCase):
    def test_from_parser_stats(self):
        stats = ParserStats(
            frames_total=12,
            frames_waveform=11,
            frames_status=1,
            samples_total=220,
            crc_errors=2,
            dropped_frames=3,
        )
        summary = SessionSummary.from_stats(stats)
        self.assertEqual(summary.frames, 12)
        self.assertEqual(summary.crc_errors, 2)
        self.assertEqual(summary.dropped_frames, 3)
        self.assertEqual(summary.valid_samples, 220)

    def test_from_dict_snapshot(self):
        summary = SessionSummary.from_stats(
            {"frames_total": 4, "crc_errors": 1, "dropped_frames": 0, "samples_total": 60}
        )
        self.assertEqual((summary.frames, summary.crc_errors), (4, 1))
        self.assertEqual(summary.valid_samples, 60)

    def test_defaults_are_zero(self):
        self.assertEqual(SessionSummary(), SessionSummary(0, 0, 0, 0))


class ConnectionTextTests(unittest.TestCase):
    def test_all_states_have_chinese_text(self):
        states = (
            STATE_MOCK,
            STATE_SERIAL_IDLE,
            STATE_CONNECTING,
            STATE_CONNECTED,
            STATE_OPEN_FAILED,
            STATE_DISCONNECTED,
            STATE_FILE,
        )
        labels = [describe_connection(state).label for state in states]
        self.assertEqual(
            labels,
            [
                "内置数据",
                "未连接",
                "正在连接",
                "已连接",
                "串口打开失败",
                "连接断开",
                "文件回放",
            ],
        )
        for state in states:
            view = describe_connection(state)
            self.assertTrue(view.hint)
            self.assertTrue(view.color.startswith("#"))

    def test_file_playback_hint_points_at_serial_entry_points(self):
        view = describe_connection(STATE_FILE)
        self.assertNotIn("模拟数据", view.hint)
        self.assertIn("串口设备", view.hint)
        self.assertIn("连接", view.hint)

    def test_unknown_state_is_rejected(self):
        with self.assertRaises(ValueError):
            describe_connection("on_fire")

    def test_sources_are_distinct(self):
        self.assertNotEqual(SOURCE_MOCK, SOURCE_SERIAL)


class PortChoiceTests(unittest.TestCase):
    def test_label_contains_port_and_description(self):
        port = describe_port("COM5", "蓝牙链接上的标准串行")
        self.assertEqual(port.device, "COM5")
        self.assertEqual(port.label, "COM5 · 蓝牙链接上的标准串行")

    def test_label_skips_empty_or_na_description(self):
        self.assertEqual(describe_port("COM5").label, "COM5")
        self.assertEqual(describe_port("COM5", "n/a").label, "COM5")
        self.assertEqual(describe_port("COM5", "  ").label, "COM5")

    def test_empty_device_is_rejected(self):
        with self.assertRaises(ValueError):
            describe_port("", "something")

    def test_build_port_choices_sorts_numerically_and_skips_empty(self):
        ports = [
            SimpleNamespace(device="COM10", description="USB Serial"),
            SimpleNamespace(device="COM5", description="JDY-31 SPP"),
            SimpleNamespace(device="", description="ghost"),
            SimpleNamespace(device="COM1", description="n/a"),
        ]
        choices = build_port_choices(ports)
        self.assertEqual([port.device for port in choices], ["COM1", "COM5", "COM10"])
        self.assertEqual(choices[1].label, "COM5 · JDY-31 SPP")
        self.assertEqual(choices[2].label, "COM10 · USB Serial")

    def test_jdy31_baudrate_is_115200(self):
        self.assertEqual(SERIAL_BAUDRATE, 115200)


class ManualPortTests(unittest.TestCase):
    """The dropdown must accept a hand-typed port (owner addendum 2026-12-05)."""

    def test_plain_manual_name_is_accepted_and_uppercased(self):
        self.assertEqual(normalize_port_text("com7"), "COM7")
        self.assertEqual(normalize_port_text("  COM7  "), "COM7")

    def test_selected_label_reduces_to_device_name(self):
        self.assertEqual(normalize_port_text("COM5 · 蓝牙链接上的标准串行"), "COM5")

    def test_empty_or_whitespace_name_is_rejected_with_chinese_hint(self):
        for value in ("", "   "):
            with self.assertRaises(ValueError) as raised:
                normalize_port_text(value)
            self.assertIn("串口名", str(raised.exception))

    def test_name_with_inner_space_is_rejected(self):
        with self.assertRaises(ValueError):
            normalize_port_text("COM 7")

    def test_resolve_port_device_matches_label_then_falls_back_to_manual(self):
        choices = [describe_port("COM5", "JDY-31 SPP")]
        self.assertEqual(resolve_port_device("COM5 · JDY-31 SPP", choices), "COM5")
        self.assertEqual(resolve_port_device("COM7", choices), "COM7")


class BaudrateChoiceTests(unittest.TestCase):
    def test_choices_match_the_owner_request(self):
        self.assertEqual(
            BAUDRATE_CHOICES, (9600, 19200, 38400, 57600, 115200, 230400)
        )

    def test_default_and_valid_values(self):
        self.assertEqual(normalize_baudrate(115200), 115200)
        self.assertEqual(normalize_baudrate("9600"), 9600)
        self.assertEqual(normalize_baudrate(230400), 230400)

    def test_unsupported_value_is_rejected(self):
        with self.assertRaises(ValueError):
            normalize_baudrate(12345)
        with self.assertRaises(ValueError):
            normalize_baudrate("fast")


class HeartRateTextTests(unittest.TestCase):
    def test_values(self):
        self.assertEqual(hr_display(None), ("—", False))
        self.assertEqual(hr_display(HR_INVALID), ("—", False))
        self.assertEqual(hr_display(720), ("72", True))
        self.assertEqual(hr_display(725), ("72.5", True))


class MockSourceTests(unittest.TestCase):
    def test_frames_go_through_real_parser(self):
        source = MockEcgSource(duration_s=1.0)
        decoded = []
        for _ in range(5):
            decoded.extend(source.step())

        self.assertEqual(len(decoded), 5)
        self.assertEqual(source.stats.frames_total, 5)
        self.assertEqual(source.stats.frames_waveform, 5)
        self.assertEqual(source.stats.samples_total, 100)
        self.assertEqual(source.stats.crc_errors, 0)
        self.assertEqual(decoded[0].count, 20)
        self.assertTrue(decoded[0].hr_valid)

    def test_buffer_and_csv_rows_match_parser_samples(self):
        source = MockEcgSource(duration_s=2.0)
        frames = []
        # 20 waveform frames + 2 periodic status frames = 400 samples.
        for _ in range(22):
            frames.extend(source.step())

        buffer = WaveformBuffer()
        for frame in frames:
            buffer.append_frame(frame)

        self.assertEqual(buffer.sample_count, source.stats.samples_total)
        self.assertEqual(buffer.sample_count, 400)

        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "session.csv")
            rows = export_frames_csv(frames, path)
            with open(path, newline="", encoding="utf-8") as handle:
                data = list(csv.reader(handle))
        self.assertEqual(rows, source.stats.samples_total)
        self.assertEqual(len(data) - 1, rows)
        self.assertEqual(data[0], ["start_index", "uv", "mv", "flags", "hr_x10"])

    def test_reset_starts_new_parser(self):
        source = MockEcgSource(duration_s=1.0)
        source.step()
        self.assertEqual(source.stats.frames_total, 1)
        source.reset()
        self.assertEqual(source.stats.frames_total, 0)


class FileTraceTests(unittest.TestCase):
    def test_build_file_trace_reads_samples_duration_and_hr(self):
        samples = [((index * 7) % 401) - 200 for index in range(357)]
        with tempfile.TemporaryDirectory() as tmp:
            path = os.path.join(tmp, "ECG0001.ECG")
            write_ecg_file(
                path,
                make_blocks(samples, flags=0x02, hr_x10=640),
                EcgFileHeader(sample_rate=500),
            )
            trace = build_file_trace(path)

        self.assertEqual(trace.total_samples, 357)
        self.assertEqual(len(trace.samples_mv), 357)
        self.assertAlmostEqual(trace.duration_s, 357 / 500.0)
        self.assertEqual(trace.sample_rate, 500)
        self.assertEqual(trace.hr_text, "64")
        self.assertEqual(trace.bad_blocks, 0)

    def test_missing_file_raises_oserror(self):
        with self.assertRaises(OSError):
            build_file_trace("definitely-not-here.ECG")


if __name__ == "__main__":
    unittest.main()