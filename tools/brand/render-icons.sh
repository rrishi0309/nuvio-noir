#!/bin/bash
# Regenerate all PNGs from the SVGs. Needs macOS sips (SVG support),
# Python 3 with Pillow, and the Onest font already bundled in assets/fonts.
set -euo pipefail
script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
exec python3 "$script_dir/render.py"
