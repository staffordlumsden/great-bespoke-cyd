#!/bin/bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
out="$root/artifacts/native"
mkdir -p "$out"
cxx=(clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer -I"$root/firmware/main" -I"$root/../launcher/firmware/main")
"${cxx[@]}" "$root/tests/test_protocol.cpp" "$root/firmware/main/cpz_protocol.cpp" -o "$out/test_protocol"
"$out/test_protocol"
"${cxx[@]}" "$root/tests/test_ui.cpp" "$root/firmware/main/ui.cpp" "$root/firmware/main/cpz_protocol.cpp" -o "$out/test_ui"
"$out/test_ui"
printf '%s\n' 'PASS: CPZDisplay protocol CRC/framing/RLE and 320x240 UI bounds/themes'
PYTHONPATH="$root/companion" python3 "$root/companion/test_daemon.py"
