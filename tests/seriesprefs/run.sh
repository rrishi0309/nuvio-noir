#!/bin/bash
# Exercise the player's track choices and the real store in two separate processes.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT
flags=(-std=c11 -D_GNU_SOURCE -O1 -g -Isrc -Ithird_party/cjson -ffunction-sections -fdata-sections
       ${SB_ASAN:+-fsanitize=address,undefined})
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections; flags+=(-DSB_GL_ES=1) ;;
esac
"${CC:-cc}" "${flags[@]}" -DSB_BEST_PURE -c src/core/best.c -o "$OUT/seriesprefs_best.o"
"${CC:-cc}" "${flags[@]}" -pthread -DSB_WEBOS=1 -DSB_APP_ID='"test"' -I"$(sdl2-config --prefix)/include" \
  -Isrc/platform/desktop -include target.h tests/seriesprefs/player_test.c "$OUT/seriesprefs_best.o" \
  src/core/seriesprefs.c src/core/store.c src/core/trackorder.c src/core/subs_lang.c src/core/soundpath.c \
  third_party/cjson/cJSON.c "$strip" -lm -o "$OUT/seriesprefs_test"
"$OUT/seriesprefs_test" "$state" seed
"$OUT/seriesprefs_test" "$state" check
