#!/bin/bash
# Build the app, seek decoder and Starfish packet reader, and package them with this checkout's engine and converter.
set -euo pipefail
# shellcheck source=tools/paths.sh
source "$(dirname "${BASH_SOURCE[0]}")/../../tools/paths.sh"
V="$(tr -d '[:space:]' < "$ROOT/VERSION")"
OUT="${OUT:-$ROOT/dist}"
ENGINE="${ENGINE:-$ROOT/build/webos/libsbengine.so}"
DTS="${DTS:-$ROOT/build/webos/libsbdts.so}"
for lib in "$ENGINE" "$DTS"; do
  [ -s "$lib" ] || { echo "Missing native library: $lib" >&2; exit 1; }
done

"$ROOT/tools/build.sh" webos "$@"
export BUILD_ROOT
# The release workflow has already built or restored both libraries for this checkout.
if [ "${WEBOS_PREBUILT_MEDIA:-0}" = 1 ]; then
  test -s "$BUILD_ROOT/webos/libseekpreview.so" && test -s "$BUILD_ROOT/webos/libstarfish.so" || {
    echo "Missing prebuilt webOS playback libraries" >&2
    exit 1
  }
else
  bash "$ROOT/tools/build-seek-preview.sh" webos "$BUILD_ROOT/webos"
  bash "$ROOT/tools/build-starfish.sh" webos "$BUILD_ROOT/webos"
fi
STAGE="$(mktemp -d)"
trap 'rm -rf "$STAGE"' EXIT
APP="$STAGE/app"
mkdir -p "$APP"
python3 - "$ROOT/packaging/webos/appinfo.json" "$APP/appinfo.json" "$APPID" "$V" <<'PY'
import json
from pathlib import Path
import sys
source, dest, appid, version = sys.argv[1:]
info = json.loads(Path(source).read_text(encoding="utf-8"))
info.update(id=appid, version=version)
Path(dest).write_text(json.dumps(info, indent=2) + "\n", encoding="utf-8")
PY
cp "$BUILD_ROOT/webos/stremioorigin" "$APP/"
cp "$ENGINE" "$APP/libsbengine.so"
cp "$DTS" "$APP/libsbdts.so"
cp "$BUILD_ROOT/webos/libseekpreview.so" "$APP/"
cp "$BUILD_ROOT/webos/libstarfish.so" "$APP/"
cp "$ROOT/packaging/webos/"{icon,largeIcon}.png "$APP/"
cp -R "$ROOT/assets" "$APP/assets"
cp -R "$ROOT/third_party/licenses" "$APP/licenses"
cp "$ROOT/LICENSE" "$APP/licenses/Nuvio-Noir-GPL-3.0.txt"

mkdir -p "$OUT"
ares-package -n -o "$OUT" "$APP"
IPK="$OUT/${APPID}_${V}_arm.ipk"
python3 "$ROOT/tools/scrub_ipk.py" "$IPK"
(cd "$OUT" && shasum -a 256 "$(basename "$IPK")" > "$(basename "$IPK").sha256")
