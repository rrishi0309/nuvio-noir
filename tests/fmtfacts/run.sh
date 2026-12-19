#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
# The app also builds vendored code separately from its warning checks.
cc -std=c11 -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -Wno-deprecated-declarations -c "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/fmtfacts_cjson.o"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/fmtfacts/fmtfacts_test.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/best.c" \
  "$ROOT/src/core/soundpath.c" "$ROOT/src/core/subs_lang.c" "$ROOT/src/core/addons.c" "$ROOT/src/core/url.c" "$ROOT/src/core/streamid.c" "$OUT/fmtfacts_cjson.o" -lm -o "$OUT/fmtfacts_test"
"$OUT/fmtfacts_test"
