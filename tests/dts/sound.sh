#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cc -std=c11 -D_GNU_SOURCE -Wall -Wextra ${SB_ASAN:+-g -fsanitize=address,undefined} -Isrc -Ithird_party/cjson \
  tests/dts/sound_test.c src/core/soundpath.c third_party/cjson/cJSON.c -o "$T/sound"
"$T/sound"
