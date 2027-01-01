#!/bin/bash
# The continuous stream against a player that stops reading. Takes about 10 s: the pause has to outlast the 5 s limit.
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
# The test never calls SDL. On macOS leave its symbols open, so no SDL is loaded.
case "$(uname -s)" in
  Darwin) libs="-Wl,-undefined,dynamic_lookup" ;;
  *) libs="$(sdl2-config --libs)" ;;
esac
cc -std=c11 -D_GNU_SOURCE -D_DARWIN_C_SOURCE -pthread ${SB_ASAN:+-g -fsanitize=address,undefined} \
  $(sdl2-config --cflags) -I"$(sdl2-config --prefix)/include" -Isrc -Isrc/platform/desktop -include target.h \
  tests/dts/proxy_patient_test.c $libs -o "$T/patient"
"$T/patient"
