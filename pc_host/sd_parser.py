"""SD card ``.ECG`` file parser and CSV export (plan sections 6.4 and 7.4).

File layout::

    [ 64-byte file header ][ 512-byte block ][ 512-byte block ] ...

File header (64 bytes, little-endian)::

    off  len  field
    0    4    magic          "ECG1"
    4    2    version        1
    6    2    header_len     64
    8    4    sample_rate    500
    12   4    start_uptime_ms
    16   2    channel_cfg    0x0001 = channel 1
    18   1    gain           6
    19   45   reserved       zero

Data block (512 bytes, little-endian)::

    off  len  field
    0    4    magic          "EB01"
    4    4    seq            block sequence, from 0
    8    4    start_index    global index of first sample
    12   2    count          real sample count, normally 160
    14   2    flags          same meaning as the BLE flag byte
    16   2    hr_x10         heart rate at block start
    18   10   reserved       zero
    28   480  samples        160 x int24 LE
    508  2    crc16          CRC-16/MODBUS over bytes 0..507
    510  2    reserved       zero

The tail block may carry fewer than 160 samples; the unused sample slots are
zero-filled and the CRC still covers the full ``0..507`` range, so the parser
needs no special case for the tail.
"""

from __future__ import annotations

import csv
import struct
from dataclasses import dataclass
from typing import Iterable, Iterator, List, Optional, Sequence, Tuple

from .protocol import HR_INVALID, crc16_modbus, decode_int24, encode_int24

# ---------------------------------------------------------------------------
# Constants
# ---------------------------------------------------------------------------

FILE_HEADER_MAGIC = b"ECG1"
FILE_HEADER_SIZE = 64

BLOCK_MAGIC = b"EB01"
BLOCK_SIZE = 512
SAMPLES_PER_BLOCK = 160
SAMPLE_BYTES = 3
SAMPLES_OFFSET = 28
BLOCK_CRC_OFFSET = 508

DEFAULT_VERSION = 1
DEFAULT_SAMPLE_RATE = 500
DEFAULT_CHANNEL_CFG = 0x0001
DEFAULT_GAIN = 6

CSV_COLUMNS = ("start_index", "uv", "mv", "flags", "hr_x10")

# bytes covered by the block CRC: 0..507 inclusive
_CRC_COVERAGE = BLOCK_CRC_OFFSET


# ---------------------------------------------------------------------------
# Data model
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class EcgFileHeader:
    """Decoded 64-byte ``ECG1`` file header."""

    version: int = DEFAULT_VERSION
    header_len: int = FILE_HEADER_SIZE
    sample_rate: int = DEFAULT_SAMPLE_RATE
    start_uptime_ms: int = 0
    channel_cfg: int = DEFAULT_CHANNEL_CFG
    gain: int = DEFAULT_GAIN


@dataclass(frozen=True)
class EcgBlock:
    """One decoded 512-byte ``EB01`` data block."""

    seq: int
    start_index: int
    count: int
    flags: int
    hr_x10: int
    samples: Tuple[int, ...]

    @property
    def hr_valid(self) -> bool:
        return self.hr_x10 != HR_INVALID

    @property
    def hr_bpm(self) -> Optional[float]:
        if not self.hr_valid:
            return None
        return self.hr_x10 / 10.0


@dataclass
class EcgFile:
    """A parsed ``.ECG`` file plus tolerance counters."""

    header: EcgFileHeader
    blocks: List[EcgBlock]
    bad_blocks: int = 0
    truncated: bool = False
    leftover_bytes: int = 0

    @property
    def total_samples(self) -> int:
        return sum(block.count for block in self.blocks)

    @property
    def duration_s(self) -> float:
        if self.header.sample_rate <= 0:
            return 0.0
        return self.total_samples / float(self.header.sample_rate)


# ---------------------------------------------------------------------------
# Encoding helpers (used by the tests and the offline fixtures)
# ---------------------------------------------------------------------------

