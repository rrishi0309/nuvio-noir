#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
if [ -n "${EXTRA_CFLAGS:-}" ]; then
  read -r -a extra <<< "$EXTRA_CFLAGS"
  sdl_flags+=("${extra[@]}")
fi
"${CC:-cc}" -std=c11 -D_DEFAULT_SOURCE -DSB_WEBOS=1 -DSB_GL_H -DGLuint=unsigned -Wall -Wextra \
  -Wno-missing-field-initializers ${SB_ASAN:+-g -fsanitize=address,undefined -fno-sanitize-recover=all} \
  -I"$ROOT/src" "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/pgs/pgs_test.c" "$ROOT/src/core/pgs.c" "$ROOT/src/ui/pgssubs.c" \
  -lz -lm -lpthread -o "$OUT/pgs_test"
"$OUT/pgs_test"
