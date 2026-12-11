#!/bin/bash
# tests/strip/run.sh: the pill strip's scrolling maths (ui/strip.h), as the board and Noir's rows use it
set -euo pipefail
cd "$(dirname "$0")/../.."
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cc -std=c11 -Wall -Wextra -O1 -Isrc tests/strip/strip_test.c -lm -o "$T/strip"
"$T/strip"
