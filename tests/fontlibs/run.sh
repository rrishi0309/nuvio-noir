#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
CC="${CC:-cc}"
CXX="${CXX:-c++}"
BUILD_ROOT="$OUT/fontlibs-build"
TP="$ROOT/third_party"
ARCHIVES="$BUILD_ROOT/desktop${SB_ASAN:+-asan}/tp"
KEYS=/dev/null BUILD_ROOT="$BUILD_ROOT" HOSTCC="$CC" HOSTCXX="$CXX" \
  bash "$ROOT/tools/build.sh" desktop --third-party-only --clean-tp
"$CC" -std=c11 -Wall -Wextra ${SB_ASAN:+-g -fsanitize=address} \
  -I"$TP/freetype/include" -I"$TP/harfbuzz/src" -I"$TP/libass/libass" \
  -c "$ROOT/tests/fontlibs/fontlibs_test.c" -o "$BUILD_ROOT/fontlibs_test.o"
"$CXX" ${SB_ASAN:+-g -fsanitize=address} "$BUILD_ROOT/fontlibs_test.o" \
  "$ARCHIVES/libass.a" "$ARCHIVES/libtp.a" -lz -lm -ldl -pthread -o "$OUT/fontlibs_test"
"$OUT/fontlibs_test" "$ROOT/assets/fonts/NotoSansArabic.ttf"

es=1
if [ "$(uname -s)" = Darwin ]; then es=0; fi
"$CC" -std=c11 -D_GNU_SOURCE -DSB_GL_ES="$es" -Wall -Wextra -Wno-unused-function -Wno-missing-field-initializers -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -I"$(sdl2-config --prefix)/include" $(sdl2-config --cflags) -I"$ROOT/src" -I"$TP/stb" -I"$TP/freetype/include" \
  -I"$TP/harfbuzz/src" -I"$TP/config/fribidi" -I"$TP/fribidi/lib" \
  -c "$ROOT/tests/fontlibs/text_test.c" -o "$BUILD_ROOT/text_test.o"
"$CXX" ${SB_ASAN:+-g -fsanitize=address,undefined} "$BUILD_ROOT/text_test.o" "$ARCHIVES/libtp.a" -lz -lm -ldl -pthread \
  -o "$OUT/text_test"
"$OUT/text_test" "$ROOT/assets"
