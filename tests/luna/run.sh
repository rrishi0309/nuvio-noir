#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -g -O1 ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/luna/luna_test.c" -pthread -ldl -o "$OUT/luna_test"
"$OUT/luna_test"
