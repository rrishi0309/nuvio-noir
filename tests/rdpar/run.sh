#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-$PWD/build}"
mkdir -p "$OUT"
read -r -a sdl_flags <<<"$(sdl2-config --cflags)"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -D_DARWIN_C_SOURCE -Wall -Wextra -g -O1 \
  ${SB_ASAN:+-fsanitize=address,undefined} -Isrc -include src/platform/desktop/target.h \
  "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" tests/rdpar/rdpar_test.c \
  -pthread -lm -ldl -o "$OUT/rdpar_test"
(cd "$OUT" && ./rdpar_test)
