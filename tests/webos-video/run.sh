#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-$PWD/build}"
mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 -Wall -Wextra -g -O1 ${SB_ASAN:+-fsanitize=address,undefined} \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
  tests/webos-video/video_test.c src/core/soundpath.c third_party/cjson/cJSON.c -pthread -ldl -lm -o "$OUT/webos_video_test"
# The concurrent callback fixture emits 500 simulated errors. Keep its trace
# available on failure without burying the earlier suites in CI's log tail.
"$OUT/webos_video_test" 2>"$OUT/webos_video_test.log" || { cat "$OUT/webos_video_test.log" >&2; exit 1; }
