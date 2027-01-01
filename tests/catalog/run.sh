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
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/cache_test.c" "$ROOT/src/core/stremio.c" "$ROOT/src/core/catalog.c" "$ROOT/src/core/addons.c" \
  "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/catalog_cache_test"
"$OUT/catalog_cache_test"

# The Settings picker uses GL headers, but no renderer or network is linked.
gl_es=
[ "$(uname -s)" = Darwin ] || gl_es=-DSB_GL_ES=1
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g $gl_es \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/rows_test.c" "$ROOT/src/core/catalog.c" "$ROOT/src/core/stremio.c" \
  "$ROOT/src/core/nuvio_home.c" "$ROOT/src/core/saved_collections.c" "$ROOT/src/core/addons.c" \
  "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/rows_test"
"$OUT/rows_test"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g $gl_es \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/focus_test.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/focus_test"
"$OUT/focus_test"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g $gl_es \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/cardlogo_test.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/cardlogo_test"
"$OUT/cardlogo_test"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g $gl_es \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/openinfo_test.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/openinfo_test"
"$OUT/openinfo_test"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g $gl_es \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -Wno-unused-function \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/channel_test.c" "$ROOT/src/core/catalog.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/channel_test"
"$OUT/channel_test"

"${CC:-cc}" -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -O1 -g \
  -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-omit-frame-pointer} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -I"$(sdl2-config --prefix)/include" \
  "$ROOT/tests/catalog/tvguide_test.c" "$ROOT/src/core/tvguide.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/src/core/catalog.c" "$ROOT/src/core/addons.c" "$OUT/catalog_cjson.o" "$dead_strip" -lm -o "$OUT/tvguide_test"
"$OUT/tvguide_test"
