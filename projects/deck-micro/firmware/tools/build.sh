#!/bin/bash
set -euo pipefail
firmware="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
project="$(cd -- "$firmware/../../.." && pwd)"
export IDF_PATH="$project/.tools/esp-idf"
export IDF_TOOLS_PATH="$project/.tools/espressif"
export PATH="$IDF_TOOLS_PATH/python_env/idf5.5_py3.13_env/bin:$PATH"
for arg in "$@"; do
  if [[ "$arg" == flash || "$arg" == app-flash ]]; then
    printf '%s\n' 'Install Deck Micro through CYD Console from SD; factory slot 0x10000 is reserved.' >&2
    exit 1
  fi
done
expected_idf="b774170ff46c393eeb5e495ea37936038d3f4f4f"
if [[ "$(git -C "$IDF_PATH" rev-parse HEAD)" != "$expected_idf" ]]; then
  printf '%s\n' 'ESP-IDF commit differs from the project pin; build stopped.' >&2
  exit 1
fi
source "$IDF_PATH/export.sh"
cd "$firmware"
exec idf.py "$@"
