#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" "$ROOT/tests/webos-ime/input_test.c" -o "$OUT/webos_ime_test"
"$OUT/webos_ime_test"
