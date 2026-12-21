#!/bin/bash
# The whole player on a simulated TV (harness.h). Offline.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}/playerflow"
mkdir -p "$OUT"
cd "$ROOT"
flags=(-std=c11 -D_GNU_SOURCE -O1 -g -pthread -DSB_WEBOS=1 -DSB_APP_ID='"test"' -Isrc -Ithird_party/cjson
  -I"$(sdl2-config --prefix)/include" -Isrc/platform/desktop -include target.h
  ${SB_ASAN:+-fsanitize=address,undefined -fno-sanitize-recover=undefined})
[ "$(uname -s)" = Darwin ] || flags+=(-DSB_GL_ES=1)
real=(src/core/fmtfacts.c src/core/soundpath.c src/core/subs_lang.c src/core/playtools.c src/core/upnext.c
  src/core/reltime.c src/core/tvmix.c third_party/cjson/cJSON.c)
objs=()
for src in "${real[@]}"; do
  obj="$OUT/$(basename "$src" .c).o"
  "${CC:-cc}" "${flags[@]}" -w -c "$src" -o "$obj"
  objs+=("$obj")
done
"${CC:-cc}" "${flags[@]}" -Wall -Wno-unused-function -c tests/playerflow/player_test.c -o "$OUT/player_test.o"
python3 tests/playerflow/stubs.py "$OUT/stubs.c" "$OUT/player_test.o" "${objs[@]}"
"${CC:-cc}" -w -c "$OUT/stubs.c" -o "$OUT/stubs.o"
"${CC:-cc}" "${flags[@]}" "$OUT/player_test.o" "${objs[@]}" "$OUT/stubs.o" -lz -lm -o "$OUT/player_test"
"$OUT/player_test" 2> "$OUT/player.log" || { tail -30 "$OUT/player.log"; exit 1; }
