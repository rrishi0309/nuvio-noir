#!/bin/bash
# tests/upnext/run.sh : Up next list reading and detail page season navigation; SB_ASAN=1 for a sanitizer build
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "$ROOT/tests/upnext/upnext_test.c" "$ROOT/src/core/upnext.c" "$ROOT/src/core/reltime.c" "$ROOT/third_party/cjson/cJSON.c" -lz -lm -o "$OUT/upnext_test"
"$OUT/upnext_test"

# Link only the detail page's episode navigation and its metadata reader.
case "$(uname -s)" in
  Darwin) dead_strip=-Wl,-dead_strip; gl_es= ;;
  *) dead_strip=-Wl,--gc-sections; gl_es=-DSB_GL_ES=1 ;;
esac
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -Wno-missing-field-initializers \
  -O1 -g -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} ${gl_es} \
  -I"$ROOT/src" -I"$ROOT/third_party/cjson" "$ROOT/tests/upnext/season_test.c" \
  "$ROOT/third_party/cjson/cJSON.c" "$dead_strip" -lm -o "$OUT/season_test"
"$OUT/season_test"
