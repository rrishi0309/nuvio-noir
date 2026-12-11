#!/bin/bash
# Build the Mac converter first with tools/build-ffmpeg.sh mac. Requires host ffmpeg with libx265.
set -euo pipefail
cd "$(dirname "$0")/../.."
O=$(mktemp -d); trap 'rm -rf "$O"' EXIT
SDL="${MACSDL:-${ORIGIN_BUILD:-$HOME/origin-build}/mac/sdl2}"
cc -std=c11 -D_DARWIN_C_SOURCE -Isrc -I"$SDL/include" -Isrc/platform/desktop -include target.h \
  tests/dts/cmaf_proxy.c src/core/hproxy.c \
  $("$SDL/bin/sdl2-config" --static-libs) -o "$O/cmaf_proxy"
cc -std=c11 -D_DARWIN_C_SOURCE -Isrc -I"$SDL/include" -Isrc/platform/desktop -include target.h \
  tests/dts/proxy_stop_test.c $("$SDL/bin/sdl2-config" --static-libs) -o "$O/proxy_stop_test"
"$O/proxy_stop_test"
ln -s "$PWD/build/mac/libsbdts.dylib" "$O/libsbdts.dylib"
ffmpeg -nostdin -v error -f lavfi -i 'testsrc2=s=128x72:r=24:d=6' -f lavfi -i 'anullsrc=r=48000:cl=5.1:d=6' \
  -c:v libx265 -x265-params 'keyint=48:min-keyint=48:scenecut=0:open-gop=0:pools=1:log-level=error' \
  -pix_fmt yuv420p10le -color_trc smpte2084 -color_primaries bt2020 -colorspace bt2020nc -c:a eac3 -b:a 768k "$O/input.mkv"
python3 tests/dts/cmaf_test.py "$O"
