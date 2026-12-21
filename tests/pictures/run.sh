#!/bin/bash
# tests/pictures/run.sh: the picture loader against a network that comes and goes.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
gl_es=
[ "$(uname -s)" = Darwin ] || gl_es=-DSB_GL_ES=1
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -O1 -g -w ${SB_ASAN:+-fsanitize=address,undefined} -DSB_APP_ID='"test"' $gl_es \
  -Dclock_gettime=pictures_test_clock -I"$(sdl2-config --prefix)/include" $(sdl2-config --cflags) -Isrc \
  -Isrc/platform/desktop -include target.h -Ithird_party/cjson -Ithird_party/stb -Ithird_party/webp \
  tests/pictures/pictures_test.c src/ui/img.c -lm -lpthread -o "$OUT/pictures_test"
"$OUT/pictures_test" 2>"$OUT/pictures_test.log" || { tail -20 "$OUT/pictures_test.log" >&2; exit 1; }
