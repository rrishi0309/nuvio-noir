#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
san=()
if [ -n "${SB_ASAN:-}" ]; then san=(-fsanitize=address,undefined -fno-omit-frame-pointer); fi
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g ${san[@]+"${san[@]}"} -I"$ROOT/src" \
  "$ROOT/tests/interface/interface_test.c" "$ROOT/src/core/trackorder.c" "$ROOT/src/core/prefetch.c" "$ROOT/src/core/oledidle.c" -lm -o "$OUT/interface_test"
"$OUT/interface_test"
