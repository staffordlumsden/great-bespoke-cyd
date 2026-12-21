#!/usr/bin/env python3
"""Unit tests for the CPZ-CYD v1 CM0 companion daemon protocol codec."""
import struct
import unittest

import cpz_cyd_daemon as d


class CpzDaemonProtocolTests(unittest.TestCase):
    def _parse_all(self, data: bytes):
        parser = d.FrameParser()
        frames = []
        crc_errors = 0
        for b in data:
            f, err, _ = parser.feed(b)
            if err:
                crc_errors += 1
            if f is not None:
                frames.append(f)
        return frames, crc_errors

    def test_crc16_ccitt_false_vector(self):
        self.assertEqual(d.crc16_ccitt_false(b"123456789"), 0x29B1)

    def test_mode_and_heartbeat_round_trip(self):
        wire = d.encode_mode_set(7, d.MODE_MIRROR, 1) + d.encode_heartbeat(8, 123456, d.MODE_MIRROR)
        frames, errs = self._parse_all(wire)
        self.assertEqual(errs, 0)
        self.assertEqual(len(frames), 2)
        self.assertEqual(frames[0].msg_type, d.MSG_MODE_SET)
        self.assertEqual(frames[0].seq, 7)
        self.assertEqual(struct.unpack("<BB", frames[0].payload), (d.MODE_MIRROR, 1))
        self.assertEqual(frames[1].msg_type, d.MSG_HEARTBEAT)
        self.assertEqual(struct.unpack("<IB", frames[1].payload), (123456, d.MODE_MIRROR))

    def test_bad_crc_detected_and_recovers(self):
        good = bytearray(d.encode_mode_set(1, d.MODE_KEYBOARD, 0))
        good[-1] ^= 0xFF
        next_ok = d.encode_heartbeat(2, 50, d.MODE_KEYBOARD)
        frames, errs = self._parse_all(bytes(good) + next_ok)
        self.assertEqual(errs, 1)
        self.assertEqual(len(frames), 1)
        self.assertEqual(frames[0].seq, 2)

    def test_rle_compression_and_band_split(self):
        demo = d.make_demo_frame_rgb565(320, 240)
        bands = d.split_rect_bands(0, 0, 320, 240, demo)
        total_rows = sum(b[3] for b in bands)
        self.assertEqual(total_rows, 240)
        for idx, (bx, by, bw, bh, pix) in enumerate(bands):
            frame_bytes = d.encode_rect_best(idx, bx, by, bw, bh, pix)
            frames, errs = self._parse_all(frame_bytes)
            self.assertEqual(errs, 0)
            self.assertEqual(len(frames), 1)
            self.assertIn(frames[0].msg_type, (d.MSG_DISP_RECT_RAW, d.MSG_DISP_RECT_RLE))
            self.assertLessEqual(len(frames[0].payload), d.MAX_PAYLOAD)

    def test_touch_and_ack_parsers(self):
        touch = struct.pack("<BHH", d.TOUCH_DOWN, 160, 120)
        self.assertEqual(d.parse_touch_event(touch), (d.TOUCH_DOWN, 160, 120))
        self.assertIsNone(d.parse_touch_event(b"\x01"))
        self.assertEqual(d.parse_ack(struct.pack("<BB", 9, d.ACK_OK)), (9, d.ACK_OK))


if __name__ == "__main__":
    unittest.main()
