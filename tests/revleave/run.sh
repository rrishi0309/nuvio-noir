#!/bin/bash
# tests/revleave/run.sh : leaving a title page takes its risen reviews along
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"; cd "$ROOT"
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip; gl= ;;
  *) strip=-Wl,--gc-sections; gl=-DSB_GL_ES=1 ;;
esac
build() {
  "${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function \
    -Wno-missing-field-initializers -O1 -g -ffunction-sections -fdata-sections ${gl:+"$gl"} \
    $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
    tests/revleave/revleave_test.c "$@" third_party/cjson/cJSON.c "$strip" -lm -o "$OUT/revleave_test"
}
# the page names the whole app; what leave() never calls is filled in from the linker's own list of what is missing
if ! build 2>"$OUT/revleave.err"; then
  sed -nE "s/^ *\"_([A-Za-z0-9_]+)\", referenced from.*/\1/p; s/.*undefined reference to [\`']([A-Za-z0-9_]+)'.*/\1/p" \
    "$OUT/revleave.err" | sort -u | sed 's/.*/void &(void) {}/' >"$OUT/revleave_stubs.c"
  build -fno-builtin "$OUT/revleave_stubs.c"
fi
"$OUT/revleave_test"
