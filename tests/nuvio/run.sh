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
  Darwin) STRIP=-Wl,-dead_strip ;;
  *) STRIP=-Wl,--gc-sections ;;
esac
python3 "$ROOT/tools/sbkeys.py" /dev/null "$O/sbkeys.h" || exit 1
gcc $F -ffunction-sections -fdata-sections -I"$O" $(sdl2-config --cflags) -I"$sdl_include" "$HERE/session_test.c" \
  "$ROOT/src/core/nuvio.c" "$ROOT/src/core/nuvio_merge.c" "$ROOT/src/core/store.c" "$ROOT/third_party/cjson/cJSON.c" \
  $STRIP -lm -lpthread -o "$O/session" || exit 1
# leak checking exists on Linux only (macOS AddressSanitizer aborts when asked for it)
LEAKS=0; [ "$(uname -s)" = Linux ] && LEAKS=1
rc=0
echo "== merge"; ASAN_OPTIONS=detect_leaks=$LEAKS "$O/merge" || rc=1
echo "== home"; ASAN_OPTIONS=detect_leaks=$LEAKS "$O/home" || rc=1
echo "== store"; mkdir -p "$O/data"; ASAN_OPTIONS=detect_leaks=0 "$O/store" "$O/data" || rc=1
echo "== session"; mkdir -p "$O/account" "$O/restart"
ASAN_OPTIONS=detect_leaks=0 "$O/session" "$O/account" || rc=1
ASAN_OPTIONS=detect_leaks=0 "$O/session" "$O/restart" save &&
  ASAN_OPTIONS=detect_leaks=0 "$O/session" "$O/restart" restart || rc=1
rm -rf "$O"; [ $rc = 0 ] && echo "ALL PASSED" || echo "FAILED"; exit $rc
