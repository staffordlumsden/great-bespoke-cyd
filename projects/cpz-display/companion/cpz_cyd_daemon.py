#!/usr/bin/env python3
"""CPZ-CYD v1 USB-UART companion daemon for Cardputer Zero (Raspberry Pi CM0).

Streams dirty-rectangle RGB565 frames (RAW or RLE) to the Great Bespoke CYD
`CPZDisplay` firmware and receives TOUCH_EVENT / HEARTBEAT / ACK_NACK frames.

Opens the serial port with DTR/RTS disabled to avoid resetting the ESP32.
"""
from __future__ import annotations

import argparse
import os
import select
import struct
import sys
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Optional

PREAMBLE_0 = 0xAA
PREAMBLE_1 = 0x55
MAX_PAYLOAD = 16384
FRAME_OVERHEAD = 8
SCREEN_W = 320
SCREEN_H = 240

MSG_DISP_RECT_RAW = 0x01
MSG_DISP_RECT_RLE = 0x02
MSG_KEY_EVENT = 0x03
MSG_TOUCH_EVENT = 0x04
MSG_MODE_SET = 0x05
MSG_HEARTBEAT = 0x06
MSG_ACK_NACK = 0x07

MODE_KEYBOARD = 0
MODE_MIRROR = 1

ACK_OK = 0
ACK_CRC_ERR = 1
ACK_BUSY = 2

TOUCH_UP = 0
TOUCH_DOWN = 1
TOUCH_MOVE = 2


def crc16_ccitt_false(data: bytes) -> int:
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def encode_frame(msg_type: int, seq: int, payload: bytes = b"") -> bytes:
    if len(payload) > MAX_PAYLOAD:
        raise ValueError(f"payload too large: {len(payload)} > {MAX_PAYLOAD}")
    hdr = struct.pack("<BBH", msg_type & 0xFF, seq & 0xFF, len(payload))
    crc = crc16_ccitt_false(hdr + payload)
    return bytes((PREAMBLE_0, PREAMBLE_1)) + hdr + payload + struct.pack("<H", crc)


def encode_mode_set(seq: int, mode: int, flags: int = 0) -> bytes:
    return encode_frame(MSG_MODE_SET, seq, struct.pack("<BB", mode & 0xFF, flags & 0xFF))


def encode_heartbeat(seq: int, uptime_ms: int, mode: int) -> bytes:
    return encode_frame(MSG_HEARTBEAT, seq, struct.pack("<IB", uptime_ms & 0xFFFFFFFF, mode & 0xFF))


def encode_key_event(seq: int, state: int, mods: int, keycode: int, ascii_val: int) -> bytes:
    return encode_frame(
        MSG_KEY_EVENT,
        seq,
        struct.pack("<BBHB", state & 0xFF, mods & 0xFF, keycode & 0xFFFF, ascii_val & 0xFF),
    )


def encode_rect_raw(seq: int, x: int, y: int, w: int, h: int, pixels_rgb565_le: bytes) -> bytes:
    expected = w * h * 2
    if len(pixels_rgb565_le) != expected:
        raise ValueError(f"raw rect pixel size mismatch: {len(pixels_rgb565_le)} != {expected}")
    payload = struct.pack("<HHHH", x, y, w, h) + pixels_rgb565_le
    return encode_frame(MSG_DISP_RECT_RAW, seq, payload)


def rle_compress_rgb565(pixels_rgb565_le: bytes) -> bytes:
    if len(pixels_rgb565_le) % 2 != 0:
        raise ValueError("RGB565 buffer must have even byte length")
    out = bytearray()
    n = len(pixels_rgb565_le) // 2
    i = 0
    while i < n:
        lo = pixels_rgb565_le[i * 2]
        hi = pixels_rgb565_le[i * 2 + 1]
        run = 1
        while run < 255 and (i + run) < n:
            if pixels_rgb565_le[(i + run) * 2] == lo and pixels_rgb565_le[(i + run) * 2 + 1] == hi:
                run += 1
            else:
                break
        out.append(run)
        out.append(lo)
        out.append(hi)
        i += run
    return bytes(out)


def encode_rect_best(seq: int, x: int, y: int, w: int, h: int, pixels_rgb565_le: bytes) -> bytes:
    """Chooses RLE if smaller and within MAX_PAYLOAD, otherwise RAW."""
    hdr = struct.pack("<HHHH", x, y, w, h)
    rle = rle_compress_rgb565(pixels_rgb565_le)
    if len(rle) < len(pixels_rgb565_le) and (8 + len(rle)) <= MAX_PAYLOAD:
        return encode_frame(MSG_DISP_RECT_RLE, seq, hdr + rle)
    if (8 + len(pixels_rgb565_le)) <= MAX_PAYLOAD:
        return encode_frame(MSG_DISP_RECT_RAW, seq, hdr + pixels_rgb565_le)
    raise ValueError("rectangle exceeds MAX_PAYLOAD; split into smaller horizontal bands")


