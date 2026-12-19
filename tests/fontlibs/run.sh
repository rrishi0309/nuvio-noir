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
