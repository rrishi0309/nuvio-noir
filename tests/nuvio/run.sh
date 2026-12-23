#!/bin/bash
# tests/nuvio/run.sh: the Nuvio merge, Home's settings and the profile swap of the store, under AddressSanitizer. Needs gcc and SDL2's headers.
set -u
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$HERE/../.."; O="${TMPDIR:-/tmp}/nuvio-test.$$"; mkdir -p "$O"
F="-std=c11 -D_GNU_SOURCE -g -O1 -w -fsanitize=address,undefined -I$ROOT/src -I$ROOT/third_party/cjson"
gcc $F "$HERE/merge_test.c" "$ROOT/src/core/nuvio_merge.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$O/merge" || exit 1
gcc $F "$HERE/home_test.c" "$ROOT/src/core/nuvio_home.c" "$ROOT/third_party/cjson/cJSON.c" -lm -o "$O/home" || exit 1
sdl_include="$(sdl2-config --prefix)/include"
gcc $F $(sdl2-config --cflags) -I"$sdl_include" "$HERE/store_test.c" "$ROOT/src/core/store.c" "$ROOT/third_party/cjson/cJSON.c" -lm -lpthread -o "$O/store" || exit 1
case "$(uname -s)" in
  Darwin) STRIP=-Wl,-dead_strip; UI_FLAGS= ;;
  *) STRIP=-Wl,--gc-sections
     # ASan global registration would retain the unused OpenGL screen on ELF.
     UI_FLAGS="-DSB_GL_ES=1 --param=asan-globals=0" ;;
esac
gcc $F $UI_FLAGS -ffunction-sections -fdata-sections "$HERE/library_test.c" \
  "$ROOT/src/core/reltime.c" "$ROOT/src/core/nuvio_merge.c" "$ROOT/third_party/cjson/cJSON.c" \
  $STRIP -lm -o "$O/library" || exit 1
gcc $F $UI_FLAGS -ffunction-sections -fdata-sections $(sdl2-config --cflags) -I"$sdl_include" "$HERE/activity_test.c" \
  "$ROOT/src/core/catalog.c" "$ROOT/src/core/nuvio_merge.c" "$ROOT/src/core/reltime.c" \
  "$ROOT/src/core/upnext.c" "$ROOT/third_party/cjson/cJSON.c" $STRIP -lz -lm -o "$O/activity" || exit 1
python3 "$ROOT/tools/sbkeys.py" /dev/null "$O/sbkeys.h" || exit 1
for webos in 0 1; do
  gcc $F -DSB_WEBOS=$webos -ffunction-sections -fdata-sections -I"$O" $(sdl2-config --cflags) -I"$sdl_include" "$HERE/session_test.c" \
    "$ROOT/src/core/nuvio.c" "$ROOT/src/core/nuvio_merge.c" "$ROOT/src/core/store.c" \
    "$ROOT/src/core/movieguests.c" "$ROOT/src/core/prof.c" "$ROOT/src/core/stprof.c" "$ROOT/src/core/tonight.c" "$ROOT/third_party/cjson/cJSON.c" \
    $STRIP -lm -lpthread -o "$O/session$webos" || exit 1
done
# leak checking exists on Linux only (macOS AddressSanitizer aborts when asked for it)
LEAKS=0; [ "$(uname -s)" = Linux ] && LEAKS=1
rc=0
echo "== merge"; ASAN_OPTIONS=detect_leaks=$LEAKS "$O/merge" || rc=1
echo "== library"; TZ=UTC ASAN_OPTIONS=detect_leaks=$LEAKS "$O/library" || rc=1
echo "== activity"; ASAN_OPTIONS=detect_leaks=$LEAKS "$O/activity" || rc=1
echo "== home"; ASAN_OPTIONS=detect_leaks=$LEAKS "$O/home" || rc=1
echo "== store"; mkdir -p "$O/data"; ASAN_OPTIONS=detect_leaks=0 "$O/store" "$O/data" || rc=1
echo "== session"; mkdir -p "$O/account" "$O/webos" "$O/restart"
ASAN_OPTIONS=detect_leaks=0 "$O/session0" "$O/account" || rc=1
ASAN_OPTIONS=detect_leaks=0 "$O/session1" "$O/webos" || rc=1
ASAN_OPTIONS=detect_leaks=0 "$O/session0" "$O/restart" save &&
  ASAN_OPTIONS=detect_leaks=0 "$O/session0" "$O/restart" restart || rc=1
rm -rf "$O"; [ $rc = 0 ] && echo "ALL PASSED" || echo "FAILED"; exit $rc
