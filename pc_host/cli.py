"""Command line entry points for the ECG PC host skeleton.

Examples::

    python -m pc_host sd2csv --input ECG0001.ECG --output ECG0001.csv
    python -m pc_host inspect --input ECG0001.ECG
    python -m pc_host mock --seconds 10 --out-csv mock.csv --fragment
    python -m pc_host ble --name-prefix HC-08 --duration 30 --out-csv live.csv
    python -m pc_host ble --mock --seconds 5
    python -m pc_host gui

Only ``ble`` needs the optional ``bleak`` dependency; ``gui`` additionally needs
PySide6 + pyqtgraph, while ``sd2csv``, ``inspect`` and ``mock`` run on the
standard library alone.
"""

from __future__ import annotations

import argparse
import asyncio
import random
import sys
from typing import Optional, Sequence

from . import __version__
from .mock import (
    DEFAULT_SAMPLES_PER_FRAME,
    DEFAULT_SAMPLE_RATE,
    fragment_bytes,
    generate_mock_frames,
)
from .protocol import FrameStreamParser, ParserStats, encode_frame, frames_to_sample_rows
from .sd_parser import export_csv, parse_ecg_file, write_csv_rows


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------

def _print_stats(stats: ParserStats, indent: str = "  ") -> None:
    for key, value in stats.as_dict().items():
        print("%s%-18s %s" % (indent, key + ":", value))


def _run_mock(
    *,
    seconds: float,
    sample_rate: int = DEFAULT_SAMPLE_RATE,
    samples_per_frame: int = DEFAULT_SAMPLES_PER_FRAME,
    out_csv: Optional[str] = None,
    fragment: bool = False,
    max_chunk: int = 20,
    seed: int = 42,
) -> ParserStats:
    parser = FrameStreamParser()
    rng = random.Random(seed)
    parsed = []
    frame_bytes = 0
    fragment_count = 0

    for frame in generate_mock_frames(
        duration_s=seconds,
        sample_rate=sample_rate,
        samples_per_frame=samples_per_frame,
    ):
        payload = encode_frame(frame)
        frame_bytes += len(payload)
        if fragment:
            for chunk in fragment_bytes(payload, rng=rng, max_chunk=max_chunk):
                fragment_count += 1
                parsed.extend(parser.feed(chunk))
        else:
            parsed.extend(parser.feed(payload))

    stats = parser.stats
    print("mock stream: %d frame bytes, %d pieces fed" %
          (frame_bytes, fragment_count if fragment else stats.frames_total))
    print("nominal: %.1f s at %d SPS, %d samples/frame" %
          (seconds, sample_rate, samples_per_frame))
    print("decoded:")
    _print_stats(stats)

    if out_csv is not None:
        rows = write_csv_rows(frames_to_sample_rows(parsed), out_csv)
        print("csv: %d rows written to %s" % (rows, out_csv))

    return stats


def _cmd_sd2csv(args) -> int:
    parsed = parse_ecg_file(args.input)
    rows = export_csv(parsed.blocks, args.output)
    print("input  : %s" % args.input)
    print("header : version=%d sample_rate=%d gain=%d channel_cfg=0x%04X" % (
        parsed.header.version,
        parsed.header.sample_rate,
        parsed.header.gain,
        parsed.header.channel_cfg,
    ))
    print("blocks : %d good, %d bad%s" % (
        len(parsed.blocks),
        parsed.bad_blocks,
        " (truncated tail)" if parsed.truncated else "",
    ))
    print("samples: %d (%.2f s)" % (parsed.total_samples, parsed.duration_s))
    print("csv    : %d rows written to %s" % (rows, args.output))
    return 0


def _cmd_inspect(args) -> int:
    parsed = parse_ecg_file(args.input)
    header = parsed.header
    print("file            : %s" % args.input)
    print("version         : %d" % header.version)
    print("header_len      : %d" % header.header_len)
    print("sample_rate     : %d" % header.sample_rate)
    print("start_uptime_ms : %d" % header.start_uptime_ms)
    print("channel_cfg     : 0x%04X" % header.channel_cfg)
    print("gain            : %d" % header.gain)
    print("blocks_good     : %d" % len(parsed.blocks))
    print("blocks_bad      : %d" % parsed.bad_blocks)
    print("truncated       : %s" % parsed.truncated)
    print("leftover_bytes  : %d" % parsed.leftover_bytes)
    print("total_samples   : %d" % parsed.total_samples)
    print("duration_s      : %.3f" % parsed.duration_s)
    if parsed.blocks:
        first, last = parsed.blocks[0], parsed.blocks[-1]
        print("first_block     : seq=%d start_index=%d count=%d" % (
            first.seq, first.start_index, first.count))
        print("last_block      : seq=%d start_index=%d count=%d" % (
            last.seq, last.start_index, last.count))
    return 0


def _cmd_mock(args) -> int:
    _run_mock(
        seconds=args.seconds,
        sample_rate=args.sample_rate,
        out_csv=args.out_csv,
        fragment=args.fragment,
        max_chunk=args.max_chunk,
        seed=args.seed,
    )
    return 0


