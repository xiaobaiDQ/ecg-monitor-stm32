"""Protocol state-machine tests (engineering plan v2, sections 7.1-7.3)."""

import unittest

from pc_host.protocol import (
    HR_INVALID,
    MAX_WAVE_COUNT,
    VER_TYPE_STATUS,
    VER_TYPE_WAVE,
    EcgFrame,
    FrameFlags,
    FrameStreamParser,
    build_frame,
    crc16_modbus,
    decode_int24,
    encode_frame,
    encode_int24,
    frames_to_sample_rows,
)

# Official frames copied verbatim from section 7.2 of the engineering plan.
OFFICIAL_WAVE_FRAME = bytes.fromhex(
    "AA 55 11 01 01 00 00 00 00 D0 02 02 E8 03 00 2D E9"
)
OFFICIAL_STATUS_FRAME = bytes.fromhex(
    "AA 55 12 05 00 34 12 00 00 D0 02 03 D9 21"
)


class CrcTests(unittest.TestCase):
    def test_crc16_modbus_check_value(self):
        # CRC-16/MODBUS check value for the ASCII string "123456789".
        self.assertEqual(crc16_modbus(b"123456789"), 0x4B37)

    def test_crc_matches_official_frames(self):
        self.assertEqual(
            crc16_modbus(OFFICIAL_WAVE_FRAME[2:-2]),
            int.from_bytes(OFFICIAL_WAVE_FRAME[-2:], "little"),
        )
        self.assertEqual(
            crc16_modbus(OFFICIAL_STATUS_FRAME[2:-2]),
            int.from_bytes(OFFICIAL_STATUS_FRAME[-2:], "little"),
        )


class Int24Tests(unittest.TestCase):
    def test_roundtrip_extremes(self):
        for value in (-0x800000, -1, 0, 1, 0x7FFFFF, 1000, -1000):
            encoded = encode_int24(value)
            self.assertEqual(len(encoded), 3)
            self.assertEqual(decode_int24(encoded), value)

    def test_little_endian(self):
        self.assertEqual(encode_int24(0x123456), b"\x56\x34\x12")

    def test_range_rejected(self):
        with self.assertRaises(ValueError):
            encode_int24(0x800000)
        with self.assertRaises(ValueError):
            encode_int24(-0x800001)


class OfficialFrameTests(unittest.TestCase):
    """Section 7.2 exact frame comparison."""

    def test_official_wave_frame(self):
        parser = FrameStreamParser()
        frames = parser.feed(OFFICIAL_WAVE_FRAME)

        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertTrue(frame.is_waveform)
        self.assertEqual(frame.frame_type, VER_TYPE_WAVE)
        self.assertEqual(frame.seq, 1)
        self.assertEqual(frame.count, 1)
        self.assertEqual(frame.start_index, 0)
        self.assertEqual(frame.hr_x10, 720)
        self.assertEqual(frame.hr_bpm, 72.0)
        self.assertEqual(frame.flags, 0x02)
        self.assertEqual(frame.samples, (1000,))
        self.assertEqual(frame.flag_bits, FrameFlags.RECORDING)

    def test_official_status_frame(self):
        parser = FrameStreamParser()
        frames = parser.feed(OFFICIAL_STATUS_FRAME)

        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertTrue(frame.is_status)
        self.assertEqual(frame.frame_type, VER_TYPE_STATUS)
        self.assertEqual(frame.seq, 5)
        self.assertEqual(frame.count, 0)
        self.assertEqual(frame.start_index, 0x1234)
        self.assertEqual(frame.hr_x10, 720)
        self.assertEqual(frame.flags, 0x03)
        self.assertEqual(frame.samples, ())
        # flags 0x03 == ELECTRODE_OFF | RECORDING
        self.assertTrue(frame.flag_bits & FrameFlags.ELECTRODE_OFF)
        self.assertTrue(frame.flag_bits & FrameFlags.RECORDING)

    def test_encode_reproduces_official_bytes(self):
        wave = FrameStreamParser().feed(OFFICIAL_WAVE_FRAME)[0]
        status = FrameStreamParser().feed(OFFICIAL_STATUS_FRAME)[0]
        self.assertEqual(encode_frame(wave), OFFICIAL_WAVE_FRAME)
        self.assertEqual(encode_frame(status), OFFICIAL_STATUS_FRAME)

    def test_build_frame_matches_official_bytes(self):
        self.assertEqual(
            build_frame(VER_TYPE_WAVE, seq=1, start_index=0, hr_x10=720,
                        flags=0x02, samples=[1000]),
            OFFICIAL_WAVE_FRAME,
        )
        self.assertEqual(
            build_frame(VER_TYPE_STATUS, seq=5, start_index=0x1234,
                        hr_x10=720, flags=0x03),
            OFFICIAL_STATUS_FRAME,
        )


