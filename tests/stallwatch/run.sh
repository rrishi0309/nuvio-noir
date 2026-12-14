#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
flags=(-std=c11 -D_GNU_SOURCE -O1 -g -Isrc -Ithird_party/cjson ${SB_ASAN:+-fsanitize=address,undefined})
"${CC:-cc}" "${flags[@]}" -Wall -Wextra tests/stallwatch/stallwatch_test.c -o "$OUT/stallwatch_test"
"$OUT/stallwatch_test"

# Link the actual player decision and audio ranking with an offline TV clock and track list.
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections; flags+=(-DSB_GL_ES=1) ;;
esac
flags+=(-ffunction-sections -fdata-sections)
"${CC:-cc}" "${flags[@]}" -DSB_BEST_PURE -Dbest_dts_mode=pure_dts_mode -c src/core/best.c -o "$OUT/stallwatch_best.o"
"${CC:-cc}" "${flags[@]}" -pthread -DSB_WEBOS=1 -DSB_APP_ID='"test"' -I"$(sdl2-config --prefix)/include" \
  -Isrc/platform/desktop -include target.h tests/stallwatch/player_test.c "$OUT/stallwatch_best.o" \
  src/core/soundpath.c src/core/subs_lang.c third_party/cjson/cJSON.c "$strip" -lm -o "$OUT/stallwatch_player"
"$OUT/stallwatch_player"
