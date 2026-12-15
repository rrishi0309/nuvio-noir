#!/bin/bash
# Regenerate all runtime icons and startup screen assets from assets/brand/*.svg.
# Needs macOS sips (SVG support) and Python 3 with Pillow.
# Pass --with-docs to also update docs/logo-pill.png and docs/design/icon-concepts.png.
set -euo pipefail
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "$script_dir/render.py" "$@"
