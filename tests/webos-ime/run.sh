#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" "$ROOT/tests/webos-ime/input_test.c" -o "$OUT/webos_ime_test"
"$OUT/webos_ime_test"

read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 ${gl_es} -g -O1 \
  -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -Wno-deprecated-declarations \
  -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/webos-ime/search_test.c" "$ROOT/src/core/searchrank.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/webos_search_test"
"$OUT/webos_search_test"
