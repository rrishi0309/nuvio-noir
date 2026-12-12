#!/bin/bash
# Prepare the webOS release and its Pages feed. Publication is handled by GitHub Actions.
# A release carries only Nuvio's public sign-in settings (the server address and app key that Nuvio's own apps ship),
# read from RELEASE_KEYS (a file of NAME=value lines). Every other name in that file is dropped, so personal keys such
# as TMDB or Trakt never reach a public package. RELEASE_KEYS unset fails, unless NO_NUVIO=1 asks for a package
# without Nuvio sign-in.
set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/paths.sh"
V="${1:?usage: tools/release.sh VERSION [SITE_DIR]}"
SITE="${2:-$ROOT/dist/site}"
[[ "$V" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && "$V" == "$(tr -d '[:space:]' < "$ROOT/VERSION")" ]] ||
  { echo "Release version must match VERSION" >&2; exit 1; }
IPK="${APPID}_${V}_arm.ipk"
OUT="$ROOT/dist/release"
# The keys generator reads only regular files.
KEYS="$(mktemp)"
trap 'rm -f "$KEYS"' EXIT
if [ "${NO_NUVIO:-0}" != 1 ]; then
  [ -f "${RELEASE_KEYS:-}" ] || { echo "RELEASE_KEYS must name the Nuvio settings file (or set NO_NUVIO=1)" >&2; exit 1; }
  grep -E '^(NUVIO_SUPABASE_URL|NUVIO_SUPABASE_FALLBACK_URL|NUVIO_SUPABASE_ANON_KEY|DEVICE_LOGIN_WEB_BASE_URL)=.' \
    "$RELEASE_KEYS" > "$KEYS" || true
  grep -q '^NUVIO_SUPABASE_URL=.' "$KEYS" && grep -q '^NUVIO_SUPABASE_ANON_KEY=.' "$KEYS" ||
    { echo "no Nuvio settings in RELEASE_KEYS: the package would have no Nuvio sign-in" >&2; exit 1; }
fi
KEYS="$KEYS" OUT="$OUT" bash "$ROOT/packaging/webos/pack.sh"
notes="$ROOT/docs/releases/$V.md"
[[ -f "$notes" ]] || notes=""
bash "$ROOT/tools/webos-feed.sh" "$OUT/$IPK" "$SITE" "$notes"
