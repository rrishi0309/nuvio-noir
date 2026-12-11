#!/bin/bash
# tests/rowplan/run.sh: Nuvio Noir's row planner (src/core/rowplan.c, SPEC 4.1-4.3) on made-up rows
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cc -std=c11 -Wall -Wextra -Werror -Wno-misleading-indentation -O1 ${SB_ASAN:+-fsanitize=address,undefined} -Isrc tests/rowplan/test_rowplan.c src/core/rowplan.c -lm -o "$T/rowplan"
"$T/rowplan"
