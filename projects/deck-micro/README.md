# Deck Micro (`deck-micro`)

Wired USB-Serial macro and shortcut deck for the original **ESP32-2432S028R** Cheap Yellow Display (CYD), running as an SD-installable **Great Bespoke CYD** OTA application.

- **Current version:** `0.1.0`
- **Disposition:** Candidate — native tests, pinned ESP-IDF build, and SD packaging verified; physical hardware acceptance pending.
- **Resident launcher:** Console (`0x10000`) is preserved. Install `DeckMicro-0.1.0` through Console's **Load from SD Card** screen; never flash it to `0x10000`.

## Protocol

- USB-Serial UART at `115200` baud default (`8N1`), newline-delimited UTF-8 JSON (`\n`), max line length `1024` bytes.
- Inbound (`Host → CYD`): `hello`, `ack`, `state`, `ping`, `pong`.
- Outbound (`CYD → Host`): `hello_ack`, `tap`, `ping`, `pong`.
- Security boundary: the CYD sends only opaque allow-listed `action_id` identifiers — never raw shell commands, keystroke strings, or file paths.
- Transport-agnostic framing (`deck_protocol.c/.h`) keeps UART isolated in `deck_transport_uart.c/.h` for a future Wi-Fi WebSocket adapter.

## SD card layout

Copy `sd-example/deck/` to `/deck/` on your FAT32 microSD card and customise profiles locally:

- `/deck/settings.json` — default baud (`115200` or `460800`), `fallback_profile`, `backlight`, `idle_dim_s`.
- `/deck/profiles/<host_id>.json` — button pages (`3×2` default or `4×2` grid, up to 4 pages).

If `/deck/` is absent, `deck-micro` boots offline cleanly with a built-in fallback `default` profile.

## Controls

- **Header (`0..29`):** UART link dot (green linked / amber waiting), host badge, page indicator (`1/N`), clock, and **CON** (safely unmounts SD and returns to Console).
- **Grid (`34..205`):** `3×2` (~`100×82 px`) or `4×2` resistive touch tiles with dirty-rect press/ack flashes (`...` amber, `OK` green, `ERR` red) and stateful `ON`/`OFF` indicators.
- **Footer (`210..239`, hit box expanded to `206..239`):** **PREV**, **HOST** (cycles loaded profiles), **THEME** (dark / mint-blue light persisted in NVS `deck_ui`), and **NEXT**.

## Build, test, and package

```sh
bash projects/deck-micro/tests/run-native.sh
bash projects/deck-micro/firmware/tools/build.sh build
python3 projects/launcher/tools/package_sd_app.py \
  --image projects/deck-micro/firmware/build/DeckMicro.bin \
  --output projects/deck-micro/artifacts/sd-library
```

## Companion daemon

See [`companion/README.md`](companion/README.md). Stop the companion daemon before flashing, reading UART captures, or running serial diagnostics.
