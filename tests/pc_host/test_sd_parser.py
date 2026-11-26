"""SD ``.ECG`` parser and CSV export tests (plan sections 6.4 and 7.4)."""

import csv
import os
import struct
import tempfile
import unittest

from pc_host.protocol import crc16_modbus
from pc_host.sd_parser import (
    BLOCK_MAGIC,
    BLOCK_SIZE,
    CSV_COLUMNS,
    FILE_HEADER_MAGIC,
    FILE_HEADER_SIZE,
    SAMPLES_OFFSET,
    SAMPLES_PER_BLOCK,
    EcgBlock,
    EcgFileHeader,
    build_block_bytes,
    build_ecg_bytes,
    build_file_header,
    export_csv,
    make_blocks,
    parse_block,
    parse_ecg_bytes,
    parse_ecg_file,
    parse_file_header,
    write_ecg_file,
)


class FileHeaderTests(unittest.TestCase):
    def test_layout(self):
        data = build_file_header(
            EcgFileHeader(start_uptime_ms=12345, sample_rate=500)
        )
        self.assertEqual(len(data), FILE_HEADER_SIZE)
        self.assertEqual(data[0:4], FILE_HEADER_MAGIC)
        # version u16 @4, header_len u16 @6, sample_rate u32 @8
        self.assertEqual(struct.unpack_from("<H", data, 4)[0], 1)
        self.assertEqual(struct.unpack_from("<H", data, 6)[0], 64)
        self.assertEqual(struct.unpack_from("<I", data, 8)[0], 500)
        self.assertEqual(struct.unpack_from("<I", data, 12)[0], 12345)
        self.assertEqual(struct.unpack_from("<H", data, 16)[0], 0x0001)
        self.assertEqual(data[18], 6)
        self.assertEqual(data[19:], b"\x00" * 45)

    def test_roundtrip(self):
        original = EcgFileHeader(start_uptime_ms=999, gain=6)
        parsed = parse_file_header(build_file_header(original))
        self.assertEqual(parsed, original)

    def test_bad_magic_rejected(self):
        with self.assertRaises(ValueError):
            parse_file_header(b"NOPE" + b"\x00" * 60)

    def test_short_header_rejected(self):
        with self.assertRaises(ValueError):
            parse_file_header(b"ECG1")

    def test_bad_header_len_rejected(self):
        data = bytearray(build_file_header())
        struct.pack_into("<H", data, 6, 32)
        with self.assertRaises(ValueError):
            parse_file_header(bytes(data))


class BlockTests(unittest.TestCase):
    def test_layout_and_crc(self):
        samples = list(range(-5, 155))  # 160 distinct values
        block = EcgBlock(seq=3, start_index=1000, count=160,
                         flags=0x02, hr_x10=720, samples=tuple(samples))
        data = build_block_bytes(block)

        self.assertEqual(len(data), BLOCK_SIZE)
        self.assertEqual(data[0:4], BLOCK_MAGIC)
        self.assertEqual(struct.unpack_from("<I", data, 4)[0], 3)
        self.assertEqual(struct.unpack_from("<I", data, 8)[0], 1000)
        self.assertEqual(struct.unpack_from("<H", data, 12)[0], 160)
        self.assertEqual(struct.unpack_from("<H", data, 14)[0], 0x02)
        self.assertEqual(struct.unpack_from("<H", data, 16)[0], 720)
        self.assertEqual(data[18:28], b"\x00" * 10)
        self.assertEqual(data[510:512], b"\x00" * 2)

        stored_crc = struct.unpack_from("<H", data, 508)[0]
        self.assertEqual(stored_crc, crc16_modbus(data[:508]))
        self.assertEqual(parse_block(data), block)

    def test_tail_block_zero_fill_and_crc_over_full_range(self):
        block = EcgBlock(seq=0, start_index=0, count=37, flags=0,
                         hr_x10=0xFFFF, samples=tuple(range(37)))
        data = build_block_bytes(block)
        # Slots beyond count are zero-filled ...
        self.assertEqual(data[SAMPLES_OFFSET + 37 * 3:
                              SAMPLES_OFFSET + SAMPLES_PER_BLOCK * 3],
                         b"\x00" * (SAMPLES_PER_BLOCK - 37) * 3)
        # ... and still covered by the CRC.
        self.assertEqual(struct.unpack_from("<H", data, 508)[0],
                         crc16_modbus(data[:508]))
        self.assertEqual(parse_block(data).samples, tuple(range(37)))

    def test_corrupted_block_rejected(self):
        block = EcgBlock(seq=0, start_index=0, count=160, flags=0,
                         hr_x10=720, samples=tuple(range(160)))
        data = bytearray(build_block_bytes(block))
        data[SAMPLES_OFFSET] ^= 0xFF
        with self.assertRaises(ValueError):
            parse_block(bytes(data))

    def test_bad_magic_rejected(self):
        block = EcgBlock(seq=0, start_index=0, count=1, flags=0,
                         hr_x10=720, samples=(1,))
        data = bytearray(build_block_bytes(block))
        data[0:4] = b"XXXX"
        with self.assertRaises(ValueError):
            parse_block(bytes(data))


class EndToEndTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)

    def _path(self, name):
        return os.path.join(self._tmp.name, name)

    def test_multiblock_plus_tail(self):
        total = SAMPLES_PER_BLOCK * 3 + 37  # 3 full blocks + 37-sample tail
        samples = [((index * 7) % 2001) - 1000 for index in range(total)]
        blocks = make_blocks(samples, start_index=1000, flags=0x02, hr_x10=720)
        self.assertEqual(len(blocks), 4)
        self.assertEqual([block.count for block in blocks], [160, 160, 160, 37])

        path = self._path("ECG0001.ECG")
        size = write_ecg_file(path, blocks, EcgFileHeader(start_uptime_ms=5000))
        self.assertEqual(size, FILE_HEADER_SIZE + 4 * BLOCK_SIZE)

        parsed = parse_ecg_file(path)
        self.assertEqual(parsed.header.sample_rate, 500)
        self.assertEqual(parsed.header.start_uptime_ms, 5000)
        self.assertEqual(len(parsed.blocks), 4)
        self.assertEqual(parsed.bad_blocks, 0)
        self.assertFalse(parsed.truncated)
        self.assertEqual(parsed.total_samples, total)
        self.assertAlmostEqual(parsed.duration_s, total / 500.0)

        self.assertEqual(parsed.blocks[0].start_index, 1000)
        self.assertEqual(parsed.blocks[-1].start_index, 1000 + 480)
        decoded = []
        for block in parsed.blocks:
            decoded.extend(block.samples)
        self.assertEqual(decoded, samples)

    def test_corrupt_block_is_skipped(self):
        samples = list(range(SAMPLES_PER_BLOCK * 2))
        blocks = make_blocks(samples)
        data = bytearray(build_ecg_bytes(blocks))

        # Corrupt the CRC byte of the second block only.
        second_block_crc = FILE_HEADER_SIZE + BLOCK_SIZE + 508
        data[second_block_crc] ^= 0xFF

        parsed = parse_ecg_bytes(bytes(data))
        self.assertEqual(len(parsed.blocks), 1)
        self.assertEqual(parsed.bad_blocks, 1)
        self.assertEqual(parsed.blocks[0].seq, 0)

    def test_truncated_tail_is_tolerated(self):
        samples = list(range(SAMPLES_PER_BLOCK))
        data = build_ecg_bytes(make_blocks(samples))
        truncated = data + b"\xEB\x01\x00\x00"  # power loss mid-write, 4 bytes

        parsed = parse_ecg_bytes(truncated)
        self.assertEqual(len(parsed.blocks), 1)
        self.assertEqual(parsed.bad_blocks, 1)
        self.assertTrue(parsed.truncated)
        self.assertEqual(parsed.leftover_bytes, 4)

    def test_unknown_trailing_garbage_block_is_skipped(self):
        data = build_ecg_bytes(make_blocks(list(range(10))))
        data += b"\x00" * BLOCK_SIZE  # a whole bogus block
        parsed = parse_ecg_bytes(data)
        self.assertEqual(len(parsed.blocks), 1)
        self.assertEqual(parsed.bad_blocks, 1)


class CsvExportTests(unittest.TestCase):
    def setUp(self):
        self._tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self._tmp.cleanup)

    def _path(self, name):
        return os.path.join(self._tmp.name, name)

    def test_columns_values_and_ordering(self):
        # Two blocks; the second is given a smaller start_index so the export
        # must sort by start_index rather than file order.
        late = EcgBlock(seq=1, start_index=160, count=2, flags=0x02,
                        hr_x10=720, samples=(2000, -3000))
        early = EcgBlock(seq=0, start_index=0, count=3, flags=0x02,
                         hr_x10=720, samples=(1000, 0, 500))

        out = self._path("out.csv")
        rows = export_csv([late, early], out)
        self.assertEqual(rows, 5)

        with open(out, newline="", encoding="utf-8") as handle:
            reader = csv.reader(handle)
            header = next(reader)
            data = list(reader)

        self.assertEqual(tuple(header), CSV_COLUMNS)
        self.assertEqual(data[0], ["0", "1000", "1.000", "2", "720"])
        self.assertEqual(data[1], ["1", "0", "0.000", "2", "720"])
        self.assertEqual(data[2], ["2", "500", "0.500", "2", "720"])
        self.assertEqual(data[3], ["160", "2000", "2.000", "2", "720"])
        self.assertEqual(data[4], ["161", "-3000", "-3.000", "2", "720"])

        # mv == uv / 1000.0 for every row.
        for row in data:
            self.assertAlmostEqual(float(row[2]), int(row[1]) / 1000.0, places=6)

        indices = [int(row[0]) for row in data]
        self.assertEqual(indices, sorted(indices))


if __name__ == "__main__":
    unittest.main()