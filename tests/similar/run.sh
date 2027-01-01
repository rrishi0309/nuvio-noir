#!/bin/bash
# tests/similar/run.sh [--real FILE [pages]] : the "Similar" ranking used without a TMDB key
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/similar/similar_test.c" "$ROOT/src/core/similar_core.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/similar_test"
"$ROOT/build/similar_test" "$@"
