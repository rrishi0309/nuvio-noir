#!/bin/bash
# tests/etckind/run.sh: which blocks a compressed picture is kept as.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" "$ROOT/tests/etckind/etckind_test.c" -o "$OUT/etckind_test"
"$OUT/etckind_test"
