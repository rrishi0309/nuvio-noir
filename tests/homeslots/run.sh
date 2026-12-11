#!/bin/bash
# tests/homeslots/run.sh : Home's row order rule (src/core/homeslots.c) with the real store
# (the dense one-line style and store.c's long paths: quiet under gcc, as under clang)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -Wno-deprecated-declarations -Wno-misleading-indentation -Wno-unknown-warning-option -Wno-format-truncation -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/tests/profiles/stub" -I"$ROOT/src" -I"$ROOT/third_party/cjson" -include "$ROOT/src/core/net.h" \
  "$ROOT/tests/homeslots/test_homeslots.c" "$ROOT/src/core/homeslots.c" "$ROOT/src/core/store.c" "$ROOT/third_party/cjson/cJSON.c" -lz -lm -lpthread -o "$ROOT/build/homeslots_test"
"$ROOT/build/homeslots_test"
