"""PySide6 + pyqtgraph main window for the ECG PC host demo.

The window is intentionally self-contained: it reads frames from the existing
``pc_host`` modules (mock source, BLE worker, ``.ECG`` parser) and never
re-implements protocol or statistics logic.  All operator text is Chinese.
"""

from __future__ import annotations

import os
from datetime import datetime
from typing import List, Optional

import numpy as np
import pyqtgraph as pg
from PySide6.QtCore import QTimer, Qt
from PySide6.QtGui import QKeySequence, QShortcut
from PySide6.QtWidgets import (
    QButtonGroup,
    QFileDialog,
    QFrame,
    QGridLayout,
    QHBoxLayout,
    QLabel,
    QMainWindow,
    QMessageBox,
    QPushButton,
    QSizePolicy,
    QVBoxLayout,
    QWidget,
)

from ..ble_receiver import ReceiverConfig
from ..protocol import HR_INVALID, EcgFrame
from .ble_worker import BleWorker
from .core import (
    SOURCE_BLE,
    SOURCE_MOCK,
    STATE_CONNECTED,
    STATE_CONNECTING,
    STATE_DISCONNECTED,
    STATE_FILE,
    STATE_MOCK,
    STATE_NOT_FOUND,
    MockEcgSource,
    SessionSummary,
    WaveformBuffer,
    build_file_trace,
    describe_connection,
    export_frames_csv,
    hr_display,
)

pg.setConfigOptions(antialias=True, background="#080d14", foreground="#8fa3b8")

_WINDOW_QSS = """
QMainWindow, QWidget { background-color: #080d14; color: #e6edf3;
    font-family: "Microsoft YaHei UI", "Microsoft YaHei", "PingFang SC", sans-serif;
    font-size: 13px; }
QLabel { background-color: transparent; }
QFrame#card, QFrame#plotCard {
    background-color: #0e1620; border: 1px solid #1d2b3a; border-radius: 12px; }
QLabel#appKicker { color: #5c7a90; }
QLabel#appTitle { font-size: 20px; font-weight: 700; color: #f2f7fb; }
QLabel#muted { color: #6f8499; }
QLabel#cardTitle { font-size: 12px; font-weight: 600; color: #7d93a8; }
QLabel#plotTitle { font-size: 15px; font-weight: 600; color: #dce8f2; }
QLabel#plotSub { font-size: 11px; color: #6f8499; }
QLabel#hrValue { font-size: 58px; font-weight: 700; color: #4dffae; }
QLabel#hrUnit { font-size: 13px; color: #7d93a8; }
QLabel#hrState { font-size: 12px; color: #39d98a; }
QLabel#statValue { font-size: 22px; font-weight: 600; color: #dce8f2; }
QLabel#statKey { font-size: 12px; color: #7d93a8; }
QLabel#connHint { font-size: 12px; color: #93a6b9; }
QLabel#detail { font-size: 10px; color: #5f7488; }
QPushButton {
    background-color: #122031; border: 1px solid #23384d; border-radius: 8px;
    padding: 8px 16px; color: #d6e2ee; }
QPushButton:hover { background-color: #183049; border-color: #2e5070; }
QPushButton:pressed { background-color: #0d1824; }
QPushButton:checked {
    background-color: #0f3b2c; border-color: #2fbf7f; color: #7dffc0;
    font-weight: 600; }
QPushButton:disabled { color: #4a5c6d; background-color: #0d151f;
    border-color: #182636; }
QStatusBar { background-color: #0a111a; color: #7d93a8;
    border-top: 1px solid #16222f; }
QStatusBar::item { border: none; }
"""


def _badge_style(color: str) -> str:
    return (
        "QLabel { color: %s; border: 1px solid %s; border-radius: 12px; "
        "padding: 5px 14px; background-color: rgba(255,255,255,0.03); "
        "font-weight: 600; }" % (color, color)
    )


