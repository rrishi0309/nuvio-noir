#!/bin/bash
# tools/ci/setup.sh PART...: what a release build needs that is not in the repo, downloaded, checked and put where
# tools/paths.sh looks for it. For the release workflow (.github/workflows/release.yml) and for a new build machine.
#   zig        Zig 0.17.0                         -> $ORIGIN_BUILD/zig-<host>-0.17.0
#   webos-sdk  the webOS buildroot SDK            -> $ORIGIN_BUILD/sdk/arm-webos-linux-gnueabi_sdk-buildroot
#              (openlgtv/buildroot-nc4 2026.08-webos; the app and the engine use its sysroot only)
#   tizen      the Samsung build's sources in $ORIGIN_BUILD/src (SDL 2.30.12, zlib 1.3.1) and its sysroot, the webOS
#              SDK's (EGL, GLES2, curl and PulseAudio for ARM soft-float: docs/tizen.md) -> $ORIGIN_BUILD/tizen/sysroot
# A part already in place is left as it is. Downloads are kept in $ORIGIN_BUILD/dl.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/../paths.sh"
DL="$ORIGIN_BUILD/dl"; mkdir -p "$DL"
die() { echo "STOPPED: $*" >&2; exit 1; }
sha() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -c1-64; }
fetch() {   # url sha256 file: $DL/file, downloaded once and always checked
  if [ ! -f "$DL/$3" ]; then curl -fsSL --retry 5 --retry-all-errors --retry-delay 10 -o "$DL/$3.part" "$1"; mv "$DL/$3.part" "$DL/$3"; fi
  [ "$(sha "$DL/$3")" = "$2" ] || { rm -f "$DL/$3"; die "checksum mismatch: $3 ($1)"; }
}
case "$(uname -s)-$(uname -m)" in
  Linux-x86_64) ZIGHOST=x86_64-linux; ZIGSHA=1cbe9df9f27e6b78d14ccbca43b6703a404ef79ef1c463de901d7f088d4e2026;;
  Darwin-arm64) ZIGHOST=aarch64-macos; ZIGSHA=b607e9b9234790a008116ae5bdb71c6243b84b9fb42a53a9e70fde41c06c536a;;
  *) ZIGHOST=""; ZIGSHA="";;
esac

part_zig() {
  local d="$ORIGIN_BUILD/zig-$ZIGHOST-0.17.0"
  [ -n "$ZIGHOST" ] || die "no pinned Zig for $(uname -s)-$(uname -m)"
  [ -x "$d/zig" ] && return 0
  fetch "https://ziglang.org/download/0.17.0/zig-$ZIGHOST-0.17.0.tar.xz" "$ZIGSHA" "zig-$ZIGHOST-0.17.0.tar.xz"
  tar -xJf "$DL/zig-$ZIGHOST-0.17.0.tar.xz" -C "$ORIGIN_BUILD"
  "$d/zig" version
}

part_webos_sdk() {
  local n=arm-webos-linux-gnueabi_sdk-buildroot
  [ -d "$ORIGIN_BUILD/sdk/$n/arm-webos-linux-gnueabi/sysroot/usr/include" ] && return 0
  fetch "https://github.com/openlgtv/buildroot-nc4/releases/download/2026.08-webos/$n-x86_64.tar.gz" \
    2230a6351e5cce6fcb9d4fdcb4697335f223995401ef969c81744aaeb14c5344 "$n-x86_64.tar.gz"
  mkdir -p "$ORIGIN_BUILD/sdk"; tar -xzf "$DL/$n-x86_64.tar.gz" -C "$ORIGIN_BUILD/sdk"
  rm -f "$DL/$n-x86_64.tar.gz"   # (365 MB, and unpacked once)
  for f in usr/lib/libSDL2.so usr/lib/libGLESv2.so usr/lib/libz.so; do
    [ -e "$ORIGIN_BUILD/sdk/$n/arm-webos-linux-gnueabi/sysroot/$f" ] || die "the webOS SDK has no $f"; done
}

part_tizen() {
  local s="$ORIGIN_BUILD/sdk/arm-webos-linux-gnueabi_sdk-buildroot/arm-webos-linux-gnueabi/sysroot" f
  [ -d "$s/usr/include" ] || die "tizen needs the webOS SDK first (webos-sdk)"
  mkdir -p "$ORIGIN_BUILD/src" "$ORIGIN_BUILD/tizen"
  fetch https://www.libsdl.org/release/SDL2-2.30.12.tar.gz ac356ea55e8b9dd0b2d1fa27da40ef7e238267ccf9324704850d5d47375b48ea SDL2-2.30.12.tar.gz
  fetch https://zlib.net/fossils/zlib-1.3.1.tar.gz 9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23 zlib-1.3.1.tar.gz
  cp "$DL/SDL2-2.30.12.tar.gz" "$DL/zlib-1.3.1.tar.gz" "$ORIGIN_BUILD/src/"
  [ -e "$ORIGIN_BUILD/tizen/sysroot" ] || ln -s "$s" "$ORIGIN_BUILD/tizen/sysroot"
  for f in usr/include/EGL/egl.h usr/include/GLES2/gl2.h usr/include/curl/curl.h usr/include/pulse/pulseaudio.h usr/lib/libGLESv2.so usr/lib/pkgconfig/libpulse.pc; do
    [ -e "$ORIGIN_BUILD/tizen/sysroot/$f" ] || die "the Tizen sysroot has no $f"; done
}

[ $# -gt 0 ] || die "usage: tools/ci/setup.sh zig|webos-sdk|tizen ..."
for p in "$@"; do case "$p" in zig) part_zig;; webos-sdk) part_webos_sdk;; tizen) part_tizen;; *) die "unknown part $p";; esac; done
echo SETUP_OK
