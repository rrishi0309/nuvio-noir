# 0.4.0 offline validation

The tests use synthetic data. The native player stub supplies media facts. No account, live catalogue, debrid service or TV is required.

| Check | Result |
| --- | --- |
| macOS host tests | 28 of 28 suites passed |
| Ubuntu 24.04, GCC 14.2, ASan and UBSan | 28 of 28 suites passed with networking disabled outside the container |
| Changed portable C files, optimised GCC 14 and GLES2 | 42 of 42 compiled with warnings treated as errors |
| Native Mac and ARM webOS builds | Both passed with no compiler warnings |
| Native UI captures | 19 current scenes and eight matching earlier views, reviewed visually |
| Local package metadata | Two manifests through CLI packaging and local Homebrew Channel feed generation, four checks passed |

## Repeat from the source root

The build scripts use the existing Mac and webOS toolchains. The [capture recipe](DESIGN.md#reproduce-on-macos) includes the archived 0.3.0 comparison.

```sh
KEYS=/dev/null CPATH=/opt/homebrew/include bash tests/run-all.sh
KEYS=/dev/null tools/build.sh mac
KEYS=/dev/null tools/build.sh webos
KEYS=/dev/null python3 tools/shot-noir.py
```

The following checks use a local Ubuntu 24.04 image named `noir-release-tests:gcc14` with GCC 14, build tools, Python 3, SDL2, GLES, EGL, curl, OpenSSL and zlib development files. No image build or registry is required if it is already available. The first command maps both compiler names to GCC 14 for scripts that invoke the compiler directly. Leak detection is disabled as in CI. The second uses the generated webOS headers and compares the release work against the merged main revision. The desktop and SDK-specific webOS platform units are checked by their native builds. The Linux pass uses the system crash handler to avoid ARM32 register references on a different ABI.

```sh
docker run --rm --network none -e KEYS=/dev/null -e SB_ASAN=1 -e ASAN_OPTIONS=detect_leaks=0:abort_on_error=0 -e UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 -v "$PWD:/code:ro" noir-release-tests:gcc14 bash -ec 'mkdir -p /work /tmp/bin; ln -s /usr/bin/gcc-14 /tmp/bin/cc; ln -s /usr/bin/gcc-14 /tmp/bin/gcc; export CC=gcc-14 PATH=/tmp/bin:$PATH; cd /code; tar --exclude=./build --exclude=./.git -cf - . | tar -C /work -xf -; cd /work; cc --version; bash tests/run-all.sh'
docker run --rm --network none -e KEYS=/dev/null -v "$PWD:/code:ro" -w /code noir-release-tests:gcc14 bash -c 'status=0; for f in "$@"; do gcc-14 -std=c11 -O2 -D_GNU_SOURCE -DSB_GL_ES=1 -DSB_CRASH_TO_SYSTEM=1 -DSB_APP_ID=\"fixture\" -Isrc/platform/webos -include target.h -Isrc -Ithird_party/cjson -Ithird_party/webp -Ithird_party/stb -Ithird_party/qrcodegen -Ithird_party/crypto -Ithird_party/libass -Ithird_party/freetype/include -Ithird_party/harfbuzz/src -Ithird_party/fribidi/lib -Ithird_party/config/fribidi -Ibuild/webos -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Werror -c "$f" -o /tmp/unit.o || status=1; done; echo "$# translation units"; exit $status' check $(git diff --name-only dd18b2c3 -- src | grep '\.c$' | grep -vE 'platform/desktop|plat_webos.c')
```

The [manifest check](../../../tools/check-webos-acg.py) uses the installed CLI and an isolated temporary home. Both minimal packages contain the real ARM executable, icons and launch image. They omit optional libraries and unrelated assets. The script inspects each archived manifest and verifies the feed points to exactly that IPK by digest.

```sh
KEYS=/dev/null PATH="$HOME/origin-build/cli/node_modules/.bin:$PATH" /usr/bin/sandbox-exec -p '(version 1)(allow default)(deny network*)' python3 tools/check-webos-acg.py
```

The CLI warns that the current manifest omits `requiredACG`. It accepts the temporary `settings.query` and `systemconfig.query` candidate. These checks cover package contents and feed consistency only. Neither variant was installed. The tracked app manifest and release version are unchanged.

## Acceptance on the C6

1. **Installation and privacy.** Check Developer Mode and Homebrew Channel separately. Verify the effective permissions, capability queries, suspend, resume, screensaver, launch PIN, phone deletion, local logout and an expired diagnostic session. Never publish raw logs or account fixtures.
2. **Debrid.** Keep Debrid only enabled. Try a stale torrent resume at 302 s, Watch from the beginning, cast, retry, fallback and next episode with and without replacements. There should be no torrent engine start. Check both pickers, long press and cache marks. Verify distinct pack members and audio variants survive grouping.
3. **Latency and sound.** Compare cold Play, immediate Play during prefetch and a warmed title over repeated runs. The first-picture log splits source selection from loading until the player reports live video. It excludes earlier remote dispatch and cannot time physical scanout. Verify HTTP negotiation, bounded retries, a stalled request and first picture separately. Follow the [Dolby checks](../../DOLBY.md) on Direct and after audio changes. Only a compatible eARC passthrough setup should prefer TrueHD.
4. **Browsing.** Repeat five minutes of Home, Discover, detail and Back. Compare `[tmdb] wire` totals, endpoint categories, cache hits and joins with the earlier 1,063-request session. Record image requests separately. Confirm a poster rating costs no extra request. Try a long translated series, a weak recommendation history, an unsupported addon field, a profile switch and clearing search history. Some new labels fall back to English where translations are missing.
5. **Motion.** Enable `SB_PRESENT_LOG=1` for a run. Compare p50, p95 and p99 for swap intervals, drawing, swapping and pacing waits during idle, rapid input, a trailer, playback and return. Use EGL display timestamps when exposed. Without them, compare the estimates with a high-speed camera. Check 25 and 50 fps clips, then a quiet period and another rail sweep. Treat 60 Hz as a target only where actual presentations support it.
6. **Memory.** Track RSS, system headroom, pending pixels, eviction and repeated decoding across a long browse, playback and return. Compare with the 153–218 MB session and roughly 400 MB free. Watch for lost artwork and delayed uploads on reversals. The picture allowance does not measure total process memory.

Before distribution, check the artwork credit requirements in the [TMDB FAQ](https://developer.themoviedb.org/docs/faq). About includes the acknowledgment. The approved provider logo still needs a branding review.
