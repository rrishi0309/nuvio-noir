#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-$PWD/build/063proxy}"
mkdir -p "$OUT"
flags=(-g -O1 -Wall -Wextra -std=c11 -Isrc -Isrc/platform/desktop -include target.h)
if [ -n "${SB_ASAN:-}" ]; then
  flags+=(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
fi
if [ "$(uname -s)" = Darwin ]; then
  flags+=(-D_DARWIN_C_SOURCE)
  SDL="${MACSDL:-${ORIGIN_BUILD:-$HOME/origin-build}/mac/sdl2}"
  if [ -x "$SDL/bin/sdl2-config" ]; then
    flags+=(-I"$SDL/include")
    libs=( $("$SDL/bin/sdl2-config" --static-libs) )
  else
    flags+=($(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include")
    libs=( $(sdl2-config --libs) )
  fi
else
  flags+=(-D_GNU_SOURCE $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include")
  libs=( $(sdl2-config --libs) -ldl -lm -pthread )
fi
"${CC:-cc}" "${flags[@]}" tests/keepalive/proxy_fixture.c "${libs[@]}" -o "$OUT/keepalive_fixture"
"${CC:-cc}" "${flags[@]}" tests/dts/proxy_stop_test.c "${libs[@]}" -o "$OUT/proxy_stop_test"
"$OUT/proxy_stop_test"
python3 tests/keepalive/keepalive_test.py "$OUT/keepalive_fixture"
