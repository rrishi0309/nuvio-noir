#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
"${CC:-cc}" -std=c11 -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -Wno-deprecated-declarations -c "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/streams_cjson.o"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -DSB_APP_ID='"test"' ${gl_es} -g -O1 \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -ffunction-sections -fdata-sections \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/streams/streams_test.c" "$ROOT/src/core/addons.c" "$ROOT/src/core/subs_lang.c" "$ROOT/src/core/prefetch.c" \
  "$ROOT/src/core/best.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/streamid.c" \
  "$ROOT/src/core/url.c" "$OUT/streams_cjson.o" "$dead_strip" -lm -o "$OUT/streams_test"
"$OUT/streams_test"
