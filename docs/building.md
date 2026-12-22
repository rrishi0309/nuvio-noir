# Build and install Nuvio Noir

Run these commands from the repository root. The build scripts look for toolchains and dependency sources in `~/origin-build`. Set `ORIGIN_BUILD` to use a different directory.

## Mac preview

The Mac preview uses OpenGL and AVFoundation. On Apple Silicon, install the Xcode Command Line Tools and build SDL2 2.32.10 as a static library.

```bash
xcode-select --install
brew install make python
export ORIGIN_BUILD="$HOME/origin-build"
mkdir -p "$ORIGIN_BUILD/src" "$ORIGIN_BUILD/mac/build-sdl2"
(
  cd "$ORIGIN_BUILD/src"
  curl -fLO https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
  echo '5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  SDL2-2.32.10.tar.gz' | shasum -a 256 -c -
  tar -xzf SDL2-2.32.10.tar.gz
  cd "$ORIGIN_BUILD/mac/build-sdl2"
  "$ORIGIN_BUILD/src/SDL2-2.32.10/configure" --prefix="$ORIGIN_BUILD/mac/sdl2" --disable-shared --enable-static
  gmake -j4
  gmake install
)
SB_SHOW=1 tools/build.sh mac --run
```

The preview runs from `build/desktop/stremioorigin`. Use the arrow keys to move, Enter to select and Escape to go back.

To test Starfish on a Mac, run `bash tools/build-starfish.sh desktop build/desktop`, then `bash tests/starfish/run.sh`. With FFmpeg on your path, the suite generates real Matroska clips. A test double stands in for LG firmware.

The Gemini phone page runs offline. Regular builds use the checked-in JavaScript. If you change `tools/phone/gemini.js`, run `bash tools/phone/bundle.sh` with npm installed. With Node available, `bash tests/httpd/run.sh` checks that the TV can read a submission from the bundled script.

To test thumbnails on a Mac, run `bash tools/build-seek-preview.sh desktop build/desktop` and restart the preview. The **Seek previews** switch appears under Playback when the decoder is beside the executable. With FFmpeg on your path, run `bash tests/seekpreview/run.sh build/desktop/libseekpreview.dylib` to test H.264 and HEVC clips.

## webOS ARMv7 package

On an Apple Silicon Mac, use Homebrew to install `cmake`, `ninja`, `make`, `node`, `jq` and `python`. Put GNU Make first on your path before building the converter.

```bash
export PATH="$(brew --prefix make)/libexec/gnubin:$PATH"
```

On x86-64 Ubuntu, use Node.js 24 and install `build-essential cmake ninja-build patch xz-utils curl git python3 jq perl`.

On either system, make sure rustup is on your path. These commands install Rust 1.95.0 with the `armv7-unknown-linux-gnueabi` target, the webOS CLI, the cross compiler and the SDK. They then build the native libraries and package the app.

```bash
export ORIGIN_BUILD="$HOME/origin-build"
mkdir -p "$ORIGIN_BUILD/src" "$ORIGIN_BUILD/cli"
rustup toolchain install 1.95.0 --profile minimal --target armv7-unknown-linux-gnueabi
export RUSTUP_TOOLCHAIN=1.95.0
npm install --prefix "$ORIGIN_BUILD/cli" @webos-tools/cli@3.2.6
export PATH="$ORIGIN_BUILD/cli/node_modules/.bin:$PATH"

bash tools/ci/setup.sh zig webos-sdk
case "$(uname -s)-$(uname -m)" in
  Darwin-arm64) export ZIG="$ORIGIN_BUILD/zig-aarch64-macos-0.17.0/zig" ;;
  Linux-x86_64) export ZIG="$ORIGIN_BUILD/zig-x86_64-linux-0.17.0/zig" ;;
esac
tools/build-engine.sh webos
tools/build-ffmpeg.sh webos
bash packaging/webos/pack.sh
```

You'll find the IPK and its SHA-256 checksum in `dist/`. The packager includes the engine and converter you built from this checkout. It also builds separate FFmpeg libraries for seek previews and the experimental Starfish reader. The first build downloads and verifies the source archive. Run `tools/build.sh webos` to build just the app. If the converter API changes, rebuild the converter along with the app.

For 0.6.3, rebuild both native components before packaging. The Dolby Vision fallback check is in the converter and the torrent buffering change is in the engine.

To check playback on a Mac, run `tools/build-ffmpeg.sh mac`, then `bash tests/dts/compat.sh` and `bash tests/dts/cmaf.sh`. The tests generate short clips. They need FFmpeg with libx264, libx265 and libopus, plus ffprobe and Python 3.

### Nuvio account configuration

