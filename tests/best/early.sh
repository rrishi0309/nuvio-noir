#!/bin/bash
# tests/best/early.sh : builds and runs the early-pick test (tests/best/early_test.c)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/best/early_test.c" "$ROOT/src/core/best.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$OUT/early_test"
"$OUT/early_test"
# Link the production autoplay callbacks and discard unrelated app entry points.
# player.c pulls in the GL headers: the Mac's own OpenGL there, GLES2 (as on the TV) elsewhere.
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
sdl_include="$(sdl2-config --prefix)/include"
cc -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -pthread \
  ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" -I"$sdl_include" \
  ${gl_es} "$ROOT/tests/best/early_flow_test.c" "$ROOT/src/core/fmtfacts.c" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/subs_lang.c" "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/early_flow_test"
"$OUT/early_flow_test"
cc -std=c11 -D_GNU_SOURCE -DSB_BEST_PURE -ffunction-sections -fdata-sections \
  ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -c "$ROOT/src/core/best.c" -o "$OUT/audio_test_best.o"
cc -std=c11 -D_GNU_SOURCE -ffunction-sections -fdata-sections -pthread \
  ${SB_ASAN:+-fsanitize=address} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  -DSB_APP_ID='"test"' -DSB_WEBOS=1 ${gl_es} -I"$sdl_include" -I"$ROOT/src/platform/desktop" -include target.h \
  -Dtime=player_test_time "$ROOT/src/core/stremio.c" "$ROOT/src/core/upnext.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/src/core/tvmix.c" "$ROOT/src/core/eporder.c" \
  "$ROOT/tests/best/audio_test.c" "$OUT/audio_test_best.o" "$ROOT/src/core/soundpath.c" "$ROOT/src/core/subs_lang.c" "$ROOT/src/core/fmtfacts.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lz -lm -o "$OUT/audio_test"
"$OUT/audio_test"
