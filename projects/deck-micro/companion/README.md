# deck-micro Companion Daemon

Lightweight Python 3 host daemon for the wired USB-Serial `deck-micro` CYD app.

## Key safety properties

- Opens the serial port with **DTR and RTS disabled** (`dsrdtr=False`, `rtscts=False`, explicit low state) to avoid resetting the ESP32 or trapping it in download mode.
- Never executes raw shell commands, paths, or keystrokes from the wire. Only allow-listed `action_id` keys in your local private config are dispatched.
- Keep your real config file outside Git (e.g. under ignored `artifacts/private/` with `chmod 600`).

## Quick start

```sh
python3 -m pip install pyserial
cp config.example.json ../artifacts/private/deck-config.json
chmod 600 ../artifacts/private/deck-config.json
python3 deck_daemon.py \
  --port /dev/cu.usbserial-REPLACE_ME \
  --config ../artifacts/private/deck-config.json
```

Stop the daemon before flashing, reading UART captures, or running serial diagnostics.
