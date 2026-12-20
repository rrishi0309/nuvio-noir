#!/bin/bash
# Episode ordering, profile persistence and TMDB fallback. No external requests.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
state="$(mktemp -d "$OUT/eporder-state.XXXXXX")"
trap 'rm -rf "$state"' EXIT
cd "$ROOT"
set --
if [ -n "${SAN:-}" ]; then
  set -- "-fsanitize=$SAN"
elif [ -n "${SB_ASAN:-}" ]; then
  set -- "-fsanitize=address,undefined"
fi
# The macOS SDL compatibility library can open a modal error in its loader
# before main under ASan. Match tests/stprof for the SDL-linked store test.
store_san=${1:-}
if [[ $(uname -s) == Darwin && -n "${SB_ASAN:-}" && -z "${SAN:-}" ]]; then
  store_san=-fsanitize=undefined
fi
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${store_san:+"$store_san"} -pthread -Isrc -Ithird_party/cjson \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  tests/eporder/eporder_test.c src/core/eporder.c src/core/reltime.c \
  src/core/stprof.c src/core/store.c third_party/cjson/cJSON.c \
  $(sdl2-config --libs) -lm -o "$OUT/eporder_test"
"$OUT/eporder_test" "$state" seed
"$OUT/eporder_test" "$state" check

mkdir -p "$OUT/eporder-keys"
python3 tools/sbkeys.py /dev/null "$OUT/eporder-keys/sbkeys.h"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip; gl= ;;
  *) strip=-Wl,--gc-sections; gl=-DSB_GL_ES=1 ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  "$@" -pthread -ffunction-sections -fdata-sections \
  -Isrc -Ithird_party/cjson -Ithird_party/crypto -I"$OUT/eporder-keys" \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  tests/eporder/tmdb_test.c src/core/tmdb.c third_party/cjson/cJSON.c \
  "$strip" -lm -o "$OUT/eporder_tmdb_test"
"$OUT/eporder_tmdb_test" "$state"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
  -Wno-missing-field-initializers -O1 -g "$@" -ffunction-sections -fdata-sections ${gl:+"$gl"} \
  -Isrc -Ithird_party/cjson tests/eporder/detail_test.c third_party/cjson/cJSON.c \
  "$strip" -lm -o "$OUT/eporder_detail_test"
"$OUT/eporder_detail_test"
