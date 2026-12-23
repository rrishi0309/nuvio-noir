#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT="${OUT:-$PWD/build}"
mkdir -p "$OUT"
cc -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 -Wall -Wextra -g -O1 ${SB_ASAN:+-fsanitize=address,undefined} \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Ithird_party/cjson \
  tests/webos-video/video_test.c src/core/soundpath.c third_party/cjson/cJSON.c -pthread -ldl -lm -o "$OUT/webos_video_test"
# The concurrent callback fixture emits 500 simulated errors. Keep its trace
# available on failure without burying the earlier suites in CI's log tail.
"$OUT/webos_video_test" 2>"$OUT/webos_video_test.log" || { cat "$OUT/webos_video_test.log" >&2; exit 1; }
log="$OUT/webos_video_test.log"
if grep -q PRIVATE_AUDIO "$log"; then
  echo "Private audio metadata leaked into the log" >&2
  exit 1
fi
# Check the actual callback output, including the absence of duplicates and stale reports.
diff -u - <(sed -n '/^\[test\] audio reports$/,/^\[test\] end audio reports$/p' "$log" |
  grep -E '^\[sound\] LG (report|change) ') <<'EXPECTED'
[sound] LG report index=0 channels=0 codec=unknown immersive=unknown position=-1.0
[sound] LG change index=0 channels=6 codec=EAC3 immersive=none position=-1.0
[sound] LG change index=0 channels=2 codec=EAC3 immersive=none position=181.0
[sound] LG change index=0 channels=2 codec=AAC immersive=none position=181.0
[sound] LG change index=0 channels=6 codec=EAC3 immersive=none position=181.0
[sound] LG change index=0 channels=6 codec=EAC3 immersive=Atmos position=181.0
[sound] LG change index=0 channels=6 codec=EAC3 immersive=none position=181.0
[sound] LG report index=0 channels=0 codec=unknown immersive=unknown position=181.0
[sound] LG report index=1 channels=0 codec=AC3 immersive=unknown position=181.0
EXPECTED
noisy=$(sed -n '/^\[test\] noisy reports$/,/^\[test\] end noisy reports$/p' "$log")
test "$(grep -c '^\[sound\] LG change index=3 ' <<<"$noisy")" -eq 12
grep -q '^\[sound\] LG report index=4 channels=0 codec=unknown immersive=unknown ' <<<"$noisy"
