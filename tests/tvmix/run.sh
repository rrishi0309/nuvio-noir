#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"

flags=(-std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g -Isrc -Ithird_party/cjson
  ${SB_ASAN:+-fsanitize=address,undefined})
core=(src/core/tvmix.c src/core/upnext.c src/core/reltime.c third_party/cjson/cJSON.c)
"${CC:-cc}" "${flags[@]}" tests/tvmix/queue_test.c "${core[@]}" -lm -lz -o "$OUT/tvmix_queue"
"$OUT/tvmix_queue"

case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections; flags+=(-DSB_GL_ES=1) ;;
esac
"${CC:-cc}" "${flags[@]}" -ffunction-sections -fdata-sections -Wno-unused-function -Wno-missing-field-initializers \
  -I"$(sdl2-config --prefix)/include" -Isrc/platform/desktop -include target.h -DSB_APP_ID='"test"' \
  tests/tvmix/player_test.c "${core[@]}" "$strip" -lm -lz -o "$OUT/tvmix_player"
"$OUT/tvmix_player"

"${CC:-cc}" "${flags[@]}" -I"$(sdl2-config --prefix)/include" tests/tvmix/editor_test.c src/core/hit.c "${core[@]}" -lm -lz -o "$OUT/tvmix_editor"
"$OUT/tvmix_editor"
