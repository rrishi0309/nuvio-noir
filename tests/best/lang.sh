#!/bin/bash
# tests/best/lang.sh : builds and runs the audio-language order test (tests/best/lang_test.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/best/lang_test.c" "$ROOT/src/core/best.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/lang_test"
"$OUT/lang_test"
