#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
cc -std=c11 -D_GNU_SOURCE -g -O1 -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} \
  -DSB_APP_ID='"test"' -Isrc -Ithird_party/cjson $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" \
  tests/httpd/share_test.c src/core/collections.c third_party/cjson/cJSON.c "$strip" -pthread -lm -o "$tmp/share"
"$tmp/share"
