#!/bin/bash
# tests/away/run.sh: what the app does while another app is in front of it on the TV.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
cd "$ROOT"
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -O1 -g -Wall -Wextra ${SB_ASAN:+-fsanitize=address,undefined} -DSB_WEBOS=1 \
  -DSB_APP_ID='"test"' -I"$(sdl2-config --prefix)/include" $(sdl2-config --cflags) -Isrc -Ithird_party/cjson \
  -Isrc/platform/desktop -include target.h tests/away/away_test.c src/core/sync.c -o "$OUT/away_test"
"$OUT/away_test"
