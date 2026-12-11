#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
sdl_include="$(sdl2-config --prefix)/include"
tp=third_party
for name in sha256 aes sbcrypto ecc; do
  cc -w -O1 -I"$tp/crypto" -c "$tp/crypto/$name.c" -o "$tmp/$name.o"
done
cc -w -O1 ${SB_ASAN:+-fsanitize=address,undefined} -c "$tp/cjson/cJSON.c" -o "$tmp/cJSON.o"
cc -std=c11 -D_GNU_SOURCE -DSB_DIAG_TEST -Dtime=diag_test_time -Wall -Wextra -Wno-unused-parameter -Werror -O1 -g \
  ${SB_ASAN:+-fsanitize=address,undefined} -pthread -I"$sdl_include" -Isrc -I"$tp/cjson" -I"$tp/crypto" \
  tests/diag/routes_test.c src/core/diag.c src/core/applog.c src/core/logseal.c \
  "$tmp"/*.o -lz -lm -o "$tmp/routes_test"
if ! "$tmp/routes_test" "$tmp" first 2>"$tmp/stderr" ||
   ! "$tmp/routes_test" "$tmp" restart 2>>"$tmp/stderr"; then
  tail -20 "$tmp/stderr" >&2
  exit 1
fi
echo "Diagnostics routes, persistence, scrubbing and paging passed"
python3 tests/diag/watch_test.py