def _cmd_ble(args) -> int:
    if args.mock:
        _run_mock(
            seconds=args.seconds,
            sample_rate=args.sample_rate,
            out_csv=args.out_csv,
            fragment=args.fragment,
            max_chunk=args.max_chunk,
            seed=args.seed,
        )
        return 0

    from .ble_receiver import BleUnavailableError, EcgBleReceiver, ReceiverConfig

    receiver = EcgBleReceiver(
        config=ReceiverConfig(
            name_prefix=args.name_prefix,
            scan_timeout_s=args.scan_timeout,
        )
    )
    try:
        stats = asyncio.run(receiver.run(duration_s=args.duration))
    except BleUnavailableError as exc:
        print("BLE unavailable: %s" % exc, file=sys.stderr)
        return 2
    except KeyboardInterrupt:
        print("\ninterrupted", file=sys.stderr)
        return 130

    print("received:")
    _print_stats(stats)
    if args.out_csv is not None:
        rows = write_csv_rows(frames_to_sample_rows(receiver.frames), args.out_csv)
        print("csv: %d rows written to %s" % (rows, args.out_csv))
    return 0


def _cmd_gui(args) -> int:
    from .gui import run_gui

    try:
        return run_gui(
            source=args.source,
            name_prefix=args.name_prefix,
            scan_timeout_s=args.scan_timeout,
            open_ecg=args.open_ecg,
            screenshot=args.screenshot,
            screenshot_delay=args.screenshot_delay,
            exit_after=args.exit_after,
        )
    except ImportError as exc:
        print(
            "图形界面依赖缺失：%s\n"
            "请在仓库虚拟环境中执行：python -m pip install -r pc_host/requirements.txt"
            % exc,
            file=sys.stderr,
        )
        return 2


# ---------------------------------------------------------------------------
# Argument parsing
# ---------------------------------------------------------------------------

def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="pc_host",
        description="Portable single-lead ECG monitor - PC host skeleton",
    )
    parser.add_argument("--version", action="version", version="%(prog)s " + __version__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    sd = subparsers.add_parser("sd2csv", help="parse a .ECG file and export CSV")
    sd.add_argument("--input", required=True, help="input .ECG file")
    sd.add_argument("--output", required=True, help="output .csv file")
    sd.set_defaults(func=_cmd_sd2csv)

    inspect = subparsers.add_parser("inspect", help="print .ECG file summary")
    inspect.add_argument("--input", required=True, help="input .ECG file")
    inspect.set_defaults(func=_cmd_inspect)

    mock = subparsers.add_parser("mock", help="run the offline synthetic stream")
    mock.add_argument("--seconds", type=float, default=10.0,
                      help="simulated stream length (default 10)")
    mock.add_argument("--sample-rate", type=int, default=DEFAULT_SAMPLE_RATE,
                      help="samples per second (default 250)")
    mock.add_argument("--out-csv", default=None, help="optional CSV output path")
    mock.add_argument("--fragment", action="store_true",
                      help="split frames into random 1..max-chunk BLE-sized pieces")
    mock.add_argument("--max-chunk", type=int, default=20,
                      help="largest fragment size for --fragment (default 20)")
    mock.add_argument("--seed", type=int, default=42, help="fragment RNG seed")
    mock.set_defaults(func=_cmd_mock)

    ble = subparsers.add_parser("ble", help="connect to a real device, or --mock")
    ble.add_argument("--name-prefix", default="HC-08",
                     help="BLE device name prefix (default HC-08)")
    ble.add_argument("--scan-timeout", type=float, default=10.0,
                     help="scan timeout in seconds (default 10)")
    ble.add_argument("--duration", type=float, default=None,
                     help="receive duration in seconds (default: until disconnect)")
    ble.add_argument("--out-csv", default=None, help="optional CSV output path")
    ble.add_argument("--mock", action="store_true",
                     help="run the offline synthetic stream instead of BLE")
    ble.add_argument("--seconds", type=float, default=10.0,
                     help="simulated stream length for --mock (default 10)")
    ble.add_argument("--sample-rate", type=int, default=DEFAULT_SAMPLE_RATE,
                     help="simulated sample rate for --mock (default 250)")
    ble.add_argument("--fragment", action="store_true",
                     help="fragment the mock stream into BLE-sized pieces")
    ble.add_argument("--max-chunk", type=int, default=20,
                     help="largest mock fragment size (default 20)")
    ble.add_argument("--seed", type=int, default=42, help="fragment RNG seed")
    ble.set_defaults(func=_cmd_ble)

    gui = subparsers.add_parser("gui", help="open the desktop waveform demo")
    gui.add_argument("--source", choices=("mock", "ble"), default="mock",
                     help="initial data source (default mock)")
    gui.add_argument("--name-prefix", default="HC-08",
                     help="BLE device name prefix (default HC-08)")
    gui.add_argument("--scan-timeout", type=float, default=10.0,
                     help="BLE scan timeout in seconds (default 10)")
    gui.add_argument("--open-ecg", default=None,
                     help="open a .ECG file for playback at startup")
    gui.add_argument("--screenshot", default=None,
                     help="save one window screenshot to this PNG and keep running")
    gui.add_argument("--screenshot-delay", type=float, default=2.0,
                     help="seconds to wait before --screenshot (default 2)")
    gui.add_argument("--exit-after", type=float, default=None,
                     help="quit automatically after N seconds (default: never)")
    gui.set_defaults(func=_cmd_gui)

    return parser


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    return int(args.func(args))


if __name__ == "__main__":  # pragma: no cover
    raise SystemExit(main())