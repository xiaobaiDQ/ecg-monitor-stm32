"""GUI entry point for ``python -m pc_host gui``.

Qt is imported lazily so importing :mod:`pc_host.gui.core` (and running its
unit tests) does not require PySide6/pyqtgraph.
"""

from __future__ import annotations

import sys
from typing import Optional


def run_gui(
    *,
    source: str = "mock",
    name_prefix: str = "HC-08",
    scan_timeout_s: float = 10.0,
    open_ecg: Optional[str] = None,
    screenshot: Optional[str] = None,
    screenshot_delay: float = 2.0,
    exit_after: Optional[float] = None,
) -> int:
    """Create the application window and run the Qt event loop."""

    from PySide6.QtCore import QTimer
    from PySide6.QtGui import QFont
    from PySide6.QtWidgets import QApplication

    from .window import MainWindow

    app = QApplication.instance()
    if app is None:
        app = QApplication(sys.argv[:1])
    app.setApplicationName("ECG Monitor PC Host")
    app.setOrganizationName("ECG Monitor")
    app.setFont(QFont("Microsoft YaHei UI", 10))

    window = MainWindow(
        source=source,
        name_prefix=name_prefix,
        scan_timeout_s=scan_timeout_s,
        initial_file=open_ecg,
    )
    window.show()

    if screenshot:
        def _take_shot() -> None:
            try:
                saved = window.save_screenshot(screenshot)
            except (OSError, RuntimeError) as exc:
                print("[截图失败] %s" % exc, file=sys.stderr)
                return
            print("[截图] %s" % saved)

        QTimer.singleShot(max(0, int(screenshot_delay * 1000)), _take_shot)

    if exit_after is not None:
        QTimer.singleShot(max(0, int(exit_after * 1000)), app.quit)

    return int(app.exec())


__all__ = ["run_gui"]