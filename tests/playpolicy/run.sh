#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; lib_suffix=.dylib ;;
  *) dead_strip=-Wl,--gc-sections; lib_suffix=.so ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_DL_SUFFIX=\""$lib_suffix"\" -ffunction-sections -fdata-sections -O1 -g \
  -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wno-deprecated-declarations \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/playpolicy/playpolicy_test.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/streamid.c" \
  "$ROOT/src/core/p2p.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/addons.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" \
  -lm -ldl -pthread -o "$OUT/playpolicy_test"
"$OUT/playpolicy_test"
