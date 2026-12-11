#!/bin/bash
# Installs the pinned Zig compiler and webOS sysroot outside the repository.
set -euo pipefail
ORIGIN_BUILD="${ORIGIN_BUILD:-$HOME/origin-build}"
ZIG_VERSION=0.17.0
SDK_VERSION=2026.11-webos
SDK_NAME=arm-webos-linux-gnueabi_sdk-buildroot
SDK_TARGET=arm-webos-linux-gnueabi
SDK_SHA=6037927d651a0ee7721337af5ee23f015cde5cfac298cd457db9d5f3df6c56f6

case "$(uname -s)-$(uname -m)" in
  Darwin-arm64)
    ZIG_HOST=aarch64-macos
    ZIG_SHA=b607e9b9234790a008116ae5bdb71c6243b84b9fb42a53a9e70fde41c06c536a ;;
  Linux-x86_64)
    ZIG_HOST=x86_64-linux
    ZIG_SHA=1cbe9df9f27e6b78d14ccbca43b6703a404ef79ef1c463de901d7f088d4e2026 ;;
  *) echo "setup-webos.sh supports Apple Silicon macOS and x86_64 Linux" >&2; exit 1 ;;
esac

ZIG_NAME="zig-$ZIG_HOST-$ZIG_VERSION"
SYSROOT="$SDK_NAME/$SDK_TARGET/sysroot"
mkdir -p "$ORIGIN_BUILD/sdk"
WORK=$(mktemp -d "$ORIGIN_BUILD/.webos-setup.XXXXXX")
trap 'rm -rf "$WORK"' EXIT

download() {
  curl --fail --silent --show-error --location --retry 3 --output "$WORK/$2" "$1"
  printf '%s  %s\n' "$3" "$WORK/$2" | shasum -a 256 -c -
}

if [ ! -x "$ORIGIN_BUILD/$ZIG_NAME/zig" ]; then
  download "https://ziglang.org/download/$ZIG_VERSION/$ZIG_NAME.tar.xz" zig.tar.xz "$ZIG_SHA"
  tar -xJf "$WORK/zig.tar.xz" -C "$WORK"
  mkdir -p "$ORIGIN_BUILD/$ZIG_NAME"
  cp -R "$WORK/$ZIG_NAME/." "$ORIGIN_BUILD/$ZIG_NAME/"
fi

if [ ! -f "$ORIGIN_BUILD/sdk/$SYSROOT/usr/lib/libSDL2.so" ] ||
   [ ! -f "$ORIGIN_BUILD/sdk/$SYSROOT/usr/lib/libGLESv2.so" ] ||
   [ ! -f "$ORIGIN_BUILD/sdk/$SYSROOT/usr/lib/libz.so" ] ||
   [ ! -f "$ORIGIN_BUILD/sdk/$SYSROOT/lib/libgcc_s.so.1" ]; then
  download "https://github.com/openlgtv/buildroot-nc4/releases/download/$SDK_VERSION/$SDK_NAME-x86_64.tar.gz" sdk.tar.gz "$SDK_SHA"
  # Terminfo has case-colliding entries on the default macOS filesystem. The build uses only headers and libraries.
  tar --exclude '*/usr/share/terminfo' -xzf "$WORK/sdk.tar.gz" -C "$WORK" "$SYSROOT"
  mkdir -p "$ORIGIN_BUILD/sdk/$SYSROOT"
  cp -R "$WORK/$SYSROOT/." "$ORIGIN_BUILD/sdk/$SYSROOT/"
fi

"$ORIGIN_BUILD/$ZIG_NAME/zig" version