def build_file_header(header: Optional[EcgFileHeader] = None) -> bytes:
    """Encode a 64-byte ``ECG1`` file header."""

    if header is None:
        header = EcgFileHeader()
    if header.header_len != FILE_HEADER_SIZE:
        raise ValueError("header_len must be %d" % FILE_HEADER_SIZE)

    buf = bytearray(FILE_HEADER_SIZE)
    buf[0:4] = FILE_HEADER_MAGIC
    struct.pack_into(
        "<HHIIHB",
        buf,
        4,
        header.version,
        header.header_len,
        header.sample_rate,
        header.start_uptime_ms,
        header.channel_cfg,
        header.gain,
    )
    return bytes(buf)


def build_block_bytes(block: EcgBlock) -> bytes:
    """Encode one :class:`EcgBlock` into a 512-byte block with valid CRC."""

    if not 0 <= block.count <= SAMPLES_PER_BLOCK:
        raise ValueError("block count must be 0..%d" % SAMPLES_PER_BLOCK)
    if len(block.samples) < block.count:
        raise ValueError("samples shorter than count")
    if block.count > 0 and len(block.samples) > SAMPLES_PER_BLOCK:
        raise ValueError("too many samples for one block")

    buf = bytearray(BLOCK_SIZE)
    buf[0:4] = BLOCK_MAGIC
    struct.pack_into(
        "<IIHHH",
        buf,
        4,
        block.seq & 0xFFFFFFFF,
        block.start_index & 0xFFFFFFFF,
        block.count,
        block.flags & 0xFFFF,
        block.hr_x10 & 0xFFFF,
    )
    for index in range(block.count):
        offset = SAMPLES_OFFSET + index * SAMPLE_BYTES
        buf[offset:offset + SAMPLE_BYTES] = encode_int24(int(block.samples[index]))

    crc = crc16_modbus(bytes(buf[:_CRC_COVERAGE]))
    struct.pack_into("<H", buf, BLOCK_CRC_OFFSET, crc)
    return bytes(buf)


def make_blocks(
    samples: Sequence[int],
    *,
    start_index: int = 0,
    flags: int = 0,
    hr_x10: int = HR_INVALID,
    seq_start: int = 0,
) -> List[EcgBlock]:
    """Split *samples* into full 160-sample blocks plus an optional tail."""

    blocks: List[EcgBlock] = []
    seq = seq_start
    for offset in range(0, len(samples), SAMPLES_PER_BLOCK):
        chunk = tuple(int(value) for value in samples[offset:offset + SAMPLES_PER_BLOCK])
        blocks.append(
            EcgBlock(
                seq=seq,
                start_index=start_index + offset,
                count=len(chunk),
                flags=flags,
                hr_x10=hr_x10,
                samples=chunk,
            )
        )
        seq += 1
    return blocks


def build_ecg_bytes(
    blocks: Iterable[EcgBlock],
    header: Optional[EcgFileHeader] = None,
) -> bytes:
    """Serialise a header followed by the given blocks."""

    out = bytearray(build_file_header(header))
    for block in blocks:
        out += build_block_bytes(block)
    return bytes(out)


def write_ecg_file(
    path: str,
    blocks: Iterable[EcgBlock],
    header: Optional[EcgFileHeader] = None,
) -> int:
    """Write a ``.ECG`` file and return its total length in bytes."""

    data = build_ecg_bytes(blocks, header)
    with open(path, "wb") as handle:
        handle.write(data)
    return len(data)


# ---------------------------------------------------------------------------
# Parsing
# ---------------------------------------------------------------------------

def parse_file_header(data: bytes) -> EcgFileHeader:
    """Decode and validate the 64-byte ``ECG1`` file header."""

    if len(data) < FILE_HEADER_SIZE:
        raise ValueError(
            "file shorter than %d-byte header (%d bytes)"
            % (FILE_HEADER_SIZE, len(data))
        )
    if data[0:4] != FILE_HEADER_MAGIC:
        raise ValueError("bad file magic %r, expected %r"
                         % (bytes(data[0:4]), FILE_HEADER_MAGIC))

    version, header_len, sample_rate, start_uptime_ms, channel_cfg, gain = \
        struct.unpack_from("<HHIIHB", data, 4)
    if header_len != FILE_HEADER_SIZE:
        raise ValueError("unexpected header_len %d, expected %d"
                         % (header_len, FILE_HEADER_SIZE))
    return EcgFileHeader(
        version=version,
        header_len=header_len,
        sample_rate=sample_rate,
        start_uptime_ms=start_uptime_ms,
        channel_cfg=channel_cfg,
        gain=gain,
    )


