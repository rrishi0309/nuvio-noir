#!/bin/bash
# tests/faces/run.sh : the title page's people: TMDB's cast list, IMDb one by one without it, and the photo sizes
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; mkdir -p "$ROOT/build"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  -I"$ROOT/third_party/cjson" "$ROOT/tests/faces/faces_test.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$ROOT/build/faces_test"
"$ROOT/build/faces_test"
