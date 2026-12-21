#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
flags=(-std=c11 -D_GNU_SOURCE -O1 -g -Isrc -Ithird_party/cjson ${SB_ASAN:+-fsanitize=address,undefined})
"${CC:-cc}" "${flags[@]}" -Wall -Wextra tests/livewatch/livewatch_test.c -lm -o "$OUT/livewatch_test"
"$OUT/livewatch_test"
