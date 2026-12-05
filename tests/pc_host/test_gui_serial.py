"""Serial worker tests usable without real hardware or pyserial.

The fake port below never receives a ``write`` call, which also proves the host
is receive-only.  Tests are skipped when PySide6 is not installed (bare Python).
"""

import unittest

try:  # pragma: no cover - environment dependent
    from pc_host.gui.serial_worker import SerialWorker
    from pc_host.protocol import VER_TYPE_WAVE, build_frame

    HAS_QT = True
except ImportError:  # pragma: no cover - exercised on the bare interpreter
    HAS_QT = False


class FakePort:
    def __init__(self, chunks):
        self._chunks = list(chunks)
        self.closed = False
        self.reads = 0
        self.writes = []

    def read(self, _size):
        self.reads += 1
        if self._chunks:
            return self._chunks.pop(0)
        return b""

    def write(self, data):
        # The worker must never call this; record it so the test can prove it.
        self.writes.append(bytes(data))

    def close(self):
        self.closed = True


class SteppingClock:
    def __init__(self, step=0.5):
        self.step = step
        self.now = 0.0

    def __call__(self):
        self.now += self.step
        return self.now


def _wave_frame(seq=0, start_index=0):
    return build_frame(
        frame_type=VER_TYPE_WAVE,
        seq=seq,
        start_index=start_index,
        hr_x10=720,
        flags=0x02,
        samples=list(range(20)),
    )


@unittest.skipUnless(HAS_QT, "PySide6 未安装，跳过串口线程测试")
class SerialWorkerTests(unittest.TestCase):
    def _run_worker(self, chunks, opener=None):
        port = FakePort(chunks)
        frames, stats, connected, failures = [], [], [], []

        worker = SerialWorker(
            "COM5",
            serial_factory=opener or (lambda _port, _baud: port),
            time_source=SteppingClock(),
        )
        worker.frame_received.connect(frames.append)
        worker.stats_changed.connect(stats.append)
        worker.connected.connect(connected.append)
        worker.failed.connect(lambda kind, message: failures.append((kind, message)))
        worker.run()  # run synchronously; direct connections need no event loop
        return port, frames, stats, connected, failures

    def test_open_failure_is_reported_and_not_raised(self):
        def opener(_port, _baud):
            raise OSError("Access is denied")

        _port, frames, _stats, connected, failures = self._run_worker([], opener)

        self.assertEqual(frames, [])
        self.assertEqual(connected, [])
        self.assertEqual(len(failures), 1)
        self.assertEqual(failures[0][0], "open_failed")
        self.assertIn("Access is denied", failures[0][1])

    def test_connected_frame_and_two_second_disconnect(self):
        port, frames, stats, connected, failures = self._run_worker(
            [_wave_frame()]
        )

        self.assertTrue(port.closed)
        self.assertEqual(connected, ["COM5"])
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].samples, tuple(range(20)))
        self.assertTrue(any(snapshot["frames_total"] == 1 for snapshot in stats))
        self.assertEqual(len(failures), 1)
        self.assertEqual(failures[0][0], "disconnected")
        self.assertIn("2 秒", failures[0][1])

    def test_silent_port_times_out_even_without_a_first_frame(self):
        port, frames, _stats, connected, failures = self._run_worker([])

        self.assertTrue(port.closed)
        self.assertEqual(connected, ["COM5"])
        self.assertEqual(frames, [])
        self.assertEqual(len(failures), 1)
        self.assertEqual(failures[0][0], "disconnected")
        self.assertIn("2 秒", failures[0][1])

    def test_worker_never_writes_to_the_port(self):
        port, _frames, _stats, _connected, _failures = self._run_worker(
            [_wave_frame()]
        )
        self.assertEqual(port.writes, [])

    def test_force_close_releases_the_handle_from_another_thread(self):
        port = FakePort([])
        worker = SerialWorker("COM5", serial_factory=lambda _p, _b: port)
        worker._set_handle(port)

        worker.force_close()

        self.assertTrue(port.closed)

    def test_stop_closes_port_without_failure(self):
        port = FakePort([])
        worker = SerialWorker(
            "COM5",
            serial_factory=lambda _port, _baud: port,
            time_source=SteppingClock(),
        )
        # Stop immediately on the first read so the loop never times out.
        original_read = port.read

        def read_and_stop(size):
            worker.stop()
            return original_read(size)

        port.read = read_and_stop
        failures = []
        worker.failed.connect(lambda kind, message: failures.append((kind, message)))
        worker.run()

        self.assertTrue(port.closed)
        self.assertEqual(failures, [])


if __name__ == "__main__":
    unittest.main()