#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
# The app also builds vendored code separately from its warning checks.
cc -std=c11 -O1 -g ${SB_ASAN:+-fsanitize=address} -Wno-deprecated-declarations -c "$ROOT/third_party/cjson/cJSON.c" -o "$ROOT/build/fmtfacts_cjson.o"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Werror -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/fmtfacts/fmtfacts_test.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/best.c" \
  "$ROOT/src/core/soundpath.c" "$ROOT/build/fmtfacts_cjson.o" -lm -o "$ROOT/build/fmtfacts_test"
"$ROOT/build/fmtfacts_test"
