#!/bin/bash
# tests/profiles/run.sh : signing in, "Who's watching?" and the profile menu (the screens' own source) driven with the
# remote's keys, in both directions of writing.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip; gl_es= ;;
  *) strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
for t in chooser signin menu; do
  editor=()
  [ "$t" = signin ] && editor=("$ROOT/src/ui/tedit.c")
  "${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_APP_ID='"test"' -DVERSION='"0"' $gl_es -O1 -g -w -ffunction-sections \
    -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src/platform/desktop" -include target.h \
    -I"$ROOT/src" -I"$ROOT/third_party/cjson" $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
    "$ROOT/tests/profiles/${t}_test.c" "$ROOT/src/ui/osk.c" "$ROOT/third_party/cjson/cJSON.c" \
    ${editor[@]+"${editor[@]}"} "$strip" -lm -o "$OUT/profiles_${t}_test"
  "$OUT/profiles_${t}_test"
done
