#!/bin/bash
# Regenerate brand icons, splash layers, webOS splash, and app artwork from docs/design/splash/sources/.
# Needs Python 3 with Pillow and the Onest font already bundled in assets/fonts.
set -euo pipefail
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "$script_dir/render.py"
