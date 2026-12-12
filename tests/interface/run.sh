#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
san=()
if [ -n "${SB_ASAN:-}" ]; then san=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g ${san[@]+"${san[@]}"} -I"$ROOT/src" \
  "$ROOT/tests/interface/interface_test.c" "$ROOT/src/core/trackorder.c" "$ROOT/src/core/prefetch.c" "$ROOT/src/core/oledidle.c" -lm -o "$OUT/interface_test"
"$OUT/interface_test"

# The guide includes GL headers. Link just the reader and scroll functions.
cd "$ROOT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -O1 -g -ffunction-sections -fdata-sections ${san[@]+"${san[@]}"} \
  ${gl_es} -I"$(sdl2-config --prefix)/include" -Isrc -Isrc/platform/desktop -include target.h -Ithird_party/cjson \
  tests/interface/news_test.c third_party/cjson/cJSON.c "$dead_strip" -lm -o "$OUT/news_test"
"$OUT/news_test" "$(cat VERSION)"
