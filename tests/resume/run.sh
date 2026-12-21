#!/bin/bash
# tests/resume/run.sh : Play's words, OK, the player's start, Continue Watching and My List against one library; SB_ASAN=1 for a
# sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}/resume"; mkdir -p "$OUT"
cd "$ROOT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip; gl= ;;
  *) strip=-Wl,--gc-sections; gl=-DSB_GL_ES=1 ;;
esac
flags=(-std=c11 -D_GNU_SOURCE -O1 -g -w -pthread -ffunction-sections -fdata-sections -DSB_APP_ID='"test"' ${gl:+"$gl"}
  ${SB_ASAN:+-fsanitize=address,undefined -fno-sanitize-recover=undefined} -Isrc -Ithird_party/cjson -Itests/resume
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc/platform/desktop -include target.h)
pids=()
for f in tests/resume/resume_test.c tests/resume/player_side.c tests/resume/page_side.c tests/resume/menu_side.c tests/resume/list_side.c tests/resume/stubs.c \
  src/core/upnext.c src/core/reltime.c src/core/nuvio_merge.c third_party/cjson/cJSON.c; do
  "${CC:-cc}" "${flags[@]}" -c "$f" -o "$OUT/$(basename "$f" .c).o" & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
"${CC:-cc}" ${SB_ASAN:+-fsanitize=address,undefined} -pthread "$OUT"/{resume_test,player_side,page_side,menu_side,list_side,stubs,upnext,reltime,nuvio_merge,cJSON}.o \
  "$strip" -lz -lm -o "$OUT/resume_test"
"$OUT/resume_test"

# the line of facts under a title's name, on its own
"${CC:-cc}" "${flags[@]}" tests/resume/facts_test.c "$strip" -lm -o "$OUT/facts_test"
"$OUT/facts_test"
