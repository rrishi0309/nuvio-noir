#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT
case "$(uname -s)" in
  Darwin) strip=-Wl,-dead_strip ;;
  *) strip=-Wl,--gc-sections ;;
esac
read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
cc -std=c11 -D_GNU_SOURCE -g -O1 -ffunction-sections -fdata-sections ${SB_ASAN:+-fsanitize=address,undefined} \
  -DSB_APP_ID='"test"' -Isrc -Ithird_party/cjson -Ithird_party/crypto "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" \
  tests/httpd/share_test.c src/core/{collections,guide_ai}.c third_party/crypto/{aes,sha256,sbcrypto}.c third_party/cjson/cJSON.c "$strip" -pthread -lm -o "$tmp/share"
if command -v node >/dev/null; then
  packet="$(node tests/httpd/phone.cjs)"
  "$tmp/share" "$packet"
else
  "$tmp/share"
fi
