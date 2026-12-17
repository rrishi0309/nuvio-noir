#!/bin/bash
# All network and profile operations use in-memory fixtures.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-build}"
mkdir -p "$OUT"
flags=(-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -O1 -g -Isrc -Ithird_party/cjson)
if [ -n "${SB_ASAN:-}" ]; then
  flags+=("-fsanitize=address,undefined" -fno-omit-frame-pointer)
fi
"${CC:-cc}" "${flags[@]}" -w -c third_party/cjson/cJSON.c -o "$OUT/guide_cjson.o"
"${CC:-cc}" "${flags[@]}" tests/guide/guide_test.c src/core/{guide_ai,stingers}.c "$OUT/guide_cjson.o" \
    -lm -o "$OUT/guide_test"
"$OUT/guide_test"
"${CC:-cc}" "${flags[@]}" -DSB_WEBOS=1 -DSB_GL_H -DGLuint=unsigned -Wno-unused-parameter \
    tests/guide/phone_ui_test.c src/core/guide_ai.c "$OUT/guide_cjson.o" -lm -o "$OUT/guide_phone_ui_test"
"$OUT/guide_phone_ui_test"