To enable Nuvio sign-in for a private build, set `NUVIO_SUPABASE_URL` and `NUVIO_SUPABASE_ANON_KEY` in `~/origin-build/keys.env`, or point `KEYS` to your own private file. Use `NUVIO_SUPABASE_FALLBACK_URL` for the fallback project and `DEVICE_LOGIN_WEB_BASE_URL` for the QR sign-in page if needed.

Use only settings supplied for Nuvio's own projects. **Any keys you include end up in the binary.** Keep keys, sessions and TV details out of Git. To build without embedded keys, set `KEYS=/dev/null` when running `tools/build.sh` or `packaging/webos/pack.sh`.

For releases, `tools/release.sh` reads the file named by `RELEASE_KEYS`. It keeps only the four Nuvio sign-in settings above and drops all other keys. Set `NO_NUVIO=1` to package the app without Nuvio sign-in. The release workflow creates the settings file from the `NUVIO_KEYS_ENV` repository secret.

## Developer Mode

1. Install **Developer Mode** from the LG Content Store. Sign in with an LG developer account, enable **Dev Mode Status** and restart the TV.
2. Reopen Developer Mode and enable **Key Server**. Leave the TV's IP address and passphrase on screen. Connect your computer to the same network. See [LG's Developer Mode guide](https://webostv.developer.lge.com/develop/getting-started/developer-mode-app) for help.
3. If you downloaded an IPK, check its SHA-256 against the release checksum and set `IPK` to that file on the first line below.
4. With the webOS CLI on your path, run these commands to pair with the TV, install the app and launch it. Enter the TV passphrase when prompted.

```bash
IPK="dist/io.github.rrishi0309.nuvionoir_$(cat VERSION)_arm.ipk"
printf 'TV IP address: '
read -r TV_IP
ares-setup-device --add nuvio-tv --info "host=$TV_IP" --info "port=9922" --info "username=prisoner"
ares-novacom --device nuvio-tv --getkey
ares-install --device nuvio-tv "$IPK"
ares-launch --device nuvio-tv io.github.rrishi0309.nuvionoir
```

## Releases

1. Write the GitHub release notes in `docs/releases/<version>.md`.
2. In `assets/whatsnew.json`, move the previous entry into the `releases` list and put the new version and items at the top level.
3. Update `VERSION` and `packaging/webos/appinfo.json` to the same version.

For a local release package, build both native libraries, then run `RELEASE_KEYS=~/origin-build/keys.env tools/release.sh "$(cat VERSION)"`. The script writes the release package to `dist/release/` and the Homebrew Channel feed to `dist/site/`. The feed and the in-app updater use the same manifest and SHA-256 checksum.

Push a `v<version>` tag to publish. The workflow checks that the tag and webOS app version match `VERSION`, attaches the IPK and checksum to the GitHub Release, then deploys the feed to GitHub Pages. This repository uses GitHub Actions as its Pages source and allows `v*` tags in the `github-pages` environment.

CI runs on pull requests and pushes to `main`. The `webos` job on `main` prepares the engine, audio converter, seek decoder and Starfish demuxer for release tags. Each library has its own cache key. If you add a build input, include it in the matching `hashFiles` list under `.github/actions/`.

After a library changes, let the `webos` job on `main` finish before tagging to reuse its build. Tagging sooner still works. The release job builds any missing libraries and always rebuilds the app and packages the IPK.

The webOS CLI may warn about a missing `requiredACG` field. Noir keeps the base app's native manifest permissions for sideloading on webOS 26. See [LG's Access Control Group guide](https://webostv.developer.lge.com/develop/guides/acg-guide) for details.

## Tests

On Ubuntu or macOS, install a C compiler, Python 3, SDL2 headers, libcurl and zlib. On macOS, use Homebrew SDL2 for the full suite. Make sure `sdl2-config` and `curl-config` are on your path, then run `SB_ASAN=1 bash tests/run-all.sh`.

LG's [webOS TV Simulator](https://webostv.developer.lge.com/develop/tools/simulator-introduction) only runs web apps. Noir is a native ARM app. For a quick check of source selection, audio fallback and the in-player picker, run these offline tests from the project root.

```bash
(
  export KEYS=/dev/null SB_ASAN=1
  for test in streams/run fmtfacts/run best/rank best/early dts/sound webos-video/run; do
    bash "tests/$test.sh" || exit 1
  done
)
```

After packaging, `ares-package -i "$IPK"` reads the app ID, architecture and version without installing anything. Use `ares-setup-device --list` to check for a paired TV. A physical TV and the intended sound output are still needed to verify Dolby Vision and Atmos.

To format C code, use `tools/format.sh` with clang-format 19.1.7.
