"""CLI smoke tests: offline mock stream and .ECG -> CSV conversion."""

import csv
import os
import tempfile
import unittest
from contextlib import redirect_stdout
from io import StringIO

from pc_host.cli import build_parser, main
from pc_host.sd_parser import make_blocks, write_ecg_file


class CliTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)

    def _path(self, name):
        return os.path.join(self._tmp.name, name)

    def _run(self, argv):
        buffer = StringIO()
        with redirect_stdout(buffer):
            code = main(argv)
        return code, buffer.getvalue()

    def test_mock_stream_writes_csv(self):
        out = self._path("mock.csv")
        code, output = self._run([
            "mock", "--seconds", "2", "--out-csv", out,
            "--fragment", "--max-chunk", "9", "--seed", "7",
        ])

        self.assertEqual(code, 0)
        self.assertIn("frames_total:", output)

        with open(out, newline="", encoding="utf-8") as handle:
            rows = list(csv.reader(handle))

        self.assertEqual(rows[0], ["start_index", "uv", "mv", "flags", "hr_x10"])
        # 2 s at 250 SPS == 500 samples.
        self.assertEqual(len(rows) - 1, 500)
        self.assertEqual(rows[1][0], "0")
        self.assertEqual(rows[-1][0], "499")

    def test_mock_stream_without_fragmentation(self):
        out = self._path("mock_plain.csv")
        code, _ = self._run([
            "mock", "--seconds", "1", "--out-csv", out,
        ])
        self.assertEqual(code, 0)

        with open(out, newline="", encoding="utf-8") as handle:
            rows = list(csv.reader(handle))
        self.assertEqual(len(rows) - 1, 250)

    def test_ble_mock_alias(self):
        out = self._path("ble_mock.csv")
        code, output = self._run([
            "ble", "--mock", "--seconds", "1", "--out-csv", out,
        ])
        self.assertEqual(code, 0)
        self.assertIn("frames_total:", output)
        self.assertTrue(os.path.exists(out))

    def test_gui_has_no_mock_source_option(self):
        parser = build_parser()
        args = parser.parse_args(["gui", "--port", "COM5", "--baudrate", "115200"])
        self.assertEqual(args.port, "COM5")
        self.assertEqual(args.baudrate, 115200)
        self.assertFalse(hasattr(args, "source"))
        with self.assertRaises(SystemExit):
            parser.parse_args(["gui", "--source", "mock"])

    def test_sd2csv_end_to_end(self):
        samples = [((index * 3) % 501) - 250 for index in range(357)]
        ecg_path = self._path("ECG0001.ECG")
        write_ecg_file(ecg_path, make_blocks(samples, flags=0x02, hr_x10=640))

        csv_path = self._path("ECG0001.csv")
        code, output = self._run([
            "sd2csv", "--input", ecg_path, "--output", csv_path,
        ])
        self.assertEqual(code, 0)
        self.assertIn("samples: 357", output)

        with open(csv_path, newline="", encoding="utf-8") as handle:
            rows = list(csv.reader(handle))
        self.assertEqual(len(rows) - 1, 357)
        self.assertEqual(rows[0], ["start_index", "uv", "mv", "flags", "hr_x10"])

    def test_inspect_reports_header_and_blocks(self):
        ecg_path = self._path("ECG0002.ECG")
        write_ecg_file(ecg_path, make_blocks(list(range(200))))
        code, output = self._run(["inspect", "--input", ecg_path])
        self.assertEqual(code, 0)
        self.assertIn("blocks_good     : 2", output)
        self.assertIn("total_samples   : 200", output)


if __name__ == "__main__":
    unittest.main()