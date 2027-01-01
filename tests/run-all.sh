#!/bin/bash
# Run the offline host suites and list any failures at the end. CI installs the host dependencies and builds the seek
# decoder and Starfish for the codec tests. SB_ASAN=1 enables sanitizer builds where supported.
# Run the web app comparison, macOS converter tests, Nuvio app test, real-data recommendations and Tizen TV tests separately.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"
export OUT="${OUT:-$ROOT/build}"; mkdir -p "$OUT"
TESTS="addons audiolang away best/early.sh best/first.sh best/lang.sh best/rank.sh best/tags.sh calendar catalog collections diag dialogue dts/patient.sh dts/sound.sh eporder fmtfacts fontlibs gfxnest gfxtiming guide httpd i18n interface keepalive layout livefind livewatch loadwatch luna mkvidx net nuvio p2p party pgs pictures playerflow playpolicy playtools presentation profiles rdpar realtime recs reltime resume search seekpreview seriesprefs settings stallwatch starfish stprof streamid streams subs tizen-alt tonight tvmix updinst upnext webos-ime webos-release webos-video"
failed=""
for t in $TESTS; do
  case " ${SKIP:-} " in *" $t "*) echo "== $t: skipped"; continue;; esac
  s="tests/$t/run.sh"; case "$t" in */*.sh) s="tests/$t";; esac
  echo "::group::$t"; echo "== $s"; start=$SECONDS
  if bash "$s"; then r=ok; else r=FAILED; failed="$failed $t"; fi
  echo "== $t: $r ($((SECONDS - start)) s)"; echo "::endgroup::"
done
if [ -n "$failed" ]; then echo "FAILED:$failed"; exit 1; fi
echo "ALL TESTS PASSED"
