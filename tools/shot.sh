#!/bin/bash
# tools/shot.sh "<frame:key,...>" <frame> <out.png> : runs the desktop build with scripted keys and saves a screenshot
cd "$(dirname "$0")/.."
source tools/paths.sh
if [ "${SB_CLEAN_SHOT:-}" = 1 ]; then unset SB_STATS; else export SB_STATS=1; fi
if [ "${SB_LOGIN_FIXTURE:-}" = 1 ] && [ "${SB_CLEAN_SHOT:-}" = 1 ]; then unset SB_SKIP_LOGIN; else export SB_SKIP_LOGIN=1; fi
SB_ASSETS=assets SB_SCRIPT="$1" SB_SHOT="$3" SB_SHOT_FRAME="$2" SB_SHOT_EXIT=1 SB_ALARM=60 "$BUILD_ROOT/desktop/stremioorigin" 2>&1 | grep -v "^\[net\]" | grep -v "^\[img\] undecodable" | tail -${4:-4}
