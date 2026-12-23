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
  local enc=$1 container=$2 channels=$3 expected=$4 dir="$work/$1-$2-$3-$4"
  shift 4
  mkdir "$dir"
  local signal='sine=frequency=440:sample_rate=48000:duration=6'
  local audio=(-ac "$channels" -c:a "$enc" -strict -2)
  if [ "$enc" = eac3 ]; then
    # Give every channel a signal, including the LFE, and exercise non-default dialogue metadata.
    local tones=(300 400 500 60 600 700) expr="" hz
    for hz in "${tones[@]:0:channels}"; do
      expr+="${expr:+|}0.1*sin(2*PI*$hz*t)"
    done
    signal="aevalsrc=$expr:s=48000:d=6"
    audio+=(-dialnorm -27)
  fi
  ffmpeg -nostdin -v error -i "$work/picture.mp4" -f lavfi -i "$signal" \
    -c:v copy "${audio[@]}" "$dir/in.$container"
  env AUDIO=0 "$@" "$work/remux" "$lib" "$dir/in.$container" "$dir" >"$dir/report" || { cat "$dir/report"; exit 1; }
  grep -q '3 segments, indexed 1' "$dir/report" || { cat "$dir/report"; exit 1; }
  local media="$dir/index.m3u8"
  if [ -s "$dir/all.ts" ]; then media="$dir/all.ts"; fi
  if [ "$expected" = eac3 ]; then
    ffmpeg -nostdin -v error -i "$dir/in.$container" -map 0:a:0 -c copy -f eac3 "$dir/source.eac3"
    ffmpeg -nostdin -v error -i "$media" -map 0:a:0 -c copy -f eac3 "$dir/output.eac3"
    cmp "$dir/source.eac3" "$dir/output.eac3"
  fi
  if [ "$enc" = eac3 ]; then
    # Seek back from the end, then continue across the next segment boundary.
    mkdir "$dir/seek"
    env AUDIO=0 "$@" "$work/remux" "$lib" "$dir/in.$container" "$dir/seek" 2 1 2 >"$dir/seek/report"
    grep -q 'seg 1 (fresh)' "$dir/seek/report" || { cat "$dir/seek/report"; exit 1; }
  fi
  # Decode both streams, including every segment boundary. A valid but silent
  # sound track, a stereo track expanded to 5.1, or a missing tail must fail.
  ffmpeg -nostdin -xerror -v error -i "$media" -map 0:v:0 -f null - \
    -map 0:a:0 -f s16le -ac 1 -ar 48000 "$dir/out.pcm"
  ffmpeg -nostdin -v error -i "$dir/in.$container" -map 0:a:0 -f s16le -ac 1 -ar 48000 "$dir/in.pcm"
  ffprobe -v error -show_entries stream=codec_name,channels -of json "$media" >"$dir/info.json"
  python3 - "$dir" "$expected" "$channels" "$dir/in.$container" <<'PY'
import array, json, math, pathlib, subprocess, sys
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

def check_run(path, first):
    # 1536 samples at 48 kHz is exactly 2880 ticks on the MPEG-TS clock.
    starts, pts = [], []
    segments = [str(path / f"{n}.ts") for n in range(first, 3)]
    for segment in segments:
        packets = json.loads(subprocess.check_output([
            "ffprobe", "-v", "error", "-show_entries", "packet=codec_type,pts", "-of", "json", segment]))["packets"]
        starts.append(min(p["pts"] for p in packets if p["codec_type"] == "video"))
        audio = [p["pts"] for p in packets if p["codec_type"] == "audio"]
        # Allow for two reordered 24 fps video frames and one overlapping audio frame after a seek.
        assert audio and abs(audio[0] - starts[-1]) < 2 * 3750 + 2880, (segment, audio[:1], starts[-1])
        pts.extend(audio)
    assert abs(pts[-1] + 2880 - (starts[-1] + 2 * 90000)) < 2880, (path, pts[-1], starts[-1])
    for a, b in zip(pts, pts[1:]):
        assert b - a == 2880, (path, a, b)
    samples = array.array("h", subprocess.check_output([
        "ffmpeg", "-nostdin", "-xerror", "-v", "error", "-i", "concat:" + "|".join(segments),
        "-map", "0:a:0", "-f", "s16le", "-"]))
    assert len(samples) == len(pts) * 1536 * channels, (path, len(samples))
    for ch in range(channels):
        track = samples[ch::channels]
        for i in range(0, len(track), 1536):
            frame = track[i:i + 1536]
            assert sum(x * x for x in frame) / len(frame) > 1000 ** 2, (path, ch, i / 48000)
    return starts

if (folder / "seek").exists():
    sequential = check_run(folder, 0)
    after_seek = check_run(folder / "seek", 1)
    assert after_seek == sequential[1:], (folder.name, sequential, after_seek)
    if expected == "ac3":
        # Compare on a decoder that applies Dolby dialogue normalization too.
        def normalized(path):
            return array.array("h", subprocess.check_output([
                "ffmpeg", "-nostdin", "-v", "error", "-target_level", "-31", "-i", str(path),
                "-map", "0:a:0", "-ac", "1", "-f", "s16le", "-"]))
        src = normalized(sys.argv[4])
        out = normalized(folder / "index.m3u8")
        assert abs(10 * math.log10(power(out) / power(src))) < 1, folder.name
print(f"{folder.name} -> {expected} {channels}ch, {len(pcm) / 48000:.2f}s, {delta:+.2f} dB")
PY
}
# AUTOAUDIO simulates a failed load with no TV track list.
check_audio aac mp4 2 aac COPYAUDIO=1 AUTOAUDIO=1
# An MP4 without a usable segment index still has a timestamp seek table.
mkdir "$work/continuous"
NOINDEX=1 COPYAUDIO=1 AUDIO=0 FROM=2 "$work/remux" "$lib" "$work/aac-mp4-2-aac/in.mp4" "$work/continuous" >/dev/null
ffmpeg -nostdin -v error -xerror -i "$work/continuous/all.ts" -map 0:v -map 0:a -f null -
check_audio eac3 mkv 6 eac3 COPYAUDIO=1
check_audio eac3 mp4 2 eac3 COPYAUDIO=1 AUTOAUDIO=1
check_audio eac3 mkv 2 ac3
check_audio eac3 mkv 6 ac3
check_audio eac3 mp4 6 ac3
check_audio flac mkv 2 ac3
check_audio flac mkv 6 ac3
check_audio libopus mkv 2 ac3
check_audio vorbis mkv 2 ac3
check_audio alac mp4 2 ac3 COPYAUDIO=1 AUTOAUDIO=1
