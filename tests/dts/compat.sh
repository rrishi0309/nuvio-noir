#!/bin/bash
# Real containers through the app's converter. Run after tools/build-ffmpeg.sh mac.
# Requires host ffmpeg with libx264 and libopus, ffprobe, and Python 3.
set -euo pipefail
cd "$(dirname "$0")/../.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cc -std=c11 -D_DARWIN_C_SOURCE -O1 -Isrc tests/dts/remux_test.c -o "$work/remux"
lib="$PWD/build/mac/libsbdts.dylib"
ffmpeg -nostdin -v error -f lavfi -i 'testsrc2=size=160x90:rate=24:duration=6' \
  -c:v libx264 -preset veryfast -bf 3 -g 48 -sc_threshold 0 -an "$work/picture.mp4"
check_audio() {
  local enc=$1 container=$2 channels=$3 expected=$4 dir="$work/$1-$2-$3"
  mkdir "$dir"
  ffmpeg -nostdin -v error -i "$work/picture.mp4" -f lavfi -i 'sine=frequency=440:sample_rate=48000:duration=6' \
    -c:v copy -ac "$channels" -c:a "$enc" -strict -2 "$dir/in.$container"
  local opts=(AUDIO=0)
  if [ "$container" = mp4 ]; then
    opts+=(COPYAUDIO=1 AUTOAUDIO=1) # simulate a failed load with no TV track list
  elif [ "$expected" != ac3 ]; then
    opts+=(COPYAUDIO=1)
  fi
  env "${opts[@]}" "$work/remux" "$lib" "$dir/in.$container" "$dir" >"$dir/report" || { cat "$dir/report"; exit 1; }
  grep -q '3 segments, indexed 1' "$dir/report" || { cat "$dir/report"; exit 1; }
  local media="$dir/index.m3u8"
  if [ -s "$dir/all.ts" ]; then media="$dir/all.ts"; fi
  # Decode both streams, including every segment boundary. A valid but silent
  # sound track, a stereo track expanded to 5.1, or a missing tail must fail.
  ffmpeg -nostdin -xerror -v error -i "$media" -map 0:v:0 -f null - \
    -map 0:a:0 -f s16le -ac 1 -ar 48000 "$dir/out.pcm"
  ffmpeg -nostdin -v error -i "$dir/in.$container" -map 0:a:0 -f s16le -ac 1 -ar 48000 "$dir/in.pcm"
  ffprobe -v error -show_entries stream=codec_name,channels -of json "$media" >"$dir/info.json"
  python3 - "$dir" "$expected" "$channels" <<'PY'
import array, json, math, pathlib, sys
folder, expected, channels = pathlib.Path(sys.argv[1]), sys.argv[2], int(sys.argv[3])
streams = json.loads((folder / "info.json").read_text())["streams"]
assert any(s["codec_name"] == "h264" for s in streams), streams
assert any(s["codec_name"] == expected and s.get("channels") == channels for s in streams), streams
pcm = array.array("h", (folder / "out.pcm").read_bytes())
assert 5.8 * 48000 < len(pcm) < 6.2 * 48000 and max(pcm) > 500, (len(pcm), max(pcm, default=0))
source = array.array("h", (folder / "in.pcm").read_bytes())
def power(samples):
    middle = samples[48000:-48000]  # skip codec delay and padding at both ends
    return sum(s * s for s in middle) / len(middle)
delta = 10 * math.log10(power(pcm) / power(source))
assert abs(delta) < 1, (folder.name, delta)
print(f"{folder.name} -> {expected} {channels}ch, {len(pcm) / 48000:.2f}s, {delta:+.2f} dB")
PY
}
check_audio aac mp4 2 aac
# An MP4 without a usable segment index still has a timestamp seek table.
mkdir "$work/continuous"
NOINDEX=1 COPYAUDIO=1 AUDIO=0 FROM=2 "$work/remux" "$lib" "$work/aac-mp4-2/in.mp4" "$work/continuous" >/dev/null
ffmpeg -nostdin -v error -xerror -i "$work/continuous/all.ts" -map 0:v -map 0:a -f null -
check_audio eac3 mkv 6 eac3
check_audio flac mkv 2 ac3
check_audio flac mkv 6 ac3
check_audio libopus mkv 2 ac3
check_audio vorbis mkv 2 ac3
check_audio alac mp4 2 ac3
