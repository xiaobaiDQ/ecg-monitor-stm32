"""PySide6 + pyqtgraph main window for the ECG PC host.

The window is intentionally self-contained: it reads frames from the existing
``pc_host`` modules (serial worker, ``.ECG`` parser) and never re-implements
protocol or statistics logic.  The GUI only offers the serial data source; the
synthetic ``pc_host.mock`` stream remains available from the command line.  All
operator text is Chinese.
"""

from __future__ import annotations

import os
from datetime import datetime
from typing import List, Optional

import numpy as np
import pyqtgraph as pg
from PySide6.QtCore import QEvent, QPointF, QSize, QTimer, Qt
from PySide6.QtGui import (
    QColor,
    QIcon,
    QKeySequence,
    QPainter,
    QPen,
    QPixmap,
    QPolygonF,
    QShortcut,
)
from PySide6.QtWidgets import (
    QAbstractButton,
    QApplication,
    QComboBox,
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

from ..protocol import HR_INVALID, EcgFrame, FrameFlags
from .alarm import (
    ALARM_KIND_HIGH,
    ALARM_KIND_INVALID,
    ALARM_KIND_LOW,
    ALARM_KIND_NONE,
    AlarmStatus,
    AlarmTracker,
)
from .core import (
    BAUDRATE_CHOICES,
    SERIAL_BAUDRATE,
    SOURCE_SERIAL,
    STATE_CONNECTED,
    STATE_CONNECTING,
    STATE_DISCONNECTED,
    STATE_FILE,
    STATE_OPEN_FAILED,
    STATE_SERIAL_IDLE,
    SessionSummary,
    WaveformBuffer,
    build_file_trace,
    decimate_min_max,
    describe_connection,
    export_frames_csv,
    hr_display,
    list_serial_ports,
    normalize_baudrate,
    normalize_port_text,
)
from .history import (
    LastConnection,
    load_last_connection,
    resolve_initial_connection,
    save_last_connection,
)
from .serial_worker import SerialWorker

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
QComboBox {
    background-color: #0e1620; border: 1px solid #23384d; border-radius: 8px;
    padding: 7px 10px; color: #d6e2ee; }
QComboBox:hover { border-color: #2e5070; }
QComboBox:disabled { color: #4a5c6d; border-color: #182636; }
QComboBox::drop-down {
    border: none; border-left: 1px solid #23384d; width: 28px; }
QComboBox::down-arrow { image: none; width: 10px; height: 6px; }
QComboBox QLineEdit {
    background: transparent; border: none; color: #d6e2ee;
    selection-background-color: #183049; selection-color: #f2f7fb;
    padding-right: 6px; }
QComboBox:disabled QLineEdit { color: #4a5c6d; }
QComboBox QAbstractItemView {
    background-color: #0e1620; border: 1px solid #23384d; color: #d6e2ee;
    padding: 4px; selection-background-color: #183049; selection-color: #f2f7fb;
    outline: none; }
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


def _alarm_banner_style(color: str) -> str:
    return (
        "QLabel { color: %s; border: 1px solid %s; border-radius: 8px; "
        "padding: 8px 14px; font-size: 15px; font-weight: 700; "
        "background-color: rgba(255,255,255,0.06); }" % (color, color)
    )


def _clear_button_icon() -> QIcon:
    """A light-grey × for the editable field (the style default is black)."""

    pixmap = QPixmap(14, 14)
    pixmap.fill(Qt.GlobalColor.transparent)
    painter = QPainter(pixmap)
    painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
    painter.setPen(QPen(QColor("#9fb4c8"), 1.6))
    painter.drawLine(4, 4, 10, 10)
    painter.drawLine(10, 4, 4, 10)
    painter.end()
    return QIcon(pixmap)


#: Accent colours used by the heart-rate card and the alarm banner.
_ALARM_COLOR = "#ff6b5e"
_INVALID_COLOR = "#f5b94a"
_NORMAL_COLOR = "#4dffae"
_MUTED_COLOR = "#6f8499"


class _PortComboBox(QComboBox):
    """Editable port picker that opens its list from a click anywhere.

    A stock editable ``QComboBox`` only opens when the tiny drop-down subcontrol
    is clicked; clicking the text area just starts editing.  The owner reported
    exactly that ("为什么我点击看不到列表"), so the text area now opens the list
    as well.  Typing (or clicking the clear button) leaves the manual-input
    path untouched, and the arrow is painted explicitly because the Qt style
    used here draws none when ``::drop-down`` is customised.
    """

    #: Width of the drop-down subcontrol in ``_WINDOW_QSS``.
    ARROW_WIDTH = 28

    def __init__(self, parent=None) -> None:
        super().__init__(parent)
        self.setEditable(True)
        self.setInsertPolicy(QComboBox.InsertPolicy.NoInsert)
        self._attach_line_edit(self.lineEdit())

    def _attach_line_edit(self, edit) -> None:
        if edit is None:
            return
        edit.installEventFilter(self)
        edit.textEdited.connect(self._on_text_edited)

    def setLineEdit(self, edit) -> None:  # noqa: N802 - Qt override
        super().setLineEdit(edit)
        self._attach_line_edit(edit)

    def _on_text_edited(self, _text: str) -> None:
        # Typing is the manual-input path; do not keep the list in the way.
        if self.view().isVisible():
            self.hidePopup()

    def _clear_button(self):
        edit = self.lineEdit()
        if edit is None:
            return None
        button = edit.findChild(QAbstractButton)
        if button is not None and button.isVisible():
            return button
        return None

    def _clicked_clear_button(self, pos) -> bool:
        button = self._clear_button()
        return button is not None and button.geometry().contains(pos)

    def eventFilter(self, obj, event) -> bool:  # noqa: N802 - Qt override
        if (
            obj is self.lineEdit()
            and event.type() == QEvent.Type.MouseButtonPress
            and event.button() == Qt.MouseButton.LeftButton
            and not self._clicked_clear_button(event.position().toPoint())
        ):
            # Let the line edit process the click first, then open the list so
            # the text stays editable and the caret lands where clicked.
            QTimer.singleShot(0, self._open_popup)
            return False
        return super().eventFilter(obj, event)

    def mousePressEvent(self, event) -> None:  # noqa: N802 - Qt override
        super().mousePressEvent(event)
        if event.button() != Qt.MouseButton.LeftButton:
            return
        if event.position().toPoint().x() >= self.width() - self.ARROW_WIDTH:
            # The drop-down subcontrol already toggled the list.
            return
        QTimer.singleShot(0, self._open_popup)

    def _open_popup(self) -> None:
        if not self.isEnabled() or self.count() == 0:
            return
        if not self.view().isVisible():
            self.showPopup()

    def paintEvent(self, event) -> None:  # noqa: N802 - Qt override
        super().paintEvent(event)
        painter = QPainter(self)
        painter.setRenderHint(QPainter.RenderHint.Antialiasing, True)
        painter.setPen(Qt.PenStyle.NoPen)
        painter.setBrush(QColor("#9fb4c8" if self.isEnabled() else "#4a5c6d"))
        centre_x = self.width() - self.ARROW_WIDTH / 2.0 - 2.0
        centre_y = self.height() / 2.0
        points = [
            QPointF(centre_x - 5.0, centre_y - 3.0),
            QPointF(centre_x + 5.0, centre_y - 3.0),
            QPointF(centre_x, centre_y + 3.0),
        ]
        painter.drawPolygon(QPolygonF(points))


class MainWindow(QMainWindow):
    """One desktop window: rolling waveform plus HR / link / transfer stats."""

    #: How long ``closeEvent`` waits for the read thread before forcing a close
    #: of the serial handle.  Tests may lower this to keep the suite fast.
    STOP_TIMEOUT_MS = 3000
    #: Extra grace period for a slow port open to return so its handle can be
    #: closed instead of being leaked by ``terminate()``.
    STOP_GRACE_MS = 7000

    def __init__(
        self,
        serial_port: Optional[str] = None,
        baudrate: int = SERIAL_BAUDRATE,
        initial_file: Optional[str] = None,
        serial_factory=None,
        beep=None,
        *,
        port_provider=None,
        history_path: Optional[str] = None,
    ) -> None:
        super().__init__()
        self._initial_file = initial_file
        #: Serial enumeration is injectable so tests are deterministic and do
        #: not depend on the machine's real COM ports.
        self._port_provider = port_provider or list_serial_ports
        self._history_path = history_path

        # Command line wins; otherwise preselect the last port that delivered
        # data.  No history means no preselection at all.
        initial = resolve_initial_connection(
            serial_port, baudrate, load_last_connection(history_path)
        )
        self._baudrate = initial.baudrate
        self._preferred_port = initial.port if initial.auto_connect else None
        self._initial_port = initial.port

        self._serial_factory = serial_factory
        #: Injectable so tests can prove the beep is triggered without audio.
        self._beep = beep or QApplication.beep

        self._serial_worker: Optional[SerialWorker] = None
        self._frames: List[EcgFrame] = []
        self._buffer = WaveformBuffer()
        self._stats = SessionSummary()
        self._stats_available = False
        self._hr_x10: Optional[int] = None
        #: Device alarm bit from the most recent frame (bit 2, HR_ALARM).
        self._device_alarm = False
        self._alarm = AlarmTracker()
        self._alarm_status = AlarmStatus(ALARM_KIND_NONE, None)
        self._sound_enabled = False
        self._state = STATE_SERIAL_IDLE
        self._static_view = False
        self._serial_got_data = False
        self._serial_frames_since_fit = 0
        self._fast_render = False
        self._active_port: Optional[str] = None
        self._active_baudrate = self._baudrate

        self._build_ui()
        self._refresh_ports(select=self._initial_port)
        self._apply_state(STATE_SERIAL_IDLE)
        self._update_hr()
        self._update_stats()
        self._refresh_plot()
        self._show_plot_hint("请选择串口后点击连接")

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
        self.setWindowTitle("心电监测上位机")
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
        status.showMessage("就绪 · 请选择串口设备并连接 JDY-31")

        self.setStyleSheet(_WINDOW_QSS)

    def _build_header(self) -> QHBoxLayout:
        header = QHBoxLayout()
        header.setSpacing(14)

        titles = QVBoxLayout()
        titles.setSpacing(2)
        kicker = QLabel("ECG MONITOR  ·  PC HOST")
        kicker.setObjectName("muted")
        title = QLabel("便携式心电监测 · 上位机")
        title.setObjectName("appTitle")
        titles.addWidget(kicker)
        titles.addWidget(title)
        header.addLayout(titles)
        header.addStretch(1)

        self._state_badge = QLabel("未连接")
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

        # Prominent heart-rate alarm prompt.  Hidden while normal, while
        # invalid it turns amber and never says high/low.
        self._alarm_banner = QLabel("")
        self._alarm_banner.setObjectName("alarmBanner")
        self._alarm_banner.setAlignment(Qt.AlignmentFlag.AlignCenter)
        self._alarm_banner.setVisible(False)
        layout.addWidget(self._alarm_banner)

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
        # Centre hint shown while there is no trace to display (startup,
        # disconnected, or before the first serial frame arrives).
        self._plot_hint = pg.TextItem("", color="#7d93a8", anchor=(0.5, 0.5))
        item.addItem(self._plot_hint)
        self._plot_hint.hide()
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
        self._conn_label = QLabel("未连接")
        self._conn_label.setObjectName("plotTitle")
        self._conn_hint = QLabel("")
        self._conn_hint.setObjectName("connHint")
        self._conn_hint.setWordWrap(True)
        # QLabel wordWrap does not always propagate heightForWidth through the
        # card layout; reserve room for the longest two/three-line hint.
        self._conn_hint.setMinimumHeight(48)
        self._conn_hint.setAlignment(
            Qt.AlignmentFlag.AlignLeft | Qt.AlignmentFlag.AlignTop
        )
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

    def _build_action_bar(self) -> QVBoxLayout:
        bar = QVBoxLayout()
        bar.setSpacing(8)

        connection_row = QHBoxLayout()
        connection_row.setSpacing(8)

        source_label = QLabel("数据源")
        source_label.setObjectName("muted")
        connection_row.addWidget(source_label)

        self._serial_button = QPushButton("串口设备")
        self._serial_button.setCheckable(True)
        self._serial_button.setChecked(True)
        self._serial_button.clicked.connect(
            lambda _checked=False: self._select_source(SOURCE_SERIAL)
        )
        connection_row.addWidget(self._serial_button)
        connection_row.addSpacing(12)

        port_label = QLabel("串口")
        port_label.setObjectName("muted")
        connection_row.addWidget(port_label)

        # Editable so an operator can type a port such as ``COM7`` even when it
        # is not enumerated (the "serial assistant" behaviour requested by the
        # owner on 2026-12-05).  ``_PortComboBox`` also opens the list when the
        # text area is clicked (owner feedback 2026-12-05).
        self._port_combo = _PortComboBox()
        # Wide enough for "COM5 · JDY-31-SPP" without the editable line edit
        # scrolling the first character out of view.
        self._port_combo.setMinimumWidth(400)
        self._port_combo.setMaximumWidth(620)
        self._port_combo.setToolTip(
            "点击展开串口列表；也可以直接输入串口名（如 COM7），"
            "按 Esc 收起列表后输入"
        )
        line_edit = self._port_combo.lineEdit()
        if line_edit is not None:
            line_edit.setPlaceholderText("选择或输入串口名，如 COM7")
            line_edit.setClearButtonEnabled(True)
            clear_button = line_edit.findChild(QAbstractButton)
            if clear_button is not None:
                clear_button.setIcon(_clear_button_icon())
                clear_button.setIconSize(QSize(12, 12))
        connection_row.addWidget(self._port_combo)

        self._refresh_button = QPushButton("刷新")
        self._refresh_button.clicked.connect(lambda: self._refresh_ports())
        self._connect_button = QPushButton("连接")
        self._connect_button.clicked.connect(self._on_connect_clicked)
        self._disconnect_button = QPushButton("断开")
        self._disconnect_button.clicked.connect(self._on_disconnect_clicked)
        for button in (
            self._refresh_button,
            self._connect_button,
            self._disconnect_button,
        ):
            connection_row.addWidget(button)

        baud_label = QLabel("波特率")
        baud_label.setObjectName("muted")
        connection_row.addWidget(baud_label)

        self._baud_combo = QComboBox()
        for rate in BAUDRATE_CHOICES:
            self._baud_combo.addItem(str(rate))
        preferred_baud = (
            self._baudrate if self._baudrate in BAUDRATE_CHOICES else SERIAL_BAUDRATE
        )
        self._baud_combo.setCurrentIndex(
            self._baud_combo.findText(str(preferred_baud))
        )
        self._baud_combo.setFixedWidth(96)
        self._baud_combo.setToolTip("数据位 8、停止位 1、无校验固定不变")
        connection_row.addWidget(self._baud_combo)

        connection_row.addStretch(1)
        bar.addLayout(connection_row)

        actions_row = QHBoxLayout()
        actions_row.setSpacing(8)
        actions_row.addStretch(1)
        # Owner requirement: the sound prompt is a switch, off by default.
        self._sound_button = QPushButton("提示音：关")
        self._sound_button.setCheckable(True)
        self._sound_button.setChecked(False)
        self._sound_button.setToolTip(
            "默认关闭；打开后心率过高或过低时电脑发出提示音"
        )
        self._sound_button.toggled.connect(self._on_sound_toggled)
        actions_row.addWidget(self._sound_button)
        self._export_button = QPushButton("导出 CSV")
        self._export_button.clicked.connect(self._on_export_clicked)
        self._open_button = QPushButton("打开 .ECG")
        self._open_button.clicked.connect(self._on_open_clicked)
        self._shot_button = QPushButton("保存截图")
        self._shot_button.clicked.connect(self._on_screenshot_clicked)
        for button in (self._export_button, self._open_button, self._shot_button):
            actions_row.addWidget(button)
        bar.addLayout(actions_row)

        return bar

    # ------------------------------------------------------------------
    # Source switching
    # ------------------------------------------------------------------

    def _start_initial_view(self) -> None:
        if self._initial_file:
            self.load_ecg_file(self._initial_file)
        else:
            self._select_source(SOURCE_SERIAL)

    def _select_source(self, source: str) -> None:
        if source != SOURCE_SERIAL:
            raise ValueError("图形界面只提供串口数据源：%r" % (source,))
        self._serial_button.setChecked(True)
        auto_connect = bool(self._preferred_port)
        self._preferred_port = None
        self._start_serial(auto_connect=auto_connect)

    def _start_serial(self, auto_connect: bool = False) -> None:
        self._stop_serial()
        self._reset_session()
        self._state = STATE_SERIAL_IDLE
        self._apply_state(STATE_SERIAL_IDLE)
        self._update_serial_controls()
        self._plot_title.setText("实时心电波形 · 最近 10 秒")
        self._plot_sub.setText("串口 · %d 8N1" % self._current_baudrate())
        self._plot.getPlotItem().setLabel("bottom", "时间（秒，0 为当前）")
        self._plot.getPlotItem().setXRange(-10.0, 0.0, padding=0)
        self._plot.getPlotItem().setYRange(-1.2, 1.2, padding=0)
        self._show_plot_hint("请选择串口后点击连接")
        self.statusBar().showMessage("请选择串口设备，然后点击“连接”")
        if auto_connect:
            self._connect_serial()

    def _current_baudrate(self) -> int:
        """Return the baud rate currently chosen in the combo box."""

        try:
            return self._selected_baudrate()
        except ValueError:
            return self._baudrate

    # -- serial port controls ----------------------------------------------

    def _selected_port(self) -> str:
        """Return the chosen port, including a name typed by hand."""

        text = self._port_combo.currentText()
        index = self._port_combo.currentIndex()
        if index >= 0 and text.strip() == self._port_combo.itemText(index).strip():
            data = self._port_combo.itemData(index)
            if data:
                return str(data)
        return normalize_port_text(text)

    def _selected_baudrate(self) -> int:
        return normalize_baudrate(self._baud_combo.currentText())

    def _refresh_ports(self, select: Optional[str] = None) -> None:
        current_text = self._port_combo.currentText().strip()
        if select is None:
            select = current_text

        try:
            ports = self._port_provider()
        except RuntimeError as exc:
            ports = []
            self.statusBar().showMessage(str(exc))

        self._port_combo.blockSignals(True)
        self._port_combo.clear()
        for port in ports:
            self._port_combo.addItem(port.label, port.device)

        line_edit = self._port_combo.lineEdit()
        if line_edit is not None:
            line_edit.setPlaceholderText(
                "选择或输入串口名，如 COM7"
                if ports
                else "未发现串口，可直接输入，如 COM7"
            )

        if select:
            try:
                device = normalize_port_text(select)
            except ValueError:
                device = select
            index = self._port_combo.findData(device)
            if index >= 0:
                self._port_combo.setCurrentIndex(index)
            elif self._port_combo.isEditable():
                self._port_combo.setEditText(select)
        else:
            # No history and no --port: do not guess the first device (the
            # owner's first port was a headset, not the ECG link).
            self._port_combo.setCurrentIndex(-1)
            if line_edit is not None:
                line_edit.clear()

        self._port_combo.blockSignals(False)
        self._update_serial_controls()

    def _update_serial_controls(self) -> None:
        busy = self._state in (STATE_CONNECTING, STATE_CONNECTED)
        self._port_combo.setEnabled(not busy)
        self._refresh_button.setEnabled(not busy)
        self._baud_combo.setEnabled(not busy)
        self._connect_button.setEnabled(not busy)
        self._disconnect_button.setEnabled(busy)

    def _on_connect_clicked(self) -> None:
        if self._state not in (
            STATE_SERIAL_IDLE,
            STATE_OPEN_FAILED,
            STATE_DISCONNECTED,
        ):
            self._serial_button.setChecked(True)
            self._start_serial()
        self._connect_serial()

    def _show_input_error(self, message: str) -> None:
        """Show a clear hint for an invalid/empty manual port without crashing."""

        self._stop_serial()
        self._state = STATE_OPEN_FAILED
        self._apply_state(STATE_OPEN_FAILED)
        self._conn_hint.setText(message)
        self._detail_label.setText("")
        self._update_serial_controls()
        self._plot_title.setText("实时心电波形 · 串口参数有误")
        self._show_plot_hint("串口参数有误")
        self.statusBar().showMessage(message)

    def _connect_serial(self) -> None:
        if self._state in (STATE_CONNECTING, STATE_CONNECTED):
            return
        try:
            port = self._selected_port()
            baudrate = self._selected_baudrate()
        except ValueError as exc:
            self._show_input_error(str(exc))
            return

        self._baudrate = baudrate
        self._active_baudrate = baudrate
        self._stop_serial()
        self._reset_session()
        self._state = STATE_CONNECTING
        self._apply_state(STATE_CONNECTING)
        self._update_serial_controls()
        self._plot_title.setText("实时心电波形 · 正在打开串口")
        self._plot_sub.setText("%s · %d 8N1" % (port, baudrate))
        self._show_plot_hint("正在打开串口…")
        self.statusBar().showMessage("正在打开 %s（%d 8N1）…" % (port, baudrate))

        worker = SerialWorker(
            port,
            baudrate=baudrate,
            serial_factory=self._serial_factory,
        )
        worker.frame_received.connect(self._on_serial_frame)
        worker.stats_changed.connect(self._on_serial_stats)
        worker.connected.connect(self._on_serial_connected)
        worker.failed.connect(self._on_serial_failed)
        self._serial_got_data = False
        self._serial_frames_since_fit = 0
        self._active_port = port
        self._serial_worker = worker
        worker.start()

    def _remember_connection(self) -> None:
        """Persist the port that actually delivered data (first frame only)."""

        port = self._active_port
        if not port:
            return
        save_last_connection(
            LastConnection(port=port, baudrate=self._active_baudrate),
            self._history_path,
        )

    def _on_disconnect_clicked(self) -> None:
        self._stop_serial()
        self._state = STATE_DISCONNECTED
        self._apply_state(STATE_DISCONNECTED)
        self._clear_alarm()
        self._conn_hint.setText(
            "串口已断开，波形已保留。可重新点击“连接”重连。"
        )
        self._detail_label.setText("")
        self._update_serial_controls()
        self._plot_title.setText("实时心电波形 · 已断开")
        self._show_plot_hint("连接断开")
        self.statusBar().showMessage("串口已断开，波形保留，可重新点击“连接”")

    def _stop_serial(self) -> None:
        worker = self._serial_worker
        self._serial_worker = None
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
        if not worker.wait(self.STOP_TIMEOUT_MS):
            # The read loop may be stuck in a slow driver open.  Close the
            # handle from this thread (if it already exists), then give the
            # open a grace period so its result can be closed too.  Only a
            # genuinely hung driver reaches terminate(); close once more so a
            # handle that appeared in the meantime is not leaked.
            worker.force_close()
            if not worker.wait(self.STOP_GRACE_MS):
                worker.terminate()
                worker.wait(1000)
            worker.force_close()

    # ------------------------------------------------------------------
    # Session / display updates
    # ------------------------------------------------------------------

    def _reset_session(self) -> None:
        self._frames = []
        self._buffer.clear()
        self._stats = SessionSummary()
        self._stats_available = False
        self._hr_x10 = None
        self._device_alarm = False
        self._alarm.reset()
        self._alarm_status = AlarmStatus(ALARM_KIND_NONE, None)
        self._static_view = False
        self._detail_label.setText("")
        self._curve.setData([], [], antialias=True)
        self._glow_curve.setData([], [], antialias=True)
        self._set_fast_render(False)
        self._update_hr()
        self._update_stats()

    def _clear_alarm(self) -> None:
        """Drop any alarm prompt on disconnect (owner requirement)."""

        self._hr_x10 = None
        self._device_alarm = False
        self._alarm.reset()
        self._alarm_status = AlarmStatus(ALARM_KIND_NONE, None)
        self._update_hr()

    def _consume_frames(self, frames: List[EcgFrame]) -> None:
        for frame in frames:
            self._frames.append(frame)
            self._buffer.append_frame(frame)
            self._hr_x10 = frame.hr_x10 if frame.hr_valid else HR_INVALID
            # The current firmware mirrors the device alarm state into both
            # status and waveform flags, so the PC follows the device.
            self._device_alarm = bool(
                frame.flag_bits & FrameFlags.HR_ALARM
            )
        if frames:
            self._update_hr()

    def _on_serial_frame(self, frame) -> None:
        if self._static_view:
            return
        if not self._serial_got_data:
            self._serial_got_data = True
            self._remember_connection()
            self._hide_plot_hint()
            self.statusBar().showMessage(
                "正在接收 %s 的数据" % (self._active_port or "串口")
            )
        self._consume_frames([frame])
        self._serial_frames_since_fit += 1
        if self._serial_frames_since_fit >= 13:  # about once per second
            self._serial_frames_since_fit = 0
            self._fit_serial_y_range()
        self._refresh_plot()

    def _fit_serial_y_range(self) -> None:
        """Keep the live trace visible even when its baseline is not 0 mV.

        Real device samples carry an arbitrary DC offset (about 1.6 mV on the
        bench board), so the fixed demo range would clip them out of view.
        """

        values = self._buffer.values
        if not values:
            return
        low = min(values)
        high = max(values)
        span = max(1.0, (high - low) * 1.5)
        center = (high + low) / 2.0
        self._plot.getPlotItem().setYRange(
            center - span / 2.0, center + span / 2.0, padding=0
        )

    def _on_serial_stats(self, snapshot) -> None:
        if self._static_view:
            return
        self._stats = SessionSummary.from_stats(snapshot)
        self._stats_available = True
        self._update_stats()

    def _on_serial_connected(self, port: str) -> None:
        self._state = STATE_CONNECTED
        self._apply_state(STATE_CONNECTED)
        self._conn_hint.setText("已连接 %s，正在接收串口数据。" % port)
        self._detail_label.setText("")
        self._update_serial_controls()
        self._plot_title.setText("实时心电波形 · 最近 10 秒")
        self._plot_sub.setText(
            "%s · %d 8N1" % (port, self._active_baudrate)
        )
        if self._buffer.sample_count == 0:
            self._show_plot_hint("已连接，等待设备数据")
        self.statusBar().showMessage("已连接 %s，等待设备数据" % port)

    def _on_serial_failed(self, kind: str, message: str) -> None:
        self._state = (
            STATE_DISCONNECTED if kind == "disconnected" else STATE_OPEN_FAILED
        )
        self._apply_state(self._state)
        port = self._active_port or "所选串口"
        self._detail_label.setText("串口 %s：%s" % (port, message))
        self._update_serial_controls()
        if kind == "disconnected":
            self._clear_alarm()
            self._plot_title.setText("实时心电波形 · 连接已断开")
            self._conn_hint.setText(
                "串口已自动关闭：%s。波形已保留，可重新点击“连接”重连。"
                % message
            )
            self._show_plot_hint("连接断开")
            self.statusBar().showMessage(
                "连接断开：%s；可重新点击“连接”重连" % message
            )
        else:
            self._plot_title.setText("实时心电波形 · 串口打开失败")
            self._conn_hint.setText(
                "无法打开串口 %s。请确认串口名正确、设备已上电，"
                "且没有被其他程序占用，然后重试。" % port
            )
            self._show_plot_hint("串口打开失败")
            self.statusBar().showMessage("串口打开失败：%s" % message)

    def _on_sound_toggled(self, checked: bool) -> None:
        self._sound_enabled = bool(checked)
        self._sound_button.setText("提示音：开" if checked else "提示音：关")

    def _update_hr(self) -> None:
        status = self._alarm.update(
            self._hr_x10, device_alarm=self._device_alarm
        )
        was_active = self._alarm_status.active
        self._alarm_status = status

        # One beep when the alarm starts; the switch is off by default.
        if status.active and not was_active and self._sound_enabled:
            self._beep()

        if status.kind == ALARM_KIND_NONE:
            self._hr_value.setText("无数据")
            self._hr_state.setText("无数据")
            self._hr_state.setStyleSheet("color: %s;" % _MUTED_COLOR)
            self._hr_value.setStyleSheet(
                "color: %s; font-size: 22px; font-weight: 600;" % _MUTED_COLOR
            )
        elif status.kind == ALARM_KIND_INVALID:
            self._hr_value.setText("—")
            self._hr_state.setText("心率无效")
            self._hr_state.setStyleSheet("color: %s;" % _INVALID_COLOR)
            self._hr_value.setStyleSheet(
                "color: %s; font-size: 58px; font-weight: 700;" % _INVALID_COLOR
            )
        else:
            text, _valid = hr_display(status.hr_x10)
            self._hr_value.setText(text)
            self._hr_state.setText(status.label)
            color = _ALARM_COLOR if status.active else _NORMAL_COLOR
            self._hr_state.setStyleSheet("color: %s;" % color)
            self._hr_value.setStyleSheet(
                "color: %s; font-size: 58px; font-weight: 700;" % color
            )

        self._render_alarm_banner(status)

    def _render_alarm_banner(self, status: AlarmStatus) -> None:
        if status.kind in (ALARM_KIND_HIGH, ALARM_KIND_LOW):
            color = _ALARM_COLOR
        elif status.kind == ALARM_KIND_INVALID:
            color = _INVALID_COLOR
        else:
            self._alarm_banner.clear()
            self._alarm_banner.setVisible(False)
            return
        self._alarm_banner.setText(status.banner)
        self._alarm_banner.setStyleSheet(_alarm_banner_style(color))
        self._alarm_banner.setVisible(True)

    def _update_stats(self) -> None:
        if not self._stats_available:
            for label in self._stat_values.values():
                label.setText("—")
            return
        self._stat_values["frames"].setText("{:,}".format(self._stats.frames))
        self._stat_values["crc_errors"].setText("{:,}".format(self._stats.crc_errors))
        self._stat_values["dropped_frames"].setText(
            "{:,}".format(self._stats.dropped_frames)
        )
        self._stat_values["valid_samples"].setText(
            "{:,}".format(self._stats.valid_samples)
        )

    def _show_plot_hint(self, text: str) -> None:
        """Show a centred hint over the (empty or retained) waveform area."""

        self._plot_hint.setText(text)
        view = self._plot.getPlotItem().getViewBox().viewRange()
        x_center = (view[0][0] + view[0][1]) / 2.0
        y_center = (view[1][0] + view[1][1]) / 2.0
        self._plot_hint.setPos(x_center, y_center)
        self._plot_hint.show()

    def _hide_plot_hint(self) -> None:
        self._plot_hint.hide()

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
            self._set_fast_render(False)
            return
        count = len(values)
        # One minimum and one maximum per screen pixel is enough detail; both
        # edges are kept so the scrolling trace still reaches x = 0.
        max_points = max(400, 2 * int(self._plot.width()))
        indices, reduced = decimate_min_max(values, max_points)
        x = (np.asarray(indices, dtype=float) - (count - 1)) / self._buffer.sample_rate
        y = np.asarray(reduced, dtype=float)

        # A dense, steep trace (large amplitude swinging fast) makes Qt's
        # anti-aliased path stroking pathologically slow.  Such a trace fills
        # the window as a solid band anyway, so switch it to plain segmented
        # lines; smooth ECG keeps the original anti-aliased glow.
        fast = self._should_render_fast(y)
        self._set_fast_render(fast)
        for item in (self._curve, self._glow_curve):
            item.setData(x, y, antialias=not fast)

    def _should_render_fast(self, values) -> bool:
        if len(values) < 8:
            return False
        span = float(np.max(values) - np.min(values))
        if span <= 1e-9:
            return False
        changes = np.abs(np.diff(values))
        fraction = float(np.count_nonzero(changes > 0.1 * span)) / changes.size
        # Hysteresis: enter fast mode on very steep traces, leave it only when
        # the trace is clearly smooth again.
        threshold = 0.15 if self._fast_render else 0.30
        return fraction > threshold

    def _set_fast_render(self, fast: bool) -> None:
        if fast == self._fast_render:
            return
        self._fast_render = fast
        mode = "on" if fast else "auto"
        for item in (self._curve, self._glow_curve):
            item.curve.setSegmentedLineMode(mode)
        self._glow_curve.setVisible(not fast)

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

        self._stop_serial()
        self._reset_session()
        self._static_view = True
        self._state = STATE_FILE
        self._apply_state(STATE_FILE)
        self._serial_button.setChecked(False)
        self._update_serial_controls()
        self._hide_plot_hint()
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
        self._stats_available = True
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
            "T-011-上位机-%s.png" % datetime.now().strftime("%Y%m%d-%H%M%S"),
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
        self._stop_serial()
        super().closeEvent(event)


__all__ = ["MainWindow"]