class MainWindow(QMainWindow):
    """One desktop window: rolling waveform plus HR / link / transfer stats."""

    def __init__(
        self,
        source: str = SOURCE_MOCK,
        name_prefix: str = "HC-08",
        scan_timeout_s: float = 10.0,
        initial_file: Optional[str] = None,
    ) -> None:
        super().__init__()
        self._initial_source = source
        self._initial_file = initial_file
        self._name_prefix = name_prefix
        self._scan_timeout_s = scan_timeout_s

        self._mock_source: Optional[MockEcgSource] = None
        self._ble_worker: Optional[BleWorker] = None
        self._frames: List[EcgFrame] = []
        self._buffer = WaveformBuffer()
        self._stats = SessionSummary()
        self._hr_x10: Optional[int] = None
        self._state = STATE_MOCK
        self._static_view = False

        self._mock_timer = QTimer(self)
        self._mock_timer.setTimerType(Qt.TimerType.PreciseTimer)
        self._mock_timer.setInterval(80)  # 20 samples at 250 SPS
        self._mock_timer.timeout.connect(self._on_mock_tick)

        self._build_ui()
        self._apply_state(STATE_MOCK)
        self._update_hr()
        self._update_stats()
        self._refresh_plot()

        for key, slot in (
            (QKeySequence.StandardKey.Save, self._on_screenshot_clicked),
            (QKeySequence("Ctrl+E"), self._on_export_clicked),
            (QKeySequence("Ctrl+O"), self._on_open_clicked),
        ):
            shortcut = QShortcut(QKeySequence(key), self)
            shortcut.activated.connect(slot)

        QTimer.singleShot(0, self._start_initial_view)

    # ------------------------------------------------------------------
    # UI construction
    # ------------------------------------------------------------------

    def _build_ui(self) -> None:
        self.setWindowTitle("心电监测上位机 · Demo")
        self.resize(1360, 820)
        self.setMinimumSize(1080, 680)

        central = QWidget(self)
        self.setCentralWidget(central)
        root = QVBoxLayout(central)
        root.setContentsMargins(18, 16, 18, 12)
        root.setSpacing(14)

        root.addLayout(self._build_header())

        body = QHBoxLayout()
        body.setSpacing(14)
        body.addWidget(self._build_plot_card(), 1)
        body.addWidget(self._build_side_panel(), 0)
        root.addLayout(body, 1)

        root.addLayout(self._build_action_bar())

        status = self.statusBar()
        status.setSizeGripEnabled(False)
        status.showMessage("就绪 · 模拟数据默认运行，可随时切换真实蓝牙")

        self.setStyleSheet(_WINDOW_QSS)

    def _build_header(self) -> QHBoxLayout:
        header = QHBoxLayout()
        header.setSpacing(14)

        titles = QVBoxLayout()
        titles.setSpacing(2)
        kicker = QLabel("ECG MONITOR  ·  PC HOST")
        kicker.setObjectName("muted")
        title = QLabel("便携式心电监测 · 上位机演示")
        title.setObjectName("appTitle")
        titles.addWidget(kicker)
        titles.addWidget(title)
        header.addLayout(titles)
        header.addStretch(1)

        self._state_badge = QLabel("模拟数据")
        self._state_badge.setAlignment(Qt.AlignmentFlag.AlignCenter)
        header.addWidget(self._state_badge)
        return header

    def _build_plot_card(self) -> QFrame:
        card = QFrame()
        card.setObjectName("plotCard")
        layout = QVBoxLayout(card)
        layout.setContentsMargins(16, 14, 16, 12)
        layout.setSpacing(8)

        top = QHBoxLayout()
        self._plot_title = QLabel("实时心电波形 · 最近 10 秒")
        self._plot_title.setObjectName("plotTitle")
        self._plot_sub = QLabel("250 SPS · 10 秒滚动窗")
        self._plot_sub.setObjectName("plotSub")
        top.addWidget(self._plot_title)
        top.addStretch(1)
        top.addWidget(self._plot_sub)
        layout.addLayout(top)

        self._plot = pg.PlotWidget()
        self._plot.setSizePolicy(QSizePolicy.Policy.Expanding, QSizePolicy.Policy.Expanding)
        item = self._plot.getPlotItem()
        item.hideButtons()
        item.setMenuEnabled(False)
        item.setMouseEnabled(x=False, y=False)
        item.showGrid(x=True, y=True, alpha=0.16)
        item.setYRange(-1.2, 1.2, padding=0)
        item.setXRange(-10.0, 0.0, padding=0)
        item.setLabel("bottom", "时间（秒，0 为当前）")
        item.setLabel("left", "幅值（mV）")
        item.getAxis("bottom").setTickSpacing(major=1.0, minor=0.2)
        item.getAxis("left").setTickSpacing(major=0.5, minor=0.1)
        for name in ("bottom", "left"):
            axis = item.getAxis(name)
            axis.setPen(pg.mkPen("#33465a"))
            axis.setTextPen(pg.mkPen("#8fa3b8"))

        self._glow_curve = item.plot(pen=pg.mkPen((80, 255, 175, 36), width=7))
        self._curve = item.plot(pen=pg.mkPen("#3bf5a4", width=1.8))
        layout.addWidget(self._plot, 1)
        return card

    def _build_side_panel(self) -> QWidget:
        panel = QWidget()
        panel.setFixedWidth(304)
        layout = QVBoxLayout(panel)
        layout.setContentsMargins(0, 0, 0, 0)
        layout.setSpacing(14)

        # Heart rate -----------------------------------------------------
        hr_card, hr_layout = self._make_card("心率")
        hr_row = QHBoxLayout()
        hr_row.setSpacing(6)
        self._hr_value = QLabel("—")
        self._hr_value.setObjectName("hrValue")
        unit = QLabel("BPM")
        unit.setObjectName("hrUnit")
        unit.setAlignment(Qt.AlignmentFlag.AlignBottom)
        hr_row.addWidget(self._hr_value)
        hr_row.addWidget(unit)
        hr_row.addStretch(1)
        hr_layout.addLayout(hr_row)
        self._hr_state = QLabel("等待数据")
        self._hr_state.setObjectName("hrState")
        hr_layout.addWidget(self._hr_state)
        layout.addWidget(hr_card)

        # Connection -----------------------------------------------------
        conn_card, conn_layout = self._make_card("连接状态")
        self._conn_label = QLabel("模拟数据")
        self._conn_label.setObjectName("plotTitle")
        self._conn_hint = QLabel("")
        self._conn_hint.setObjectName("connHint")
        self._conn_hint.setWordWrap(True)
        self._detail_label = QLabel("")
        self._detail_label.setObjectName("detail")
        self._detail_label.setWordWrap(True)
        conn_layout.addWidget(self._conn_label)
        conn_layout.addWidget(self._conn_hint)
        conn_layout.addWidget(self._detail_label)
        conn_layout.addStretch(1)
        layout.addWidget(conn_card)

        # Transfer stats -------------------------------------------------
        stats_card, stats_layout = self._make_card("传输统计")
        grid = QGridLayout()
        grid.setHorizontalSpacing(8)
        grid.setVerticalSpacing(10)
        self._stat_values = {}
        keys = (
            ("frames", "已收帧数"),
            ("crc_errors", "校验失败帧"),
            ("dropped_frames", "丢帧数"),
            ("valid_samples", "有效样本"),
        )
        for index, (key, label) in enumerate(keys):
            value = QLabel("0")
            value.setObjectName("statValue")
            caption = QLabel(label)
            caption.setObjectName("statKey")
            row, column = divmod(index, 2)
            grid.addWidget(value, row * 2, column)
            grid.addWidget(caption, row * 2 + 1, column)
            self._stat_values[key] = value
        stats_layout.addLayout(grid)
        stats_layout.addStretch(1)
        layout.addWidget(stats_card, 1)

        return panel

    def _make_card(self, title: str):
        card = QFrame()
        card.setObjectName("card")
        layout = QVBoxLayout(card)
        layout.setContentsMargins(16, 14, 16, 14)
        layout.setSpacing(8)
        caption = QLabel(title)
        caption.setObjectName("cardTitle")
        layout.addWidget(caption)
        return card, layout

    def _build_action_bar(self) -> QHBoxLayout:
        bar = QHBoxLayout()
        bar.setSpacing(10)

        source_label = QLabel("数据源")
        source_label.setObjectName("muted")
        bar.addWidget(source_label)

        self._mock_button = QPushButton("模拟数据")
        self._mock_button.setCheckable(True)
        self._ble_button = QPushButton("真实蓝牙")
        self._ble_button.setCheckable(True)
        group = QButtonGroup(self)
        group.setExclusive(True)
        self._source_group = group
        group.addButton(self._mock_button)
        group.addButton(self._ble_button)
        self._mock_button.clicked.connect(
            lambda _checked=False: self._select_source(SOURCE_MOCK)
        )
        self._ble_button.clicked.connect(
            lambda _checked=False: self._select_source(SOURCE_BLE)
        )
        bar.addWidget(self._mock_button)
        bar.addWidget(self._ble_button)
        bar.addSpacing(10)

        bar.addStretch(1)

        self._export_button = QPushButton("导出 CSV")
        self._export_button.clicked.connect(self._on_export_clicked)
        self._open_button = QPushButton("打开 .ECG")
        self._open_button.clicked.connect(self._on_open_clicked)
        self._shot_button = QPushButton("保存截图")
        self._shot_button.clicked.connect(self._on_screenshot_clicked)
        for button in (self._export_button, self._open_button, self._shot_button):
            bar.addWidget(button)

        self._mock_button.setChecked(True)
        return bar

    # ------------------------------------------------------------------
    # Source switching
    # ------------------------------------------------------------------

    def _start_initial_view(self) -> None:
        if self._initial_file:
            self.load_ecg_file(self._initial_file)
        else:
            self._select_source(self._initial_source)

    def _select_source(self, source: str) -> None:
        if source == SOURCE_BLE:
            self._ble_button.setChecked(True)
            self._start_ble()
        else:
            self._mock_button.setChecked(True)
            self._start_mock()

    def _start_mock(self) -> None:
        self._stop_ble()
        self._reset_session()
        self._mock_source = MockEcgSource()
        self._state = STATE_MOCK
        self._apply_state(STATE_MOCK)
        self._plot_title.setText("实时心电波形 · 最近 10 秒")
        self._plot_sub.setText("250 SPS · 10 秒滚动窗")
        self._plot.getPlotItem().setLabel("bottom", "时间（秒，0 为当前）")
        self._plot.getPlotItem().setXRange(-10.0, 0.0, padding=0)
        self._plot.getPlotItem().setYRange(-1.2, 1.2, padding=0)
        self._mock_timer.start()
        self.statusBar().showMessage("模拟数据已启动 · 250 SPS · 10 秒滚动窗")

    def _start_ble(self) -> None:
        self._stop_ble()
        self._mock_timer.stop()
        self._mock_source = None
        self._reset_session()
        self._state = STATE_CONNECTING
        self._apply_state(STATE_CONNECTING)
        self._plot_title.setText("实时心电波形 · 等待设备数据")
        self._plot_sub.setText("BLE · HC-08")
        self._plot.getPlotItem().setYRange(-1.2, 1.2, padding=0)

        worker = BleWorker(
            ReceiverConfig(
                name_prefix=self._name_prefix,
                scan_timeout_s=self._scan_timeout_s,
            )
        )
        worker.frame_received.connect(self._on_ble_frame)
        worker.stats_changed.connect(self._on_ble_stats)
        worker.connected.connect(self._on_ble_connected)
        worker.failed.connect(self._on_ble_failed)
        self._ble_worker = worker
        worker.start()
        self.statusBar().showMessage(
            "正在扫描 %s 设备（超时 %.0f 秒）…" % (self._name_prefix, self._scan_timeout_s)
        )

    def _stop_ble(self) -> None:
        worker = self._ble_worker
        self._ble_worker = None
        if worker is None:
            return
        for signal in (
            worker.frame_received,
            worker.stats_changed,
            worker.connected,
            worker.failed,
        ):
            try:
                signal.disconnect()
            except RuntimeError:
                pass
        worker.stop()
        worker.wait(3000)

    # ------------------------------------------------------------------
    # Session / display updates
    # ------------------------------------------------------------------

    def _reset_session(self) -> None:
        self._frames = []
        self._buffer.clear()
        self._stats = SessionSummary()
        self._hr_x10 = None
        self._static_view = False
        self._detail_label.setText("")
        self._curve.setData([], [])
        self._glow_curve.setData([], [])
        self._update_hr()
        self._update_stats()

    def _consume_frames(self, frames: List[EcgFrame]) -> None:
        for frame in frames:
            self._frames.append(frame)
            self._buffer.append_frame(frame)
            self._hr_x10 = frame.hr_x10 if frame.hr_valid else HR_INVALID
        if frames:
            self._update_hr()

    def _on_mock_tick(self) -> None:
        if self._mock_source is None or self._static_view:
            return
        frames = self._mock_source.step()
        self._consume_frames(frames)
        self._stats = SessionSummary.from_stats(self._mock_source.stats)
        self._update_stats()
        self._refresh_plot()

    def _on_ble_frame(self, frame) -> None:
        if self._static_view:
            return
        self._consume_frames([frame])
        self._refresh_plot()

    def _on_ble_stats(self, snapshot) -> None:
        self._stats = SessionSummary.from_stats(snapshot)
        self._update_stats()

    def _on_ble_connected(self) -> None:
        self._state = STATE_CONNECTED
        self._apply_state(STATE_CONNECTED)
        self._detail_label.setText("")
        self._plot_title.setText("实时心电波形 · 最近 10 秒")
        self.statusBar().showMessage("已连接 %s，正在接收 Notify 数据" % self._name_prefix)

    def _on_ble_failed(self, kind: str, message: str) -> None:
        self._mock_timer.stop()
        self._state = STATE_DISCONNECTED if kind == "disconnected" else STATE_NOT_FOUND
        self._apply_state(self._state)
        self._detail_label.setText("技术信息：%s" % message)
        self._plot_title.setText("实时心电波形 · 未收到设备数据")
        if kind == "disconnected":
            self.statusBar().showMessage("设备连接断开，可重新点击“真实蓝牙”重连")
        else:
            self.statusBar().showMessage("未找到 HC-08 设备，请确认设备已上电并在附近")

    def _update_hr(self) -> None:
        text, valid = hr_display(self._hr_x10)
        self._hr_value.setText(text)
        if self._hr_x10 is None:
            self._hr_state.setText("等待数据")
            self._hr_state.setStyleSheet("color: #6f8499;")
            self._hr_value.setStyleSheet("color: #4dffae;")
        elif valid:
            self._hr_state.setText("心率有效")
            self._hr_state.setStyleSheet("color: #39d98a;")
            self._hr_value.setStyleSheet("color: #4dffae;")
        else:
            self._hr_state.setText("心率无效")
            self._hr_state.setStyleSheet("color: #f5b94a;")
            self._hr_value.setStyleSheet("color: #f5b94a;")

    def _update_stats(self) -> None:
        self._stat_values["frames"].setText("{:,}".format(self._stats.frames))
        self._stat_values["crc_errors"].setText("{:,}".format(self._stats.crc_errors))
        self._stat_values["dropped_frames"].setText(
            "{:,}".format(self._stats.dropped_frames)
        )
        self._stat_values["valid_samples"].setText(
            "{:,}".format(self._stats.valid_samples)
        )

    def _apply_state(self, state: str) -> None:
        view = describe_connection(state)
        self._state_badge.setText(view.label)
        self._state_badge.setStyleSheet(_badge_style(view.color))
        self._conn_label.setText(view.label)
        self._conn_label.setStyleSheet("color: %s;" % view.color)
        self._conn_hint.setText(view.hint)

    def _refresh_plot(self) -> None:
        if self._static_view:
            return
        values = self._buffer.values
        if not values:
            self._curve.setData([], [])
            self._glow_curve.setData([], [])
            return
        count = len(values)
        x = np.arange(-count + 1, 1, dtype=float) / self._buffer.sample_rate
        y = np.asarray(values, dtype=float)
        self._curve.setData(x, y)
        self._glow_curve.setData(x, y)

    # ------------------------------------------------------------------
    # Actions
    # ------------------------------------------------------------------

    def _on_export_clicked(self) -> None:
        if not self._frames:
            QMessageBox.information(self, "导出 CSV", "当前还没有可导出的波形数据。")
            return
        default = os.path.join(
            os.getcwd(), "ecg_export_%s.csv" % datetime.now().strftime("%Y%m%d_%H%M%S")
        )
        path, _ = QFileDialog.getSaveFileName(
            self, "导出本次数据为 CSV", default, "CSV 文件 (*.csv)"
        )
        if not path:
            return
        try:
            rows = export_frames_csv(self._frames, path)
        except OSError as exc:
            QMessageBox.critical(self, "导出 CSV", "写入失败：%s" % exc)
            return
        self._stats = SessionSummary(
            self._stats.frames,
            self._stats.crc_errors,
            self._stats.dropped_frames,
            rows,
        )
        self._update_stats()
        self.statusBar().showMessage("已导出 %s 行 → %s" % ("{:,}".format(rows), path))
        message = "已导出 %s 行有效样本\n界面有效样本数：%s\n文件：%s" % (
            "{:,}".format(rows),
            "{:,}".format(rows),
            path,
        )
        QMessageBox.information(self, "导出完成", message)

    def _on_open_clicked(self) -> None:
        path, _ = QFileDialog.getOpenFileName(
            self,
            "打开 SD 卡 .ECG 文件",
            os.getcwd(),
            "ECG 文件 (*.ECG *.ecg);;所有文件 (*.*)",
        )
        if path:
            self.load_ecg_file(path)

    def load_ecg_file(self, path: str) -> bool:
        """Parse *path* and show its trace; returns ``False`` on bad input."""

        try:
            trace = build_file_trace(path)
        except (OSError, ValueError) as exc:
            QMessageBox.critical(self, "打开 .ECG", "文件无法解析：%s" % exc)
            return False

        self._stop_ble()
        self._mock_timer.stop()
        self._mock_source = None
        self._reset_session()
        self._static_view = True
        self._state = STATE_FILE
        self._apply_state(STATE_FILE)
        self._source_group.setExclusive(False)
        self._mock_button.setChecked(False)
        self._ble_button.setChecked(False)
        self._source_group.setExclusive(True)
        self._detail_label.setText(
            "%s Hz · 坏块 %d" % ("{:,}".format(trace.sample_rate), trace.bad_blocks)
        )

        if trace.samples_mv:
            x = np.arange(len(trace.samples_mv), dtype=float) / max(trace.sample_rate, 1)
            y = np.asarray(trace.samples_mv, dtype=float)
            self._curve.setData(x, y)
            self._glow_curve.setData(x, y)
            low = float(np.min(y))
            high = float(np.max(y))
            pad = max(0.1, (high - low) * 0.15)
            item = self._plot.getPlotItem()
            item.setXRange(0.0, max(trace.duration_s, 0.001), padding=0)
            item.setYRange(low - pad, high + pad, padding=0)
        self._plot.getPlotItem().setLabel("bottom", "时间（秒）")
        self._plot_sub.setText("文件回放")
        self._plot_title.setText(
            "文件回放：%s · %.2f 秒 · %s 样本"
            % (
                os.path.basename(path),
                trace.duration_s,
                "{:,}".format(trace.total_samples),
            )
        )

        self._hr_x10 = trace.hr_x10
        self._update_hr()
        self._stats = SessionSummary(valid_samples=trace.total_samples)
        self._update_stats()
        self.statusBar().showMessage(
            "已打开 %s · 时长 %.2f 秒 · %s 样本"
            % (os.path.basename(path), trace.duration_s, "{:,}".format(trace.total_samples))
        )
        return True

    def _on_screenshot_clicked(self) -> None:
        default = os.path.join(
            os.getcwd(),
            "docs",
            "screenshots",
            "T-009-上位机-%s.png" % datetime.now().strftime("%Y%m%d-%H%M%S"),
        )
        path, _ = QFileDialog.getSaveFileName(
            self, "保存窗口截图", default, "PNG 图片 (*.png)"
        )
        if not path:
            return
        try:
            saved = self.save_screenshot(path)
        except (OSError, RuntimeError) as exc:
            QMessageBox.critical(self, "保存截图", "截图保存失败：%s" % exc)
            return
        QMessageBox.information(self, "保存截图", "截图已保存：\n%s" % saved)

    def save_screenshot(self, path: str) -> str:
        """Grab this window's own content and save it as PNG."""

        directory = os.path.dirname(os.path.abspath(path))
        os.makedirs(directory, exist_ok=True)
        pixmap = self.grab()
        if pixmap.isNull():
            raise RuntimeError("窗口截图失败（QWidget.grab 返回空图）")
        if not pixmap.save(path, "PNG"):
            raise OSError("无法写入图片：%s" % path)
        self.statusBar().showMessage("截图已保存 → %s" % path)
        return os.path.abspath(path)

    # ------------------------------------------------------------------
    # Qt lifecycle
    # ------------------------------------------------------------------

    def closeEvent(self, event) -> None:  # noqa: N802 - Qt override
        self._mock_timer.stop()
        self._stop_ble()
        super().closeEvent(event)


__all__ = ["MainWindow"]