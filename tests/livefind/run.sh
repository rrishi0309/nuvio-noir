#!/bin/bash
# Channel and programme search, offline: simulated addons, no network and no window.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
FLAGS=(-std=c11 -D_GNU_SOURCE -DSB_LIVEFIND_TEST -ffunction-sections -fdata-sections -O1 -g
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-deprecated-declarations
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson"
  -I"$(sdl2-config --prefix)/include")
"${CC:-cc}" "${FLAGS[@]}" "$ROOT/tests/livefind/livefind_test.c" "$ROOT/src/core/livefind.c" "$ROOT/src/core/livewords.c" \
  "$ROOT/src/core/tvguide.c" "$ROOT/src/core/reltime.c" "$ROOT/src/core/catalog.c" "$ROOT/src/core/addons.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/livefind_test"
"$OUT/livefind_test" 2>"$OUT/livefind_test.log" || { cat "$OUT/livefind_test.log" >&2; exit 1; }
"${CC:-cc}" "${FLAGS[@]}" "$ROOT/tests/livefind/f1cal_test.c" "$ROOT/src/core/f1cal.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/f1cal_test"
"$OUT/f1cal_test" 2>"$OUT/f1cal_test.log" || { cat "$OUT/f1cal_test.log" >&2; exit 1; }
"${CC:-cc}" "${FLAGS[@]}" "$ROOT/tests/livefind/livekept_test.c" "$ROOT/src/core/livekept.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/livekept_test"
"$OUT/livekept_test"
gl_es=
[ "$(uname -s)" = Darwin ] || gl_es=-DSB_GL_ES=1
"${CC:-cc}" "${FLAGS[@]}" $gl_es -Wno-unused-function "$ROOT/tests/livefind/sports_test.c" "$ROOT/src/core/livekept.c" \
  "$ROOT/src/core/livewords.c" "$ROOT/src/core/reltime.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/sports_test"
"$OUT/sports_test"
