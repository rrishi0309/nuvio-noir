#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra ${SB_ASAN:+-g -fsanitize=address,undefined} -Isrc -Ithird_party/cjson \
  tests/dts/sound_test.c src/core/soundpath.c third_party/cjson/cJSON.c -o "$T/sound"
"$T/sound"
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
cc -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 $gl_es -ffunction-sections -fdata-sections -pthread \
  ${SB_ASAN:+-g -fsanitize=address,undefined} $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
  tests/dts/sound_route_test.c src/core/soundpath.c src/core/fmtfacts.c src/core/subs_lang.c \
  third_party/cjson/cJSON.c "$dead_strip" -lm -o "$T/sound_route"
"$T/sound_route"
cc -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 -ffunction-sections -fdata-sections -pthread \
  ${SB_ASAN:+-g -fsanitize=address,undefined} $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
  tests/dts/audio_decl_test.c src/core/soundpath.c third_party/cjson/cJSON.c "$dead_strip" -lm -o "$T/audio_decl"
"$T/audio_decl"
cc -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 $gl_es -ffunction-sections -fdata-sections \
  ${SB_ASAN:+-g -fsanitize=address,undefined} $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
  tests/dts/preview_test.c "$dead_strip" -lm -o "$T/preview"
"$T/preview"
