# CPZ Display CM0 Companion Daemon

Python 3 host daemon for **M5Stack Cardputer Zero (Raspberry Pi CM0)** and other Linux hosts speaking the binary **`CPZ-CYD v1`** protocol over USB-UART to `CPZDisplay-0.1.0` on the original ESP32-2432S028R CYD.

## Features

- Opens USB-UART with **DTR and RTS disabled** so connecting does not reset the ESP32 or enter download mode.
- Exact `0xAA 0x55` framing and **CRC-16/CCITT-FALSE** matching `firmware/main/cpz_protocol.cpp`.
- Splits frames into horizontal bands guaranteed to fit `MAX_PAYLOAD` (`16384` bytes), sending **RLE** when smaller than raw RGB565 and skipping unchanged bands.
- Sends periodic `HEARTBEAT` and initial `MODE_SET`; receives `TOUCH_EVENT` and `ACK_NACK` frames from the CYD.

## Quick start on Cardputer Zero (CM0)

```sh
python3 -m pip install pyserial
python3 cpz_cyd_daemon.py \
  --port /dev/serial/by-id/usb-REPLACE_WITH_CYD_DEVICE \
  --baud 921600 \
  --mode mirror \
  --demo
```

Replace `--demo` with `--fb /dev/fb0` when feeding a `320×240` RGB565 framebuffer directly. Stop the daemon before flashing, reading UART captures, or running serial diagnostics.

## Unit tests

```sh
python3 test_daemon.py
```

## Optional `systemd --user` service

Copy `cpz-cyd-daemon.service.example` to `~/.config/systemd/user/cpz-cyd-daemon.service`, replace the port path and checkout path, then run:

```sh
systemctl --user daemon-reload
systemctl --user enable --now cpz-cyd-daemon.service
```
