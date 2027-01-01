#!/bin/bash
# tests/bghd/run.sh: the address of a backdrop's Full HD copy.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" "$ROOT/tests/bghd/bghd_test.c" -o "$OUT/bghd_test"
"$OUT/bghd_test"
