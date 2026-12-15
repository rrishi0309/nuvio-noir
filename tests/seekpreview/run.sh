#!/bin/bash
# The gate and worker run offline. Pass the host decoder to require real MKV and MP4 decoding as well.
set -euo pipefail
cd "$(dirname "$0")/../.."
d="$(mktemp -d)"; trap 'rm -rf "$d"' EXIT
mkdir -p "$d/OpenGL"
printf 'typedef unsigned int GLuint;\n' >"$d/OpenGL/gl.h"
case "$(uname -s)" in
  Darwin) suffix=dylib; strip=-Wl,-dead_strip ;;
  *) suffix=so; strip=-Wl,--gc-sections ;;
esac
cc="${CC:-cc}"
flags=(-std=c11 -D_GNU_SOURCE -D_DEFAULT_SOURCE -O1 -g -ffunction-sections -fdata-sections -Isrc -Ithird_party/cjson
       -I"$d" -I"$(sdl2-config --prefix)/include" -Isrc/platform/desktop -include target.h
       ${SB_ASAN:+-fsanitize=address,undefined})
"$cc" "${flags[@]}" -DSB_WEBOS=1 -DSB_APP_ID='"test"' tests/seekpreview/gate.c "$strip" -pthread -lm -o "$d/gate"
"$d/gate"
"$cc" "${flags[@]}" -Wall -Wextra tests/seekpreview/worker.c -ldl -pthread -lm -o "$d/worker"
lib="$d/libseekpreview.$suffix"
"$cc" -std=c11 -Isrc -fPIC -shared tests/seekpreview/mock_decoder.c -o "$lib"
printf RB > "$d/clip"
(cd "$d" && ./worker clip)

decoder="${1:-${BUILD_ROOT:-build}/desktop/libseekpreview.$suffix}"
if [ "$#" = 0 ] && { [ ! -f "$decoder" ] || ! command -v ffmpeg >/dev/null; }; then
  echo "seek previews: pass a built desktop decoder and install ffmpeg for the additional codec tests"
  exit 0
fi
# Use a moving picture larger than the read budget so the MKV must be sought, with a predictable corner pixel.
ffmpeg -v error -f lavfi -i testsrc2=s=1280x720:r=25:d=6 \
  -vf "drawbox=w=64:h=64:t=fill:c=red,drawbox=w=64:h=64:t=fill:c=blue:enable='gte(t,3)'" \
  -threads 2 -c:v libx264 -g 25 -pix_fmt yuv420p -preset ultrafast "$d/test.mkv"
ffmpeg -v error -f lavfi -i color=red:s=320x180:d=3 -f lavfi -i color=blue:s=320x180:d=3 \
  -filter_complex '[0:v][1:v]concat=n=2:v=1:a=0' -c:v libx265 -g 25 -pix_fmt yuv420p10le -preset ultrafast \
  "$d/test.mp4"
python3 tests/seekpreview/decode.py "$decoder" "$d/test.mkv" "$d/test.mp4"
cp "$decoder" "$lib"
(cd "$d" && ./worker test.mkv && ./worker test.mp4)
