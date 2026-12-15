#!/bin/bash
# Offline. No account, app startup, GL context or network.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build/agent045-cal}"
export KEYS=/dev/null
mkdir -p "$OUT"
cd "$ROOT"
case "$(uname -s)" in
  Darwin) gl_es=-Wno-deprecated-declarations ;;
  *) gl_es=-DSB_GL_ES=1 ;;
esac
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra -Wno-unused-parameter -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined -fno-sanitize-recover=all} ${gl_es} -Isrc -Ithird_party/cjson \
  tests/calendar/calendar_test.c src/core/hit.c src/core/upnext.c src/core/reltime.c \
  src/core/nuvio_merge.c third_party/cjson/cJSON.c -lz -lm -o "$OUT/calendar_test"
TZ=America/Denver "$OUT/calendar_test"
