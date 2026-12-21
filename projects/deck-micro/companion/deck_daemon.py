#!/usr/bin/env python3
"""Reference USB-Serial NDJSON companion daemon for deck-micro.

Opens the serial port with DTR and RTS disabled so connecting does not pulse
reset or trap the ESP32 in bootloader download mode.
"""

from __future__ import annotations

import argparse
import json
import logging
import platform
import sys
import time
from pathlib import Path
from typing import Any

try:
    import serial  # type: ignore
except ImportError:
    serial = None

from adapters.linux_adapter import LinuxAdapter
from adapters.macos_adapter import MacOSAdapter

PROTO_VERSION = 1
MAX_LINE_LEN = 1024
LOG = logging.getLogger("deck_daemon")


def load_config(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as fh:
        cfg = json.load(fh)
    if not isinstance(cfg, dict):
        raise ValueError("config must be a JSON object")
    cfg.setdefault("host_id", "host_default")
    cfg.setdefault("profile", cfg["host_id"])
    cfg.setdefault("baud", 115200)
    cfg.setdefault("actions", {})
    cfg.setdefault("state_tiles", [])
    return cfg


def build_adapter() -> Any:
    sys_name = platform.system().lower()
    if sys_name == "darwin":
        return MacOSAdapter()
    return LinuxAdapter()


def open_serial_safe(port: str, baud: int) -> Any:
    if serial is None:
        raise RuntimeError("pyserial is required: pip install pyserial")
    ser = serial.Serial()
    ser.port = port
    ser.baudrate = baud
    ser.bytesize = serial.EIGHTBITS
    ser.parity = serial.PARITY_NONE
    ser.stopbits = serial.STOPBITS_ONE
    ser.timeout = 0.25
    ser.dsrdtr = False
    ser.rtscts = False
    # Set DTR/RTS low before opening to prevent ESP32 auto-reset.
    ser.dtr = False
    ser.rts = False
    ser.open()
    ser.dtr = False
    ser.rts = False
    return ser


def send_json(ser: Any, payload: dict[str, Any]) -> None:
    raw = (json.dumps(payload, separators=(",", ":")) + "\n").encode("utf-8")
    if len(raw) > MAX_LINE_LEN:
        LOG.warning("dropping oversized outbound frame (%d bytes)", len(raw))
        return
    ser.write(raw)
    ser.flush()


def make_hello(cfg: dict[str, Any]) -> dict[str, Any]:
    return {
        "type": "hello",
        "proto": PROTO_VERSION,
        "host_id": str(cfg["host_id"]),
        "os": platform.system().lower(),
        "profile": str(cfg["profile"]),
        "token_ok": True,
    }


def dispatch_action(adapter: Any, cfg: dict[str, Any], action_id: str) -> tuple[bool, str]:
    actions = cfg.get("actions", {})
    spec = actions.get(action_id)
    if not isinstance(spec, dict):
        return False, "action_not_allowed"
    try:
        return adapter.execute(action_id, spec)
    except Exception as exc:
        LOG.exception("action %s failed", action_id)
        return False, str(exc)[:60]


def run_loop(port: str, cfg: dict[str, Any], adapter: Any) -> None:
    baud = int(cfg.get("baud", 115200))
    while True:
        ser = None
        try:
            LOG.info("connecting to %s at %d baud (DTR/RTS off)", port, baud)
            ser = open_serial_safe(port, baud)
            send_json(ser, make_hello(cfg))
            tiles = cfg.get("state_tiles", [])
            if isinstance(tiles, list) and tiles:
                send_json(ser, {"type": "state", "profile": cfg["profile"], "tiles": tiles[:8]})

            buf = bytearray()
            last_ping = time.monotonic()
            while True:
                chunk = ser.read(256)
                if chunk:
                    buf.extend(chunk)
                    while b"\n" in buf:
                        line, _, rest = buf.partition(b"\n")
                        buf = bytearray(rest)
                        if len(line) > MAX_LINE_LEN or not line.strip():
                            continue
                        try:
                            msg = json.loads(line.decode("utf-8", errors="ignore"))
                        except json.JSONDecodeError:
                            continue
                        if not isinstance(msg, dict):
                            continue
                        handle_message(ser, cfg, adapter, msg)

                now = time.monotonic()
                if now - last_ping >= 10.0:
                    last_ping = now
                    send_json(ser, {"type": "ping", "ts": int(time.time())})
        except KeyboardInterrupt:
            LOG.info("stopping daemon")
            break
        except Exception as exc:
            LOG.warning("serial link lost (%s); retrying in 2s", exc)
            time.sleep(2.0)
        finally:
            if ser is not None:
                try:
                    ser.close()
                except Exception:
                    pass


def handle_message(ser: Any, cfg: dict[str, Any], adapter: Any, msg: dict[str, Any]) -> None:
    mtype = msg.get("type")
    if mtype == "ping":
        send_json(ser, {"type": "pong", "ts": msg.get("ts", 0)})
    elif mtype == "hello_ack":
        LOG.info("CYD ready: profile=%s ver=%s", msg.get("active_profile"), msg.get("app_ver"))
    elif mtype == "tap":
        seq = msg.get("seq", 0)
        action_id = str(msg.get("action_id", ""))
        if action_id == "deck.refresh_state":
            tiles = cfg.get("state_tiles", [])
            send_json(ser, {"type": "state", "profile": cfg["profile"], "tiles": tiles[:8]})
            send_json(ser, {"type": "ack", "seq": seq, "ok": True, "error": ""})
            return
        ok, err = dispatch_action(adapter, cfg, action_id)
        send_json(ser, {"type": "ack", "seq": seq, "ok": ok, "error": "" if ok else err})


def main() -> int:
    parser = argparse.ArgumentParser(description="deck-micro USB-Serial companion daemon")
    parser.add_argument("--port", required=True, help="Serial device path (e.g. /dev/cu.usbserial-... or /dev/serial/by-id/...)")
    parser.add_argument("--config", type=Path, required=True, help="Path to local allow-list JSON config")
    parser.add_argument("--verbose", action="store_true")
    args = parser.parse_args()

    logging.basicConfig(
        level=logging.DEBUG if args.verbose else logging.INFO,
        format="%(asctime)s %(levelname)s %(name)s: %(message)s",
    )
    cfg = load_config(args.config)
    adapter = build_adapter()
    run_loop(args.port, cfg, adapter)
    return 0


if __name__ == "__main__":
    sys.exit(main())
