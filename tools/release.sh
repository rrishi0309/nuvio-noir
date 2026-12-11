#!/bin/bash
# Prepare a key-free webOS release and its Pages feed. Publication is handled by GitHub Actions.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh"
V="${1:?usage: tools/release.sh VERSION [SITE_DIR]}"
SITE="${2:-$ROOT/dist/site}"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$V" == "$(tr -d '[:space:]' < "$ROOT/VERSION")" ]] ||
  { echo "Release version must match VERSION" >&2; exit 1; }
IPK="${APPID}_${V}_arm.ipk"
OUT="$ROOT/dist/release"
# The keys generator reads only regular files. Always give it an empty file for a release.
KEYS="$(mktemp)"
trap 'rm -f "$KEYS"' EXIT
KEYS="$KEYS" OUT="$OUT" bash "$ROOT/packaging/webos/pack.sh"
bash "$ROOT/tools/webos-feed.sh" "$OUT/$IPK" "$SITE"
