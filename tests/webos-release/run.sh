#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-$PWD/build}"
mkdir -p "$OUT"
fixture="$(mktemp -d "$OUT/webos-release.XXXXXX")"
trap 'rm -rf "$fixture"' EXIT
"${CC:-cc}" -std=c11 -Wall -Wextra -Wno-deprecated-declarations -O1 -g ${SB_ASAN:+-fsanitize=address,undefined} \
  -Isrc -Ithird_party/cjson tests/webos-release/release_test.c third_party/cjson/cJSON.c -lm -o "$fixture/test"
(cd "$fixture" && ./test)
