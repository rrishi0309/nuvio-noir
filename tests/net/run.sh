#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
cc -w -std=c11 -D_GNU_SOURCE -DSB_STATIC_CURL=1 -g -O1 ${SB_ASAN:+-fsanitize=address,undefined} \
  -Isrc -Ithird_party/cjson $(sdl2-config --cflags) $(curl-config --cflags) \
  tests/net/redirect_test.c src/core/net.c src/core/url.c third_party/cjson/cJSON.c \
  $(curl-config --libs) -pthread -lm -o "$tmp/redirect"
python3 tests/net/redirect_test.py "$tmp/redirect"
