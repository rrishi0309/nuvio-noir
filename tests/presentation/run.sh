#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -O1 -g -DSB_PRESENT_TEST \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
  "$ROOT/tests/presentation/presentation_test.c" "$ROOT/src/core/pace_present.c" -lm -o "$OUT/presentation_test"
log="$("$OUT/presentation_test" 2>&1)"
printf '%s\n' "$log"
grep -q 'home-active .*swap-interval=40.00/40.00/40.00.*draw=3.00/4.00/4.00.*swap=1.00/2.00/2.00.*pace-wait=14.00/16.00/16.00.*swap-missed-est=1$' <<<"$log"
grep -q 'preview .*n=1 .*display=unavailable swap-missed-est=0$' <<<"$log"
grep -q 'resume swap .*n=1 .*swap-missed-est=0$' <<<"$log"
grep -q 'home-idle probe .*swap-interval=128.00/128.00/128.00.*display=unavailable$' <<<"$log"
# Exercise the webOS probe against a synthetic EGL library on hosts with EGL headers.
if [ "$(uname -s)" = Linux ] && printf '#include <EGL/egl.h>\n#include <EGL/eglext.h>\n' |
    "${CC:-cc}" -x c -E - >/dev/null 2>&1; then
  EGL_FIXTURE="$(mktemp -d "$OUT/presentation-egl.XXXXXX")"
  trap 'rm -rf "$EGL_FIXTURE"' EXIT
  "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -fPIC -shared ${SB_ASAN:+-fsanitize=address,undefined} \
    "$ROOT/tests/presentation/egl_fixture.c" -o "$EGL_FIXTURE/libEGL.so.1"
  "${CC:-cc}" -std=c11 -Wall -Wextra -Werror -DSB_WEBOS=1 ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/src" \
    "$ROOT/tests/presentation/egl_test.c" "$ROOT/src/core/pace_present.c" -ldl -o "$EGL_FIXTURE/egl_test"
  log="$(LD_LIBRARY_PATH="$EGL_FIXTURE" "$EGL_FIXTURE/egl_test" 2>&1)"
  printf '%s\n' "$log"
  grep -q 'display-interval=20.00/40.00/40.00 egl-presented=3 invalid=1 unresolved=1 swap-missed-est=0 display-missed-est=1$' <<<"$log"
fi
