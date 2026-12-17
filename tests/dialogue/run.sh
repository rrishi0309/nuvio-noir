#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
flags=(-std=c11 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-missing-field-initializers -ffunction-sections -fdata-sections
       ${SB_ASAN:+-g -fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson"
       $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" ${EXTRA_CFLAGS:-})
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
"${CC:-cc}" "${flags[@]}" "$ROOT/tests/dialogue/dialogue_test.c" "$ROOT/tests/subs/load_stubs.c" \
  "$ROOT"/src/core/{dialogue,subsync,subs,subs_charset,subs_lang}.c "$ROOT/third_party/cjson/cJSON.c" \
  "$strip" -lz -lm -lpthread -o "$OUT/dialogue_test"
"$OUT/dialogue_test"
"${CC:-cc}" "${flags[@]}" "$ROOT/tests/dialogue/reader_test.c" "$strip" -lz -lm -lpthread -o "$OUT/dialogue_reader_test"
"$OUT/dialogue_reader_test"
