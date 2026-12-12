# Build and install Nuvio Noir

Run commands from the repository root. Toolchains and dependency sources live in `~/origin-build` by default. Set `ORIGIN_BUILD` to choose a different location.

## Mac preview

On Apple Silicon, install Xcode Command Line Tools and build SDL2 2.32.10 as a static library. The preview uses OpenGL and AVFoundation.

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

The preview binary is `build/desktop/stremioorigin`. Use arrow keys and Enter as the remote, and Escape for Back.

## webOS ARMv7 package

On a Mac, install `cmake`, `ninja`, `make`, `node`, `jq` and `python` with Homebrew. Put GNU Make on your path before building the converter:

```bash
export PATH="$(brew --prefix make)/libexec/gnubin:$PATH"
```

On Ubuntu, use Node.js 24 and install `build-essential cmake ninja-build patch xz-utils curl git python3 jq perl`. Install Rust 1.95.0 with the `armv7-unknown-linux-gnueabi` target and install the webOS CLI:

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

The package and its digest are in `dist/`. The IPK contains the compiled engine and converter from this checkout. To build only the app, run `tools/build.sh webos`.

Rebuild the converter with the app when the converter API changes. For a local playback check on a Mac, run `tools/build-ffmpeg.sh mac`, then `bash tests/dts/compat.sh` and `bash tests/dts/cmaf.sh`. These checks generate short test files and require FFmpeg with libx264, libx265 and libopus, ffprobe and Python 3.

### Nuvio account configuration

For a private build, place `NUVIO_SUPABASE_URL` and `NUVIO_SUPABASE_ANON_KEY` for Nuvio's account service in `~/origin-build/keys.env` or point `KEYS` to your private config file. The base also accepts `NUVIO_SUPABASE_FALLBACK_URL` and `DEVICE_LOGIN_WEB_BASE_URL` for Nuvio's fallback project and QR page. Only use configuration supplied for Nuvio's own projects. Keep keys, sessions and TV details outside Git. Keys in a private build are embedded in its binary.

Use `KEYS=/dev/null` with `tools/build.sh` or `packaging/webos/pack.sh` for a key-free build. `tools/release.sh` builds with only the four Nuvio sign-in names from the file named by `RELEASE_KEYS` and drops every other key; `NO_NUVIO=1` makes a package without Nuvio sign-in. The release workflow reads that file from the repository secret `NUVIO_KEYS_ENV`.

## Developer Mode

1. Install **Developer Mode** from the LG Content Store. Sign in with an LG developer account, enable **Dev Mode Status** and restart the TV.
2. Reopen Developer Mode, enable **Key Server**, and keep the TV's IP address and passphrase visible. Connect your computer to the same network. [LG Developer Mode guide](https://webostv.developer.lge.com/develop/getting-started/developer-mode-app)
3. Run the following with the webOS CLI on your path. For a downloaded IPK, point `IPK` to that file.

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

After building the two native libraries, run `RELEASE_KEYS=~/origin-build/keys.env tools/release.sh "$(cat VERSION)"` to make the release package in `dist/release/` and the Homebrew Channel feed in `dist/site/`. The feed and in-app updater read the same manifest and SHA-256. To publish, write `docs/releases/<version>.md` (it becomes the GitHub release notes), move the previous entry in `assets/whatsnew.json` into its `releases` list, add the new version and items at the top level, then update `VERSION` and `packaging/webos/appinfo.json`. Push a `v<version>` tag to start the release workflow.

The release workflow checks that the tag and webOS appinfo match `VERSION`. It attaches the IPK and digest to the GitHub Release, then deploys the feed to GitHub Pages. The webOS CLI can warn about `requiredACG`. Noir uses the base native manifest permissions and targets sideloading on webOS 26. [LG Access Control Group guide](https://webostv.developer.lge.com/develop/guides/acg-guide) The repository's Pages source is GitHub Actions, with the `github-pages` environment allowing `v*` tags.

## Tests

Run `SB_ASAN=1 bash tests/run-all.sh` on Ubuntu or macOS with a C compiler, Python 3, SDL2 headers, libcurl and zlib. Ensure `sdl2-config` and `curl-config` are on the path. On macOS the full suite runs with Homebrew SDL2. Use `tools/format.sh` for C formatting with clang-format 19.1.7.
