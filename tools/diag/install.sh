#!/bin/bash
# Install a local IPK, or fetch the latest published webOS IPK.
set -euo pipefail

if [ "$#" -gt 1 ]; then
  echo "Usage: $0 [ipk]" >&2
  exit 2
fi
export PATH="$PATH:$HOME/origin-build/cli/node_modules/.bin"
for cmd in ares-install ares-launch; do
  if ! command -v "$cmd" >/dev/null; then
    echo "Missing $cmd. Add the webOS CLI to PATH (see docs/building.md)." >&2
    exit 1
  fi
done

ipk="${1:-}"
if [ -z "$ipk" ]; then
  tmp="$(mktemp -d)"
  trap 'rm -rf -- "$tmp"' EXIT
  curl -fsSL 'https://api.github.com/repos/rrishi0309/nuvio-noir/releases/latest' -o "$tmp/release.json"
  url="$(python3 - "$tmp/release.json" <<'PY'
import json
import sys

with open(sys.argv[1], encoding="utf-8") as file:
    assets = json.load(file)["assets"]
prefix = "https://github.com/rrishi0309/nuvio-noir/releases/download/"
matches = [asset["browser_download_url"] for asset in assets
           if asset["name"].startswith("io.github.rrishi0309.nuvionoir_")
           and asset["name"].endswith("_arm.ipk")
           and asset["browser_download_url"].startswith(prefix)]
if len(matches) != 1:
    sys.exit("The latest release did not provide one webOS ARM IPK.")
print(matches[0])
PY
)"
  ipk="$tmp/nuvio-noir.ipk"
  curl -fsSL "$url" -o "$ipk"
elif [ ! -f "$ipk" ]; then
  echo "IPK file not found." >&2
  exit 1
else
  ipk="$(cd "$(dirname "$ipk")" && pwd)/$(basename "$ipk")"
fi

device="${NOIR_DEVICE:-nuvio-tv}"
ares-install --device "$device" "$ipk"
ares-launch --device "$device" io.github.rrishi0309.nuvionoir
