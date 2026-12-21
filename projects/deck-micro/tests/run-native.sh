#!/bin/bash
set -euo pipefail
root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
out="$root/artifacts/native"
mkdir -p "$out"
cjson_dir="$root/../usage/tests/third_party/cjson"

clang -std=c11 -Wall -Wextra -Werror -Wno-deprecated-declarations \
  -fsanitize=address,undefined -fno-omit-frame-pointer \
  -I"$cjson_dir" -c "$cjson_dir/cJSON.c" -o "$out/cJSON.o"

cc_flags=(-std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
  -I"$root/firmware/main" -I"$cjson_dir")
cxx_flags=(-std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-omit-frame-pointer
  -I"$root/firmware/main" -I"$root/../launcher/firmware/main" -I"$cjson_dir")

clang "${cc_flags[@]}" -c "$root/firmware/main/deck_protocol.c" -o "$out/deck_protocol.o"
clang "${cc_flags[@]}" -c "$root/firmware/main/deck_profiles.c" -o "$out/deck_profiles.o"

clang "${cc_flags[@]}" "$root/tests/test_protocol.c" "$out/deck_protocol.o" \
  "$out/cJSON.o" -o "$out/test_protocol"
"$out/test_protocol"

clang "${cc_flags[@]}" "$root/tests/test_profiles.c" "$out/deck_profiles.o" \
  "$out/deck_protocol.o" "$out/cJSON.o" -o "$out/test_profiles"
"$out/test_profiles"

clang++ "${cxx_flags[@]}" "$root/tests/test_ui.cpp" "$root/firmware/main/deck_ui.cpp" \
  "$out/deck_profiles.o" "$out/deck_protocol.o" \
  "$out/cJSON.o" -o "$out/test_ui"
"$out/test_ui"

printf '%s\n' 'PASS: deck-micro native protocol, profile & UI test suites'
