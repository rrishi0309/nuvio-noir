#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
cc="${CC:-cc}"
common=(-std=c11 -Wall -Wextra -Werror -D_GNU_SOURCE -DSB_STATIC_CURL=1 -DSB_GL_ES=1 -g -O1
        ${SB_ASAN:+-fsanitize=address,undefined} -Isrc -Ithird_party/cjson -I"$(sdl2-config --prefix)/include")
"$cc" "${common[@]}" -w -c third_party/cjson/cJSON.c -o "$tmp/cJSON.o"
net=(src/core/net.c src/core/url.c "$tmp/cJSON.o")
"$cc" "${common[@]}" $(sdl2-config --cflags) $(curl-config --cflags) \
  -include src/platform/desktop/target.h tests/net/redirect_test.c "${net[@]}" $(curl-config --libs) -pthread -lm -ldl -o "$tmp/redirect"
python3 tests/net/redirect_test.py "$tmp/redirect"
python3 tools/sbkeys.py /dev/null "$tmp/sbkeys.h"
for name in sha256 aes sbcrypto; do
  "$cc" "${common[@]}" -w -c "third_party/crypto/$name.c" -o "$tmp/$name.o"
done
"$cc" "${common[@]}" -I"$tmp" -Ithird_party/crypto $(sdl2-config --cflags) $(curl-config --cflags) \
  tests/net/request_test.c src/core/tmdb.c "${net[@]}" "$tmp"/{sha256,aes,sbcrypto}.o \
  $(curl-config --libs) -pthread -lm -o "$tmp/request"
python3 tests/net/request_test.py "$tmp/request"
