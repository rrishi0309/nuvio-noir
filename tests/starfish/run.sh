#!/bin/bash
# Offline by default. Pass the host libstarfish to also exercise the pinned demuxer.
set -euo pipefail
cd "$(dirname "$0")/../.."
d="$(mktemp -d)"; trap 'rm -rf "$d"' EXIT
suffix=so
if [ "$(uname -s)" = Darwin ]; then suffix=dylib; fi
cc="${CC:-cc}"
flags=(-std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 -DSB_STARFISH=1 "-DSB_DL_SUFFIX=\".$suffix\"" -O1 -g -Wall -Wextra
       -Wno-unused-parameter -Wno-deprecated-declarations -Isrc -Ithird_party/cjson "-I$(sdl2-config --prefix)/include" ${SB_ASAN:+-fsanitize=address,undefined})
lib="$d/libstarfish.$suffix"
"$cc" "${flags[@]}" -fPIC -shared tests/starfish/lg.c third_party/cjson/cJSON.c -o "$d/libplayerAPIs.so.1" -lm
"$cc" "${flags[@]}" tests/starfish/driver.c src/core/soundpath.c third_party/cjson/cJSON.c -pthread -ldl -lm -o "$d/driver"
printf 'Starfish CI fixture' > "$d/clip"
check_driver() {
  (cd "$d" && LD_LIBRARY_PATH="$d" DYLD_LIBRARY_PATH="$d" ./driver 2>log) || { cat "$d/log"; return 1; }
  if grep -q PRIVATE "$d/log"; then echo "private data in logs" >&2; return 1; fi
}
TEST_MISSING_READER=1 check_driver
"$cc" "${flags[@]}" -fPIC -shared tests/starfish/mock.c -o "$lib"
check_driver
reader="${1:-${BUILD_ROOT:-build}/desktop/libstarfish.$suffix}"
if [ "$#" = 0 ] && { [ ! -s "$reader" ] || ! command -v ffmpeg >/dev/null; }; then
  echo "Starfish: pass the desktop library and install ffmpeg for the real packet tests"
  exit 0
fi
cp "$reader" "$lib"
"$cc" "${flags[@]}" tests/starfish/packets.c -ldl -o "$d/packets"
for codec in libx264 libx265; do
  extra=(); hevc=0
  if [ "$codec" = libx265 ]; then extra=(-x265-params pools=1:log-level=error); hevc=1; fi
  i=0
  for track in aac ac3 eac3; do
    output="$d/$codec-$track.mkv"
    ffmpeg -v error -f lavfi -i testsrc2=s=320x180:d=5:r=25 -f lavfi -i sine=d=5:r=48000 \
      -c:v "$codec" -pix_fmt yuv420p -g 25 -threads 2 -preset ultrafast ${extra[@]+"${extra[@]}"} -ac 2 -c:a "$track" "$output"
    "$d/packets" "$lib" "$output" "$i" "$hevc"
    i=$((i + 1))
  done
done
cp "$d/libx264-aac.mkv" "$d/clip"
check_driver
for kind in atmos multiple opus; do
  case "$kind" in
    atmos) opts=(-metadata:s:a:0 title="Atmos");;
    multiple) opts=(-map 0 -map 0:a);;
    opus) opts=(-c:a libopus);;
  esac
  ffmpeg -v error -i "$d/libx265-eac3.mkv" -c copy "${opts[@]}" "$d/$kind.mkv"
  "$d/packets" "$lib" "$d/$kind.mkv" -1 0
done
ffmpeg -v error -i "$d/libx265-aac.mkv" -c copy -bsf:v hevc_metadata=transfer_characteristics=16 "$d/hdr.mkv"
ffmpeg -v error -i "$d/libx264-aac.mkv" -c:a copy -c:v libx265 -preset ultrafast \
  -x265-params pools=1:log-level=error -pix_fmt yuv420p10le "$d/ten.mkv"
python3 tests/starfish/markers.py "$d"
for kind in hdr ten joc rpu; do
  "$d/packets" "$lib" "$d/$kind.mkv" -1 0
done
# Enough data to require non-contiguous range requests for the index and seek.
ffmpeg -v error -f lavfi -i testsrc2=s=1920x1080:d=5:r=25 -f lavfi -i sine=d=5:r=48000 \
  -c:v libx264 -preset ultrafast -crf 5 -g 25 -threads 2 -ac 2 -c:a aac "$d/large.mkv"
"$d/packets" "$lib" "$d/large.mkv" 0 0
cp "$d/large.mkv" "$d/clip"
check_driver
ffmpeg -v error -i "$d/libx265-aac.mkv" -c:a copy -c:v libx265 -preset ultrafast \
  -x265-params keyint=24:min-keyint=24:open-gop=1:b-adapt=0:bframes=3:pools=1:log-level=error "$d/open.mkv"
"$d/packets" "$lib" "$d/open.mkv" 0 1
ffmpeg -v error -i "$d/libx265-aac.mkv" -f lavfi -i anullsrc=cl=5.1:r=48000:d=5 \
  -map 0:v -map 1:a -c:v copy -c:a eac3 "$d/surround.mkv"
"$d/packets" "$lib" "$d/surround.mkv" 2 1 6
