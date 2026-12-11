#!/bin/bash
# Install a local IPK, or fetch the latest published webOS IPK.
set -euo pipefail

usage() {
  echo "Usage: $0 [ipk | --tag vX.Y.Z]" >&2
  exit 2
}

tag=""
ipk=""
if [ "$#" -gt 0 ] && [ "$1" = --tag ]; then
  [ "$#" -eq 2 ] && [[ "$2" =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || usage
  tag="$2"
else
  [ "$#" -le 1 ] || usage
  ipk="${1:-}"
fi
export PATH="$PATH:$HOME/origin-build/cli/node_modules/.bin"
for cmd in ares-install ares-launch; do
  if ! command -v "$cmd" >/dev/null; then
    echo "Missing $cmd. Add the webOS CLI to PATH (see docs/building.md)." >&2
    exit 1
  fi
done

if [ -z "$ipk" ]; then
  tmp="$(mktemp -d)"
  trap 'rm -rf -- "$tmp"' EXIT
  api='https://api.github.com/repos/rrishi0309/nuvio-noir/releases'
  endpoint="$api/latest"
  if [ -n "$tag" ]; then
    endpoint="$api/tags/$tag"
  fi
  curl -fsSL --proto '=https' --proto-redir '=https' "$endpoint" -o "$tmp/release.json"
  python3 - "$tmp/release.json" "$tag" > "$tmp/asset" <<'PYVERIFY'
import json
import re
import sys

with open(sys.argv[1], encoding="utf-8") as file:
    release = json.load(file)
tag = release.get("tag_name", "")
if not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag) or (sys.argv[2] and tag != sys.argv[2]):
    sys.exit("GitHub returned an unexpected release tag.")
name = f"io.github.rrishi0309.nuvionoir_{tag[1:]}_arm.ipk"
url = f"https://github.com/rrishi0309/nuvio-noir/releases/download/{tag}/{name}"
matches = [asset for asset in release.get("assets", []) if asset.get("name") == name]
if len(matches) != 1 or matches[0].get("browser_download_url") != url:
    sys.exit("The release did not provide its exact webOS ARM IPK.")
digest = matches[0].get("digest") or ""
if not re.fullmatch(r"sha256:[0-9a-fA-F]{64}", digest):
    sys.exit("The release asset has no published SHA-256 digest.")
print(url, digest[7:].lower())
PYVERIFY
  read -r url digest < "$tmp/asset"
  ipk="$tmp/${url##*/}"
  curl -fsSL --proto '=https' --proto-redir '=https' "$url" -o "$ipk"
  python3 - "$ipk" "$digest" <<'PYVERIFY'
import hashlib
import sys

digest = hashlib.sha256()
with open(sys.argv[1], "rb") as file:
    for chunk in iter(lambda: file.read(1024 * 1024), b""):
        digest.update(chunk)
if digest.hexdigest() != sys.argv[2]:
    sys.exit("The downloaded IPK failed SHA-256 verification.")
PYVERIFY
elif [ ! -f "$ipk" ]; then
  echo "IPK file not found." >&2
  exit 1
else
  ipk="$(cd "$(dirname "$ipk")" && pwd)/$(basename "$ipk")"
fi

device="${NOIR_DEVICE:-nuvio-tv}"
ares-install --device "$device" "$ipk"
ares-launch --device "$device" io.github.rrishi0309.nuvionoir
