#!/bin/bash
# Write the Homebrew Channel repository and the app's update manifest from a built IPK.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh"
IPK="${1:?usage: tools/webos-feed.sh IPK SITE_DIR [NOTES.md]}"
SITE="${2:?usage: tools/webos-feed.sh IPK SITE_DIR [NOTES.md]}"
V="$(tr -d '[:space:]' < "$ROOT/VERSION")"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$(basename "$IPK")" == "${APPID}_${V}_arm.ipk" && -s "$IPK" ]] ||
  { echo "Expected a webOS IPK for $APPID v$V" >&2; exit 1; }

mkdir -p "$SITE"
cp "$ROOT/packaging/webos/icon.png" "$SITE/icon.png"
python3 - "$IPK" "$SITE" "$APPID" "$V" "${3:-}" <<'PY'
import hashlib
import json
from pathlib import Path
import sys

ipk, site = map(Path, sys.argv[1:3])
appid, version, notes = sys.argv[3:]
base = "https://rrishi0309.github.io/nuvio-noir"
repo = "https://github.com/rrishi0309/nuvio-noir"
title = "Nuvio Noir"
desc = "A native LG webOS media app for Nuvio and Stremio accounts."
api = site / "api/apps" / appid
(api / "releases").mkdir(parents=True, exist_ok=True)

manifest = {
    "id": appid, "version": version, "type": "native", "title": title,
    "appDescription": desc, "iconUri": f"{base}/icon.png", "sourceUrl": repo,
    "rootRequired": False,
    "ipkUrl": f"{repo}/releases/download/v{version}/{ipk.name}",
    "ipkHash": {"sha256": hashlib.sha256(ipk.read_bytes()).hexdigest()},
}
if notes:
    manifest["releaseNotes"] = Path(notes).read_text(encoding="utf-8")

listing = {
    "paging": {"page": 1, "count": 1, "maxPage": 1, "itemsTotal": 1},
    "packages": [{"id": appid, "title": title, "iconUri": manifest["iconUri"],
                  "pool": "main", "manifestUrl": f"{base}/api/apps/{appid}/manifest.json",
                  "shortDescription": desc, "manifest": manifest}],
}
for path, data in ((api / "manifest.json", manifest), (api / "releases/latest.json", manifest),
                   (site / "apps.json", listing), (site / "api/apps.json", listing)):
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
PY
