#!/bin/bash
# Scene positions across a restart, changes to the active profile and limits.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
state=$(mktemp -d)
trap 'rm -rf "$state"' EXIT
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -O1 -g -Isrc -Ithird_party/cjson -pthread -I"$(sdl2-config --prefix)/include" \
  ${SB_ASAN:+-fsanitize=address,undefined} tests/playtools/playtools_test.c src/core/playtools.c src/core/store.c \
  third_party/cjson/cJSON.c -lm -o "$OUT/playtools_test"
"$OUT/playtools_test" "$state" seed
"$OUT/playtools_test" "$state" check