class StreamReassemblyTests(unittest.TestCase):
    def _wave_frame_bytes(self):
        return build_frame(
            VER_TYPE_WAVE, seq=7, start_index=280, hr_x10=655,
            flags=0x02, samples=[-8388608, -1, 0, 1, 8388607],
        )

    def test_single_byte_fragments(self):
        data = self._wave_frame_bytes()
        parser = FrameStreamParser()
        frames = []
        for index in range(len(data)):
            frames.extend(parser.feed(data[index:index + 1]))
        self.assertEqual(len(frames), 1)
        frame = frames[0]
        self.assertEqual(frame.seq, 7)
        self.assertEqual(frame.start_index, 280)
        self.assertEqual(frame.hr_x10, 655)
        self.assertEqual(frame.samples, (-8388608, -1, 0, 1, 8388607))

    def test_fragments_of_every_size_one_to_twenty(self):
        data = self._wave_frame_bytes()
        for size in range(1, 21):
            parser = FrameStreamParser()
            frames = []
            for offset in range(0, len(data), size):
                frames.extend(parser.feed(data[offset:offset + size]))
            self.assertEqual(len(frames), 1, "fragment size %d" % size)
            self.assertEqual(frames[0].samples,
                             (-8388608, -1, 0, 1, 8388607))

    def test_concatenated_frames_in_one_chunk(self):
        first = self._wave_frame_bytes()
        second = build_frame(VER_TYPE_WAVE, seq=8, start_index=285,
                             hr_x10=655, flags=0x02, samples=[10])
        parser = FrameStreamParser()
        frames = parser.feed(first + second)
        self.assertEqual([frame.seq for frame in frames], [7, 8])
        self.assertEqual(parser.buffered_bytes, 0)
        self.assertEqual(parser.stats.dropped_frames, 0)
        self.assertEqual(parser.stats.dropped_samples, 0)

    def test_leading_garbage_is_discarded(self):
        data = self._wave_frame_bytes()
        parser = FrameStreamParser()
        frames = parser.feed(b"\x00\x01\x02\x03\xFF" + data)
        self.assertEqual(len(frames), 1)
        self.assertEqual(parser.stats.discarded_bytes, 5)

    def test_partial_frame_is_buffered_until_complete(self):
        data = self._wave_frame_bytes()
        parser = FrameStreamParser()
        self.assertEqual(parser.feed(data[:10]), [])
        self.assertEqual(parser.buffered_bytes, 10)
        frames = parser.feed(data[10:])
        self.assertEqual(len(frames), 1)

    def test_empty_feed_is_a_noop(self):
        parser = FrameStreamParser()
        self.assertEqual(parser.feed(b""), [])

    def test_non_bytes_rejected(self):
        parser = FrameStreamParser()
        with self.assertRaises(TypeError):
            parser.feed("AABB")  # type: ignore[arg-type]


class RejectionTests(unittest.TestCase):
    def test_false_sof_resynchronises(self):
        parser = FrameStreamParser()
        frames = parser.feed(b"\xAA\x55\x99\x00" + OFFICIAL_WAVE_FRAME)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 1)
        self.assertEqual(parser.stats.invalid_type, 1)

    def test_unknown_ver_type_rejected(self):
        parser = FrameStreamParser()
        frames = parser.feed(b"\xAA\x55\x99\x00\x00" + b"\x00" * 9)
        self.assertEqual(frames, [])
        self.assertEqual(parser.stats.invalid_type, 1)
        self.assertEqual(parser.stats.rejected_frames, 1)

    def test_wave_count_zero_rejected(self):
        parser = FrameStreamParser()
        frames = parser.feed(b"\xAA\x55\x11\x00\x00" + b"\x00" * 9)
        self.assertEqual(frames, [])
        self.assertEqual(parser.stats.invalid_count, 1)

    def test_wave_count_above_twenty_rejected(self):
        parser = FrameStreamParser()
        count = MAX_WAVE_COUNT + 1
        frames = parser.feed(b"\xAA\x55\x11\x00" + bytes([count]) + b"\x00" * 9)
        self.assertEqual(frames, [])
        self.assertEqual(parser.stats.invalid_count, 1)

    def test_status_count_nonzero_rejected(self):
        parser = FrameStreamParser()
        frames = parser.feed(b"\xAA\x55\x12\x00\x01" + b"\x00" * 9)
        self.assertEqual(frames, [])
        self.assertEqual(parser.stats.invalid_count, 1)

    def test_crc_error_rejected_then_recovers(self):
        corrupted = bytearray(OFFICIAL_WAVE_FRAME)
        corrupted[12] ^= 0xFF  # flip a sample byte
        parser = FrameStreamParser()
        frames = parser.feed(bytes(corrupted) + OFFICIAL_WAVE_FRAME)

        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 1)
        self.assertEqual(parser.stats.crc_errors, 1)
        self.assertEqual(parser.stats.frames_total, 1)

    def test_length_short_of_crc_waits(self):
        parser = FrameStreamParser()
        # Complete 20-sample waveform frame would be 74 bytes; feed 73.
        data = build_frame(
            VER_TYPE_WAVE, seq=0, start_index=0, hr_x10=720, flags=0,
            samples=list(range(20)),
        )
        self.assertEqual(len(data), 74)
        self.assertEqual(parser.feed(data[:73]), [])
        self.assertEqual(parser.stats.rejected_frames, 0)
        self.assertEqual(len(parser.feed(data[73:])), 1)