def split_rect_bands(
    x: int,
    y: int,
    w: int,
    h: int,
    pixels_rgb565_le: bytes,
    max_rows_per_band: Optional[int] = None,
) -> list[tuple[int, int, int, int, bytes]]:
    """Splits a rectangle into horizontal bands guaranteed to fit RAW MAX_PAYLOAD."""
    stride = w * 2
    max_raw_rows = max(1, (MAX_PAYLOAD - 8) // stride)
    band_h = min(max_raw_rows, max_rows_per_band or max_raw_rows)
    bands: list[tuple[int, int, int, int, bytes]] = []
    for row in range(0, h, band_h):
        ch = min(band_h, h - row)
        start = row * stride
        end = start + ch * stride
        bands.append((x, y + row, w, ch, pixels_rgb565_le[start:end]))
    return bands


@dataclass
class DecodedFrame:
    msg_type: int
    seq: int
    payload: bytes


class FrameParser:
    WAIT_AA = 0
    WAIT_55 = 1
    READ_HDR = 2
    READ_PAYLOAD = 3
    READ_CRC_LO = 4
    READ_CRC_HI = 5

    def __init__(self) -> None:
        self.reset()

    def reset(self) -> None:
        self._state = self.WAIT_AA
        self._buf = bytearray()
        self._expected_len = 0
        self._crc_lo = 0

    def feed(self, byte: int) -> tuple[Optional[DecodedFrame], bool, int]:
        """Feeds one byte. Returns (frame_or_None, crc_error, bad_seq)."""
        if self._state == self.WAIT_AA:
            if byte == PREAMBLE_0:
                self._state = self.WAIT_55
            return None, False, 0

        if self._state == self.WAIT_55:
            if byte == PREAMBLE_1:
                self._buf.clear()
                self._state = self.READ_HDR
            elif byte != PREAMBLE_0:
                self._state = self.WAIT_AA
            return None, False, 0

        if self._state == self.READ_HDR:
            self._buf.append(byte)
            if len(self._buf) == 4:
                self._expected_len = struct.unpack_from("<H", self._buf, 2)[0]
                if self._expected_len > MAX_PAYLOAD:
                    self.reset()
                    if byte == PREAMBLE_0:
                        self._state = self.WAIT_55
                    return None, False, 0
                self._state = self.READ_CRC_LO if self._expected_len == 0 else self.READ_PAYLOAD
            return None, False, 0

        if self._state == self.READ_PAYLOAD:
            self._buf.append(byte)
            if len(self._buf) == 4 + self._expected_len:
                self._state = self.READ_CRC_LO
            return None, False, 0

        if self._state == self.READ_CRC_LO:
            self._crc_lo = byte
            self._state = self.READ_CRC_HI
            return None, False, 0

        if self._state == self.READ_CRC_HI:
            rx_crc = self._crc_lo | (byte << 8)
            calc_crc = crc16_ccitt_false(bytes(self._buf))
            if rx_crc == calc_crc:
                frame = DecodedFrame(
                    msg_type=self._buf[0],
                    seq=self._buf[1],
                    payload=bytes(self._buf[4:]),
                )
                self.reset()
                return frame, False, 0
            bad_seq = self._buf[1]
            self.reset()
            if byte == PREAMBLE_0:
                self._state = self.WAIT_55
            return None, True, bad_seq

        self.reset()
        return None, False, 0


def parse_touch_event(payload: bytes) -> Optional[tuple[int, int, int]]:
    if len(payload) != 5:
        return None
    return struct.unpack("<BHH", payload)


def parse_ack(payload: bytes) -> Optional[tuple[int, int]]:
    if len(payload) != 2:
        return None
    return struct.unpack("<BB", payload)


def open_serial_dtr_safe(port: str, baud: int):
    """Opens USB-UART with DTR and RTS forced low so ESP32 does not reset."""
    try:
        import serial  # type: ignore
    except ImportError as exc:
        raise SystemExit("Install pyserial first: python3 -m pip install pyserial") from exc

    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.timeout = 0.05
    ser.write_timeout = 1.0
    ser.dsrdtr = False
    ser.rtscts = False
    ser.dtr = False
    ser.rts = False
    ser.open()
    return ser


def make_demo_frame_rgb565(w: int = SCREEN_W, h: int = SCREEN_H) -> bytes:
    """Generates a compact 320x240 RGB565 LE colour-bar test image."""
    colours = [
        0x0842,  # dark slate
        0x10B4,  # deep teal
        0x07E0,  # green
        0x001F,  # blue
        0xFBE0,  # amber
        0xF800,  # red
        0xFFFF,  # white
        0x7BEF,  # grey
    ]
    buf = bytearray(w * h * 2)
    bar_w = max(1, w // len(colours))
    for x in range(w):
        c = colours[min(len(colours) - 1, x // bar_w)]
        lo = c & 0xFF
        hi = (c >> 8) & 0xFF
        for y in range(h):
            idx = (y * w + x) * 2
            buf[idx] = lo
            buf[idx + 1] = hi
    return bytes(buf)


def read_linux_fb_rgb565(fb_path: str = "/dev/fb0") -> Optional[bytes]:
    """Reads a 320x240 RGB565 framebuffer if available and compatible."""
    path = Path(fb_path)
    if not path.exists():
        return None
    expected = SCREEN_W * SCREEN_H * 2
    try:
        data = path.read_bytes()
    except OSError:
        return None
    if len(data) < expected:
        return None
    return data[:expected]


def run_daemon(
    port: str,
    baud: int,
    mode: int,
    fb_path: str,
    demo: bool,
    fps: float,
    on_touch: Optional[Callable[[int, int, int], None]] = None,
) -> int:
    ser = open_serial_dtr_safe(port, baud)
    parser = FrameParser()
    seq = 0
    start_ns = time.monotonic_ns()
    last_hb = 0.0
    last_frame = 0.0
    prev_bands: list[bytes] = []
    frame_interval = 1.0 / max(0.5, fps)

    def next_seq() -> int:
        nonlocal seq
        val = seq
        seq = (seq + 1) & 0xFF
        return val

    def send_mode() -> None:
        ser.write(encode_mode_set(next_seq(), mode, 0))

    send_mode()
    print(f"CPZ-CYD v1 daemon connected on {port} @ {baud} bps (mode={'MIRROR' if mode == MODE_MIRROR else 'KEYBOARD'})", flush=True)

    try:
        while True:
            now = time.monotonic()

            # Read inbound CYD frames (TOUCH_EVENT, HEARTBEAT, ACK_NACK)
            waiting = ser.in_waiting
            if waiting:
                for b in ser.read(waiting):
                    frame, crc_err, bad_seq = parser.feed(b)
                    if crc_err:
                        print(f"RX CRC error seq={bad_seq}", flush=True)
                    elif frame is not None:
                        if frame.msg_type == MSG_TOUCH_EVENT:
                            parsed = parse_touch_event(frame.payload)
                            if parsed is not None:
                                state, tx, ty = parsed
                                if on_touch:
                                    on_touch(state, tx, ty)
                                else:
                                    print(f"TOUCH state={state} x={tx} y={ty}", flush=True)
                        elif frame.msg_type == MSG_ACK_NACK:
                            ack = parse_ack(frame.payload)
                            if ack is not None and ack[1] != ACK_OK:
                                print(f"CYD ACK status={ack[1]} ack_seq={ack[0]}", flush=True)

            # Periodic heartbeat
            if now - last_hb >= 1.0:
                uptime_ms = (time.monotonic_ns() - start_ns) // 1_000_000
                ser.write(encode_heartbeat(next_seq(), uptime_ms, mode))
                last_hb = now

            # Frame streaming in mirror mode (dirty-band diff only)
            if mode == MODE_MIRROR and (now - last_frame) >= frame_interval:
                raw = make_demo_frame_rgb565() if demo else read_linux_fb_rgb565(fb_path)
                if raw is not None:
                    bands = split_rect_bands(0, 0, SCREEN_W, SCREEN_H, raw)
                    if len(prev_bands) != len(bands):
                        prev_bands = [b""] * len(bands)
                    for idx, (bx, by, bw, bh, bpix) in enumerate(bands):
                        if bpix != prev_bands[idx]:
                            ser.write(encode_rect_best(next_seq(), bx, by, bw, bh, bpix))
                            prev_bands[idx] = bpix
                last_frame = now

            time.sleep(0.005)
    except KeyboardInterrupt:
        print("Stopping CPZ-CYD daemon.", flush=True)
        return 0
    finally:
        ser.close()


def main() -> int:
    ap = argparse.ArgumentParser(description="CPZ-CYD v1 USB-UART companion daemon for Cardputer Zero (CM0)")
    ap.add_argument("--port", required=True, help="Serial device path (prefer /dev/serial/by-id/... on Linux)")
    ap.add_argument("--baud", type=int, default=921600, choices=(115200, 921600, 2000000))
    ap.add_argument("--mode", choices=("mirror", "keyboard"), default="mirror")
    ap.add_argument("--fb", default="/dev/fb0", help="RGB565 320x240 framebuffer path on Linux")
    ap.add_argument("--demo", action="store_true", help="Send a synthetic colour-bar test image")
    ap.add_argument("--fps", type=float, default=10.0, help="Target mirror refresh ceiling")
    args = ap.parse_args()
    mode = MODE_MIRROR if args.mode == "mirror" else MODE_KEYBOARD
    return run_daemon(args.port, args.baud, mode, args.fb, args.demo, args.fps)


if __name__ == "__main__":
    raise SystemExit(main())
