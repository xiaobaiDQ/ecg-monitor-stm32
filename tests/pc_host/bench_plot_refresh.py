"""Reproducible refresh-cost benchmark for the live ECG waveform.

Run from the repository root inside the Qt virtual environment::

    .\\.venv-t012\\Scripts\\python.exe tests\\pc_host\\bench_plot_refresh.py

The benchmark fills the 10-second rolling buffer with a synthetic signal and
then measures, per refresh, the time spent in ``MainWindow._refresh_plot()``
(data upload) and in a forced repaint of the plot widget (actual painting).
It prints the sustainable refresh rate (1 / mean total time) so before/after
numbers come from the same code path.
"""

from __future__ import annotations

import argparse
import math
import os
import statistics
import sys
import time

os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

REPO_ROOT = os.environ.get("ECG_REPO_ROOT") or os.path.dirname(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
)
if REPO_ROOT not in sys.path:
    sys.path.insert(0, REPO_ROOT)

from pc_host.protocol import VER_TYPE_WAVE, FrameStreamParser, build_frame  # noqa: E402

SAMPLE_RATE = 250
SECONDS = 10.0
SAMPLES_PER_FRAME = 20
FRAME_COUNT = int(SECONDS * SAMPLE_RATE / SAMPLES_PER_FRAME)


def _frames(amplitude_mv: float, pattern: str):
    parser = FrameStreamParser()
    samples = []
    per_cycle = SAMPLE_RATE // 50  # 50 Hz => 5 samples per cycle
    for index in range(FRAME_COUNT * SAMPLES_PER_FRAME):
        phase = index % per_cycle
        if pattern == "normal":
            value = amplitude_mv * math.sin(2.0 * math.pi * index / SAMPLE_RATE)
        elif pattern == "square":
            value = amplitude_mv if phase < per_cycle / 2.0 else -amplitude_mv
        elif pattern == "sine50":
            value = amplitude_mv * math.sin(2.0 * math.pi * 50.0 * index / SAMPLE_RATE)
        else:
            raise ValueError("unknown pattern %r" % (pattern,))
        samples.append(int(round(value * 1000.0)))
    for frame_index in range(FRAME_COUNT):
        payload = build_frame(
            frame_type=VER_TYPE_WAVE,
            seq=frame_index % 256,
            start_index=frame_index * SAMPLES_PER_FRAME,
            hr_x10=720,
            flags=0x02,
            samples=samples[
                frame_index * SAMPLES_PER_FRAME : (frame_index + 1) * SAMPLES_PER_FRAME
            ],
        )
        yield from parser.feed(payload)


def _measure(amplitude_mv: float, pattern: str, repeats: int) -> dict:
    from PySide6.QtWidgets import QApplication

    from pc_host.gui.window import MainWindow

    app = QApplication.instance() or QApplication([])
    window = MainWindow()
    window.resize(1360, 820)
    window.show()
    app.processEvents()

    frames = list(_frames(amplitude_mv, pattern))
    print("[bench] %s: %d frames generated" % (pattern, len(frames)), flush=True)
    for frame in frames:
        window._consume_frames([frame])
    window._fit_serial_y_range()
    app.processEvents()
    print("[bench] %s: buffer filled, starting %d refreshes" % (pattern, repeats), flush=True)

    upload_times = []
    paint_times = []
    total_times = []
    y_range_calls = 0
    original_set_y_range = window._plot.getPlotItem().setYRange

    def counting_set_y_range(*args, **kwargs):
        nonlocal y_range_calls
        y_range_calls += 1
        return original_set_y_range(*args, **kwargs)

    window._plot.getPlotItem().setYRange = counting_set_y_range
    try:
        for index in range(repeats):
            frame = frames[index % len(frames)]
            start = time.perf_counter()
            window._on_serial_frame(frame)
            after_upload = time.perf_counter()
            window._plot.repaint()
            after_paint = time.perf_counter()
            upload_times.append(after_upload - start)
            paint_times.append(after_paint - after_upload)
            total_times.append(after_paint - start)
    finally:
        window._plot.getPlotItem().setYRange = original_set_y_range
    points = len(window._buffer.values)
    drawn = 0 if window._curve.xData is None else len(window._curve.xData)
    window.close()
    window.deleteLater()
    app.processEvents()

    total_mean = statistics.fmean(total_times)
    return {
        "pattern": pattern,
        "amplitude_mv": amplitude_mv,
        "points": points,
        "drawn": drawn,
        "upload_ms": statistics.fmean(upload_times) * 1000.0,
        "paint_ms": statistics.fmean(paint_times) * 1000.0,
        "total_ms": total_mean * 1000.0,
        "refresh_per_s": 1.0 / total_mean if total_mean else float("inf"),
        "y_range_calls": y_range_calls,
    }


