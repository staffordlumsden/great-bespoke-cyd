# CPZ Display (`CPZDisplay`)

SD-installable external display and touch-input firmware for the **Great Bespoke CYD** (`ESP32-2432S028R`, original ESP32-D0WD-V3) paired with an **M5Stack Cardputer Zero** over USB-UART (`CPZ-CYD v1`).

Current version: `0.1.0`.

## Features

- **SD-installable app:** Built against Great Bespoke CYD `cyd_hal`, `cyd_clock`, `partitions.csv`, and `PixelFonts` — installs into an inactive app slot from Console's **Load from SD Card** (`/firmware`) without touching the resident Console or NVS.
- **Zero `UART0` debug logs:** Runtime `ESP_LOG*` is disabled so `UART_NUM_0` stays clean for binary `CPZ-CYD v1` frames (`0xAA 0x55`, CRC-16/CCITT-FALSE).
- **Streaming `DISP_RECT_RAW` & `DISP_RECT_RLE`:** Decodes dirty rectangles of any size up to `320×240` using a 5 KB DMA strip buffer and a 3-slot 16 KB frame pool with `ACK_NACK` (`OK` / `BUSY` / `CRC_ERR`) backpressure.
- **Selectable baud rate:** Defaults to `921600` bps; tap **BAUD** on the standby screen to cycle `921600` / `2000000` / `115200` (persisted in NVS namespace `cpz_disp`).
- **Touch back-channel & safe exit:** Short taps/drags emit `TOUCH_EVENT` (`0..319`, `0..239`). Holding stationary anywhere on screen for `2.5s` during mirror mode exits cleanly back to the standby control menu (**Return to Console**, **BAUD**, **THEME**, **MIRROR**).

## Build and package

```sh
bash projects/cpz-display/tests/run-native.sh
bash projects/cpz-display/firmware/tools/build.sh build
python3 projects/launcher/tools/package_sd_app.py \
  --image projects/cpz-display/firmware/build/CPZDisplay.bin \
  --output projects/cpz-display/artifacts/sd-library
```

Copy `CPZDisplay-0.1.0.bin` and `CPZDisplay-0.1.0.json` to `/firmware/` on the CYD microSD card (or upload via `CYDFileServer`), then select **Load from SD Card → CPZDisplay-0.1.0 → Install + run** in Console.
