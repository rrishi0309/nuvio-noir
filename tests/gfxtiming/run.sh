#!/bin/bash
# Recording GL. Exercise the webOS timer path on both desktop and GLES headers.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
es=1
if [ "$(uname -s)" = Darwin ]; then es=0; fi
read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
cc -std=c11 -D_GNU_SOURCE -DSB_GL_ES="$es" -DSB_GFX_TIMER_TEST=1 -DSB_WEBOS=1 \
  -I"$(sdl2-config --prefix)/include" -Wall -Wextra -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$ROOT/src" "${sdl_flags[@]}" "$ROOT/tests/gfxtiming/gfxtiming_test.c" "$ROOT/src/ui/gfxtiming.c" \
  -o "$OUT/gfxtiming_test"
env -u SB_GPU_TIMER "$OUT/gfxtiming_test"
