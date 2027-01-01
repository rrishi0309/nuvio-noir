#!/bin/bash
# tests/gfxnest/run.sh : offscreen targets begun inside others give back the one they were begun in, and the screen whole
# (src/ui/gfx.c as it is, over a recording GL; uses SDL2 and the platform GL headers); SB_ASAN=1 for a
# sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
es=1
if [ "$(uname -s)" = Darwin ]; then es=0; fi
cc -std=c11 -D_GNU_SOURCE -DSB_GL_ES="$es" -DSB_TEX_COMPRESS=1 -I"$(sdl2-config --prefix)/include" -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  $(sdl2-config --cflags) "$ROOT/tests/gfxnest/gfxnest_test.c" "$ROOT/src/ui/gfx.c" -lm -lpthread -o "$OUT/gfxnest_test"
env -u SB_CLIENTVTX "$OUT/gfxnest_test"
SB_CLIENTVTX=1 "$OUT/gfxnest_test"