def _cadence(amplitude_mv: float, pattern: str, seconds: float = 2.0,
             interval_ms: int = 80) -> dict:
    """Feed frames at the device rate and measure the achieved refresh cadence."""

    from PySide6.QtCore import QTimer, Qt
    from PySide6.QtTest import QTest
    from PySide6.QtWidgets import QApplication

    from pc_host.gui.window import MainWindow

    app = QApplication.instance() or QApplication([])
    window = MainWindow()
    window.resize(1360, 820)
    window.show()
    app.processEvents()

    frames = list(_frames(amplitude_mv, pattern))
    for frame in frames:
        window._consume_frames([frame])
    window._fit_serial_y_range()
    window._refresh_plot()

    stamps = []
    state = {"index": 0}

    def tick():
        stamps.append(time.perf_counter())
        window._on_serial_frame(frames[state["index"] % len(frames)])
        state["index"] += 1

    timer = QTimer()
    timer.setTimerType(Qt.TimerType.PreciseTimer)
    timer.setInterval(interval_ms)
    timer.timeout.connect(tick)
    started = time.perf_counter()
    timer.start()
    QTest.qWait(int(seconds * 1000))
    timer.stop()
    elapsed = time.perf_counter() - started

    deltas = [b - a for a, b in zip(stamps, stamps[1:])]
    window.close()
    window.deleteLater()
    app.processEvents()
    ordered = sorted(deltas)
    p95 = ordered[int(0.95 * (len(ordered) - 1))] if ordered else 0.0
    return {
        "calls_per_s": len(stamps) / elapsed if elapsed else 0.0,
        "mean_ms": statistics.fmean(deltas) * 1000.0 if deltas else 0.0,
        "p95_ms": p95 * 1000.0,
        "max_ms": max(deltas) * 1000.0 if deltas else 0.0,
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repeats", type=int, default=60)
    parser.add_argument(
        "--scenarios",
        choices=("all", "normal", "large_slow", "square", "sine50"),
        default="all",
    )
    args = parser.parse_args(argv)

    scenarios = {
        "normal": (1.0, "normal"),
        "large_slow": (1.5, "normal"),
        "square": (1.5, "square"),
        "sine50": (1.5, "sine50"),
    }
    if args.scenarios != "all":
        scenarios = {args.scenarios: scenarios[args.scenarios]}

    print(
        "%-8s %8s %8s %8s %10s %10s %10s %14s %14s"
        % ("scenario", "amp/mV", "points", "drawn", "upload/ms", "paint/ms",
           "total/ms", "refresh/s", "setYRange")
    )
    for name, (amplitude, pattern) in scenarios.items():
        result = _measure(amplitude, pattern, args.repeats)
        print(
            "%-8s %8.2f %8d %8d %10.2f %10.2f %10.2f %14.1f %14d"
            % (name, amplitude, result["points"], result["drawn"],
               result["upload_ms"], result["paint_ms"], result["total_ms"],
               result["refresh_per_s"], result["y_range_calls"]),
            flush=True,
        )
    print()
    print(
        "cadence at 12.5 fps (80 ms timer), 2 s:\n"
        "%-8s %12s %10s %10s %10s"
        % ("scenario", "calls/s", "mean/ms", "p95/ms", "max/ms")
    )
    for name, (amplitude, pattern) in scenarios.items():
        cadence = _cadence(amplitude, pattern)
        print(
            "%-8s %12.1f %10.1f %10.1f %10.1f"
            % (name, cadence["calls_per_s"], cadence["mean_ms"],
               cadence["p95_ms"], cadence["max_ms"]),
            flush=True,
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())