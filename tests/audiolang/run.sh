#!/bin/bash
# Original-language lookup and addon metadata, using synthetic TMDB, addon and profile storage.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-deprecated-declarations \
  -O1 -g -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/audiolang/audiolang_test.c" "$ROOT/src/core/audiolang.c" "$ROOT/src/core/stremio.c" \
  "$ROOT/src/core/addons.c" "$ROOT/src/core/url.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" \
  "$strip" -lm -o "$OUT/audiolang_test"
"$OUT/audiolang_test"
