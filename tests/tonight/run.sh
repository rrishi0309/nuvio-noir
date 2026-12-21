#!/bin/bash
# Synthetic library, guest and metadata fixtures. No account or network.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build/070/tonight}"
export KEYS=/dev/null
mkdir -p "$OUT"
cd "$ROOT"
case "$(uname -s)" in
  Darwin) gl_es=-Wno-deprecated-declarations ;;
  *) gl_es=-DSB_GL_ES=1 ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-sanitize-recover=all} "$gl_es" -Isrc -Ithird_party/cjson $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  tests/tonight/tonight_test.c src/core/tonight.c src/core/catalog.c src/core/reltime.c src/core/upnext.c \
  src/core/hit.c src/core/nuvio_merge.c third_party/cjson/cJSON.c -lz -lm -o "$OUT/tonight_test"
TZ=America/Denver "$OUT/tonight_test"
