#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$(sdl2-config --prefix)/include" \
  -I"$ROOT/src/platform/desktop" -include target.h \
  "$ROOT/tests/p2p/pace_test.c" "$strip" -lm -o "$OUT/p2p_pace_test"
"$OUT/p2p_pace_test"
