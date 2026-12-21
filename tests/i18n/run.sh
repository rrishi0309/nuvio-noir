#!/bin/bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
OUT="${OUT:-$ROOT/build}"
mkdir -p "$OUT"
fixture="$(mktemp -d "$OUT/locale.XXXXXX")"
trap 'rm -rf "$fixture"' EXIT
mkdir "$fixture/i18n"
printf '%s\n' '{"Home":"Inicio"}' > "$fixture/i18n/pt.json"
printf '%s\n' '{"Home":"Brasil"}' > "$fixture/i18n/pt-BR.json"
printf '%s\n' '{"Home":"Arabic"}' > "$fixture/i18n/ar.json"
read -r -a sdl_flags <<< "$(sdl2-config --cflags)"
case "$(uname -s)" in
  Darwin) flags=("-Wl,-dead_strip" -DSYS_gettid=SYS_getpid -Wno-deprecated-declarations) ;;
  *) flags=("-Wl,--gc-sections") ;;
esac
"${CC:-cc}" -std=c11 -D_GNU_SOURCE -DSB_WEBOS=1 -Wall -Wextra -g -O1 -ffunction-sections -fdata-sections \
  ${SB_ASAN:+-fsanitize=address,undefined} -I"$ROOT/tests/i18n" -I"$ROOT/src" -I"$ROOT/third_party/cjson" \
  "${sdl_flags[@]}" -I"$(sdl2-config --prefix)/include" "$ROOT/tests/i18n/locale_test.c" \
  "$ROOT/src/core/i18n.c" "$ROOT/src/core/recs.c" "$ROOT/third_party/cjson/cJSON.c" "${flags[@]}" -pthread -lm -o "$OUT/locale_test"
for scenario in keyboard early late manual switch saved same invalid absent unsupported migrate-pt migrate-br migrate-timeout; do
  "$OUT/locale_test" "$fixture" "$scenario"
done
# Every string the TV shows has a translation, with the same placeholders.
python3 "$ROOT/tests/i18n/coverage.py"