def parse_block(data: bytes) -> EcgBlock:
    """Decode one 512-byte block, raising ``ValueError`` on corruption."""

    if len(data) < BLOCK_SIZE:
        raise ValueError("truncated block")
    if data[0:4] != BLOCK_MAGIC:
        raise ValueError("bad block magic %r" % bytes(data[0:4]))

    crc_calc = crc16_modbus(bytes(data[:_CRC_COVERAGE]))
    crc_recv = struct.unpack_from("<H", data, BLOCK_CRC_OFFSET)[0]
    if crc_calc != crc_recv:
        raise ValueError("block CRC mismatch (calc 0x%04X, stored 0x%04X)"
                         % (crc_calc, crc_recv))

    seq, start_index, count, flags, hr_x10 = struct.unpack_from("<IIHHH", data, 4)
    if count > SAMPLES_PER_BLOCK:
        raise ValueError("block count %d exceeds %d" % (count, SAMPLES_PER_BLOCK))
    samples = tuple(
        decode_int24(data, SAMPLES_OFFSET + index * SAMPLE_BYTES)
        for index in range(count)
    )
    return EcgBlock(
        seq=seq,
        start_index=start_index,
        count=count,
        flags=flags,
        hr_x10=hr_x10,
        samples=samples,
    )


def parse_ecg_bytes(data: bytes) -> EcgFile:
    """Parse a whole ``.ECG`` byte stream.

    A corrupt or truncated block is counted in ``bad_blocks`` and skipped, so a
    power-loss tail does not hide the blocks recorded before it.
    """

    header = parse_file_header(data)
    blocks: List[EcgBlock] = []
    bad_blocks = 0
    truncated = False
    leftover = 0

    offset = FILE_HEADER_SIZE
    total = len(data)
    while offset < total:
        remaining = total - offset
        if remaining < BLOCK_SIZE:
            bad_blocks += 1
            truncated = True
            leftover = remaining
            break
        chunk = data[offset:offset + BLOCK_SIZE]
        offset += BLOCK_SIZE
        try:
            blocks.append(parse_block(chunk))
        except ValueError:
            bad_blocks += 1
            continue

    return EcgFile(
        header=header,
        blocks=blocks,
        bad_blocks=bad_blocks,
        truncated=truncated,
        leftover_bytes=leftover,
    )


def parse_ecg_file(path: str) -> EcgFile:
    """Read and parse a ``.ECG`` file from disk."""

    with open(path, "rb") as handle:
        return parse_ecg_bytes(handle.read())


# ---------------------------------------------------------------------------
# CSV export
# ---------------------------------------------------------------------------

def iter_sample_rows(
    blocks: Iterable[EcgBlock],
) -> Iterator[Tuple[int, int, int, int]]:
    """Yield ``(start_index, uv, flags, hr_x10)`` ordered by ``start_index``."""

    for block in sorted(blocks, key=lambda item: item.start_index):
        for offset, uv in enumerate(block.samples):
            yield block.start_index + offset, uv, block.flags, block.hr_x10


def write_csv_rows(
    rows: Iterable[Tuple[int, int, int, int]],
    path: str,
) -> int:
    """Write rows as ``start_index,uv,mv,flags,hr_x10`` and return the count.

    ``mv`` is ``uv / 1000.0`` and is written with exactly three decimals, which
    is loss-less for integer microvolt inputs.
    """

    count = 0
    with open(path, "w", newline="", encoding="utf-8") as handle:
        writer = csv.writer(handle)
        writer.writerow(CSV_COLUMNS)
        for start_index, uv, flags, hr_x10 in rows:
            writer.writerow(
                (start_index, uv, "%.3f" % (uv / 1000.0), flags, hr_x10)
            )
            count += 1
    return count


def export_csv(blocks: Iterable[EcgBlock], path: str) -> int:
    """Export decoded blocks to CSV, sorted by ``start_index``."""

    return write_csv_rows(iter_sample_rows(blocks), path)


def export_csv_from_file(ecg_path: str, csv_path: str) -> int:
    """Parse a ``.ECG`` file and export it to CSV in one call."""

    parsed = parse_ecg_file(ecg_path)
    return export_csv(parsed.blocks, csv_path)