#!/bin/bash
# Build the webOS packet reader (desktop for tests). No protocols or external libraries in FFmpeg.
# Usage: bash tools/build-starfish.sh webos|desktop output-directory
set -euo pipefail
# shellcheck source=tools/paths.sh
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh"
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH CFLAGS CPPFLAGS LDFLAGS
target="${1:?target}"; out="${2:?output directory}"
case "$target" in webos|desktop) ;; *) echo "Unknown target: $target" >&2; exit 1;; esac
mkdir -p "$out"; out="$(cd "$out" && pwd)"
work="$BUILD_ROOT/starfish"; mkdir -p "$work"; work="$(cd "$work" && pwd)"
v=9.1
sha=1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433
file="$work/ffmpeg-$v.tar.xz"
if [ -f "$BUILD_ROOT/preview/ffmpeg-$v.tar.xz" ]; then
  file="$BUILD_ROOT/preview/ffmpeg-$v.tar.xz"
fi
if [ ! -f "$file" ]; then
  curl -fsSL --retry 3 "https://ffmpeg.org/releases/ffmpeg-$v.tar.xz" -o "$file.part"
  echo "$sha  $file.part" | shasum -a 256 -c - >/dev/null
  mv "$file.part" "$file"
fi
echo "$sha  $file" | shasum -a 256 -c -
[ -f "$work/ffmpeg-$v/configure" ] || tar -xJf "$file" -C "$work"
b="$work/$target-$v"; mkdir -p "$b"
opts=(--disable-everything --disable-autodetect --disable-network --disable-protocols --disable-programs --disable-doc --disable-debug
      --disable-avdevice --disable-avfilter --disable-swresample --disable-swscale --disable-shared --enable-static
      --enable-pic --enable-small --disable-asm --disable-pthreads --disable-vulkan --disable-iconv
      --enable-demuxer=matroska "--enable-parser=h264,hevc,ac3" "--enable-bsf=h264_mp4toannexb,hevc_mp4toannexb"
      --extra-cflags="-ffunction-sections -fdata-sections -fvisibility=hidden -ffile-prefix-map=$work=/starfish")
cc=cc
suffix=so
link=("-Wl,--gc-sections" "-Wl,--exclude-libs,ALL" "-Wl,-z,defs" "-Wl,-soname,libstarfish.so")
case "$target" in
  webos)
    case "$(uname -s)-$(uname -m)" in Darwin-arm64) host=aarch64-macos;; Linux-aarch64) host=aarch64-linux;; *) host=x86_64-linux;; esac
    zig="${ZIG:-$ORIGIN_BUILD/zig-$host-0.17.0/zig}"
    export ZIG_GLOBAL_CACHE_DIR="${ZIG_GLOBAL_CACHE_DIR:-$HOME/.zigcache}"
    echo '{ global: sf_demux_v1; local: *; };' > "$b/exports.map"
    link=("-Wl,--gc-sections" "-Wl,--version-script=$b/exports.map" "-Wl,--strip-all" "-Wl,-soname,libstarfish.so"
          "-Wl,-z,defs" "-Wl,-T,$ROOT/tools/webos-relocs.ld")
    cc="$b/cc"
    # configure probes the compiler with -v alone, which Zig treats as a link with no input.
    # shellcheck disable=SC2016 # The wrapper expands its own arguments.
    printf '#!/bin/sh\nif [ "$#" = 1 ] && [ "$1" = -v ]; then set -- --version; fi\nexec "%s" cc -target arm-linux-gnueabi.2.17 -mcpu=cortex_a9-neon -mfloat-abi=softfp "$@"\n' "$zig" > "$cc"
    chmod +x "$cc"
    opts+=(--enable-cross-compile --arch=arm --target-os=linux --cc="$cc" --ar="$zig ar" --ranlib="$zig ranlib" --nm=nm)
    ;;
  desktop)
    if [ "$(uname -s)" = Darwin ]; then suffix=dylib; link=("-Wl,-dead_strip" "-Wl,-exported_symbol,_sf_demux_v1"); fi;;
esac
cd "$b"
if [ ! -f config.mak.stamp ] || [ "$ROOT/tools/build-starfish.sh" -nt config.mak.stamp ]; then
  "$work/ffmpeg-$v/configure" "${opts[@]}"
  touch config.mak.stamp
fi
if [ "$target" = webos ] && grep -q '^#define HAVE_SYSCTL 1' config.h; then
  sed -i.orig 's/^#define HAVE_SYSCTL 1/#define HAVE_SYSCTL 0/' config.h
fi
make -j"$JOBS" libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a
"$cc" -std=c11 -D_GNU_SOURCE -O2 -fPIC -shared -fvisibility=hidden -I. -I"$work/ffmpeg-$v" -I"$ROOT/src" \
  "$ROOT/src/platform/webos/starfish/demux.c" libavformat/libavformat.a libavcodec/libavcodec.a libavutil/libavutil.a \
  "${link[@]}" -lm -o "$out/libstarfish.$suffix"
if [ "$target" = webos ]; then
  python3 "$ROOT/tools/relocs-check.py" "$out/libstarfish.so"
fi
