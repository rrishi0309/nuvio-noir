#!/bin/bash
# tests/settings/run.sh : the settings screen's logic (src/screens/settings.c as it is) over an in-memory store: what
# counts as changed, Reset this section, and the arrows. Built twice: the preview's rows and the webOS package's.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip; gl_es= ;;
  *) strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
CJ="$ROOT/third_party/cjson"
"${CC:-cc}" -std=c11 -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -Wno-deprecated-declarations -c "$CJ/cJSON.c" \
  -o "$OUT/settings_cjson.o"
for target in preview webos; do
  extra=()
  [ $target = webos ] && extra=(-DSB_WEBOS=1 -DSB_STARFISH=1)
  "${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -DSB_APP_ID='"test"' -DVERSION='"0"' $gl_es ${extra[@]+"${extra[@]}"} \
    -Wall -Wextra -Werror -Wno-unused-parameter -Wno-missing-field-initializers -O1 -g -ffunction-sections \
    -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src/platform/desktop" -include target.h \
    -I"$ROOT/src" -I"$CJ" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
    "$ROOT/tests/settings/settings_test.c" "$ROOT/src/core/best.c" "$ROOT/src/core/addons.c" \
    "$ROOT/src/core/subs_lang.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/streamid.c" \
    "$ROOT/src/core/url.c" "$ROOT/src/core/reltime.c" "$OUT/settings_cjson.o" "$strip" -lm -o "$OUT/settings_${target}_test"
  "$OUT/settings_${target}_test"
done