class FlagAndRateTests(unittest.TestCase):
    def test_invalid_heart_rate(self):
        frame = FrameStreamParser().feed(
            build_frame(VER_TYPE_STATUS, seq=0, start_index=0,
                        hr_x10=HR_INVALID, flags=0)
        )[0]
        self.assertFalse(frame.hr_valid)
        self.assertIsNone(frame.hr_bpm)

    def test_all_flag_bits(self):
        expected = (
            FrameFlags.ELECTRODE_OFF
            | FrameFlags.RECORDING
            | FrameFlags.HR_ALARM
            | FrameFlags.ALARM_MUTED
            | FrameFlags.SD_FAULT
            | FrameFlags.OVERFLOW
        )
        frame = FrameStreamParser().feed(
            build_frame(VER_TYPE_STATUS, seq=0, start_index=0,
                        hr_x10=720, flags=int(expected))
        )[0]
        self.assertEqual(frame.flag_bits, expected)


class LossStatisticsTests(unittest.TestCase):
    def _wave(self, seq, start_index, count=20):
        return build_frame(
            VER_TYPE_WAVE, seq=seq, start_index=start_index, hr_x10=720,
            flags=0, samples=[0] * count,
        )

    def test_sequence_wraps_255_to_0_without_loss(self):
        parser = FrameStreamParser()
        frames = parser.feed(
            self._wave(254, 0) + self._wave(255, 20) + self._wave(0, 40)
        )
        self.assertEqual(len(frames), 3)
        self.assertEqual(parser.stats.dropped_frames, 0)
        self.assertEqual(parser.stats.dropped_samples, 0)

    def test_dropped_frame_and_sample_counts(self):
        parser = FrameStreamParser()
        parser.feed(self._wave(0, 0) + self._wave(2, 60))
        # seq 1 is missing -> one dropped frame.
        self.assertEqual(parser.stats.dropped_frames, 1)
        # expected next start_index is 20, arrived at 60 -> 40 samples lost.
        self.assertEqual(parser.stats.dropped_samples, 40)

    def test_status_frame_does_not_skew_sample_count(self):
        parser = FrameStreamParser()
        parser.feed(self._wave(0, 0))
        parser.feed(build_frame(VER_TYPE_STATUS, seq=1, start_index=100,
                                hr_x10=720, flags=0))
        parser.feed(self._wave(2, 20))
        self.assertEqual(parser.stats.dropped_samples, 0)
        self.assertEqual(parser.stats.dropped_frames, 0)

    def test_frames_to_sample_rows(self):
        frame = FrameStreamParser().feed(
            build_frame(VER_TYPE_WAVE, seq=0, start_index=42, hr_x10=600,
                        flags=0x02, samples=[-5, 0, 5])
        )[0]
        rows = list(frames_to_sample_rows([frame]))
        self.assertEqual(rows, [
            (42, -5, 0x02, 600),
            (43, 0, 0x02, 600),
            (44, 5, 0x02, 600),
        ])


class LinkTimeoutTests(unittest.TestCase):
    def test_two_second_timeout_clears_buffer(self):
        parser = FrameStreamParser()
        parser.feed(OFFICIAL_WAVE_FRAME, now=1000.0)

        # A partial next frame sits in the buffer.
        parser.feed(OFFICIAL_WAVE_FRAME[:10], now=1000.5)
        self.assertEqual(parser.buffered_bytes, 10)

        self.assertFalse(parser.poll_link_timeout(now=1001.9))
        self.assertTrue(parser.poll_link_timeout(now=1002.1))
        self.assertTrue(parser.link_lost)
        self.assertTrue(parser.take_link_loss())
        self.assertEqual(parser.buffered_bytes, 0)
        self.assertEqual(parser.stats.link_losses, 1)

    def test_no_repeated_timeout_without_new_frames(self):
        parser = FrameStreamParser()
        parser.feed(OFFICIAL_WAVE_FRAME, now=0.0)
        self.assertTrue(parser.poll_link_timeout(now=3.0))
        self.assertFalse(parser.poll_link_timeout(now=6.0))
        self.assertEqual(parser.stats.link_losses, 1)

    def test_new_frame_restores_link(self):
        parser = FrameStreamParser()
        parser.feed(OFFICIAL_WAVE_FRAME, now=0.0)
        self.assertTrue(parser.poll_link_timeout(now=3.0))
        self.assertTrue(parser.take_link_loss())

        parser.feed(OFFICIAL_WAVE_FRAME, now=3.1)
        self.assertFalse(parser.link_lost)
        self.assertFalse(parser.take_link_loss())

    def test_feed_triggers_timeout_automatically(self):
        parser = FrameStreamParser()
        parser.feed(OFFICIAL_WAVE_FRAME, now=0.0)
        # Feeding after a 2 s silence must reset sync state, then accept.
        frames = parser.feed(OFFICIAL_WAVE_FRAME, now=2.5)
        self.assertEqual(len(frames), 1)
        self.assertEqual(parser.stats.link_losses, 1)


if __name__ == "__main__":
    unittest.main()