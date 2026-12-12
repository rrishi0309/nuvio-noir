#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip ;;
  *) dead_strip=-Wl,--gc-sections ;;
esac
"${CC:-cc}" -std=c11 -O1 -g ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} \
  -Wno-deprecated-declarations -c "$ROOT/third_party/cjson/cJSON.c" -o "$OUT/catalog_cjson.o"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/catalog_test.c" "$ROOT/src/core/catalog.c" "$ROOT/src/core/stremio.c" \
  "$ROOT/src/core/addons.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/catalog_test"
"$OUT/catalog_test"
