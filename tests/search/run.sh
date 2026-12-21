#!/bin/bash
# Search: how titles are ordered, which addons are asked, and the screen from keys to requests. Offline.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
build() {
  "${CC:-cc}" -std=c11 -D_GNU_SOURCE ${gl_es} -O1 -g -Wall -Wextra -Werror -Wno-unused-function \
    -Wno-unused-parameter -Wno-deprecated-declarations -Wno-missing-field-initializers -ffunction-sections -fdata-sections \
    ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
    "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" "$@" "$dead_strip" -lm
}
build "$ROOT/tests/search/rank_test.c" "$ROOT/src/core/searchrank.c" -o "$OUT/search_rank_test"
"$OUT/search_rank_test"

build "$ROOT/tests/search/defs_test.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/addons.c" "$ROOT/src/core/catalog.c" \
  "$ROOT/src/core/searchrank.c" "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/search_defs_test"
"$OUT/search_defs_test"

build "$ROOT/tests/search/flow_test.c" "$ROOT/src/core/searchrank.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/search_flow_test"
log="$(mktemp "$OUT/search_log.XXXXXX")"
trap 'rm -f "$log"' EXIT
for device in tv low; do
  "$OUT/search_flow_test" "$log" "$device" || { tail -20 "$log"; exit 1; }
  # The log goes into shared reports: nothing typed, no title and no address.
  if grep -iE 'heat|dune|alien|mars|north|south|lost|sgnal|interstel|f1|news|secret|meridian|властелин|invalid|http' "$log"; then
    echo "a query, a title or an address is in the log"
    exit 1
  fi
done
