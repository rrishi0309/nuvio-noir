# Build and install Nuvio Noir

Run these commands from the repository root. The examples use `~/origin-build` for tools, dependency sources, and intermediate files.

## Mac preview on Apple Silicon

Install Xcode Command Line Tools with `xcode-select --install` if `xcode-select -p` reports an error. With Homebrew installed, build a static SDL2 2.32.10 and run the app.

```bash
brew install python make
export ORIGIN_BUILD="$HOME/origin-build"
mkdir -p "$ORIGIN_BUILD/src" "$ORIGIN_BUILD/mac/build-sdl2"
(
  set -e
  cd "$ORIGIN_BUILD/src"
  curl -fL --retry 3 -o SDL2-2.32.10.tar.gz \
    https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
  echo '5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165  SDL2-2.32.10.tar.gz' | shasum -a 256 -c -
  tar -xzf SDL2-2.32.10.tar.gz
  cd "$ORIGIN_BUILD/mac/build-sdl2"
  "$ORIGIN_BUILD/src/SDL2-2.32.10/configure" \
    --prefix="$ORIGIN_BUILD/mac/sdl2" --disable-shared --enable-static
  gmake -j4
  gmake install
)

SB_SHOW=1 tools/build.sh mac --run
```

The binary is `build/mac/stremioorigin`. Close its window to quit. The preview renders with SDL2 and OpenGL and uses AVFoundation for playback.

## LG webOS ARMv7 package

On Apple Silicon macOS, install the dependencies below. On x86_64 Ubuntu, use Node.js 24 and install `build-essential cmake ninja-build patch xz-utils curl git python3 jq perl` with apt. The remaining commands work on both hosts.

```bash
# macOS only
brew install cmake ninja make node jq python
export PATH="$(brew --prefix make)/libexec/gnubin:$PATH"
```

```bash
export ORIGIN_BUILD="$HOME/origin-build"
export CARGO_HOME="$ORIGIN_BUILD/cargo" RUSTUP_HOME="$ORIGIN_BUILD/rustup"
export PATH="$CARGO_HOME/bin:$ORIGIN_BUILD/cli/node_modules/.bin:$PATH"
mkdir -p "$ORIGIN_BUILD/cli"

curl -fsSL https://sh.rustup.rs -o "$ORIGIN_BUILD/rustup-init.sh"
sh "$ORIGIN_BUILD/rustup-init.sh" -y --no-modify-path --profile minimal \
  --default-toolchain 1.95.0 --target armv7-unknown-linux-gnueabi
npm install --prefix "$ORIGIN_BUILD/cli" @webos-tools/cli@3.2.6

tools/setup-webos.sh
if [ "$(uname -s)" = Linux ]; then
  export ZIG="$ORIGIN_BUILD/zig-x86_64-linux-0.17.0/zig"
else
  export ZIG="$ORIGIN_BUILD/zig-aarch64-macos-0.17.0/zig"
fi

tools/build-engine.sh webos
tools/build-ffmpeg.sh webos
SB_RELEASE=1 tools/package.sh
```

The setup script verifies Zig 0.17.0 and the openlgtv Buildroot `2026.11-webos` SDK against pinned SHA-256 hashes. Both hosts use the same SDK sysroot. The engine uses libtorrent 2.0.12 and Boost 1.86.0. The converter uses FFmpeg 7.1.1 and libdovi 3.3.2. The build checks the ARM relocation tables, and the package script normalizes archive ownership and includes the libraries and their third-party license files.

For version 0.1.0 the package is `dist/io.github.rrishi0309.nuvionoir_0.1.0_arm.ipk`. The following command checks the three compiled ARM binaries together.

```bash
python3 tools/relocs-check.py \
  build/webos/stremioorigin build/webos/libsbengine.so build/webos/libsbdts.so
```

Both targets build without API keys. For a private build with your own keys, put `TMDB_API_KEY=...` and `TRAKT_CLIENT_ID=...` in `~/origin-build/keys.env` and keep that file out of Git. The build embeds any supplied keys in the binary, so use a key-free build when publishing artifacts.

## Install on an LG TV

### Developer Mode

1. Install **Developer Mode** from the LG Content Store and sign in with an LG developer account. Enable **Dev Mode Status** and let the TV restart.
2. Reopen Developer Mode, enable **Key Server**, and keep the TV's IP address and passphrase visible. Connect your computer to the same network. [LG Developer Mode instructions](https://webostv.developer.lge.com/develop/getting-started/developer-mode-app)
3. From the repository root, run the following with the webOS CLI installed as above. For a downloaded package, change `IPK` to its local path. Enter the passphrase at the `ares-novacom` prompt.

```bash
export PATH="$HOME/origin-build/cli/node_modules/.bin:$PATH"
IPK="dist/io.github.rrishi0309.nuvionoir_0.1.0_arm.ipk"
printf 'TV IP address: '
read -r TV_IP
ares-setup-device --add nuvio-tv \
  --info "host=$TV_IP" --info "port=9922" --info "username=prisoner"
ares-novacom --device nuvio-tv --getkey
ares-device --device nuvio-tv --system-info
ares-install --device nuvio-tv "$IPK"
ares-launch --device nuvio-tv io.github.rrishi0309.nuvionoir
```

Extend the session in the Developer Mode app before it expires to keep sideloaded apps installed.

### Homebrew Channel

After the first Pages deployment, open the Homebrew Channel on the TV. In **Settings → Repositories**, add `https://rrishi0309.github.io/nuvio-noir/apps.json`. Refresh the list, choose **Nuvio Noir**, and select **Install**. [webOS Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel)

## Build or publish a release

After building both native libraries, you can generate the installable package and the Homebrew Channel site locally.

```bash
tools/release.sh "$(jq -r .version pkg/appinfo.json)" dist/site
```

The site contains `apps.json`, `api/apps.json`, and `api/apps/io.github.rrishi0309.nuvionoir/manifest.json`, plus the icon, description, latest release manifest, and IPK. The app's update check and the Homebrew Channel use that same manifest and its SHA-256.

For the first published release, set **Settings → Pages → Build and deployment → Source** to **GitHub Actions**. Under **Settings → Environments → github-pages → Deployment branches and tags**, choose **Selected branches and tags** and add a **Tag** rule for `v*`. [GitHub Pages workflow setup](https://docs.github.com/en/pages/getting-started-with-github-pages/using-custom-workflows-with-github-pages)

The `webOS release` workflow publishes on a `v*` tag that matches `pkg/appinfo.json`, such as `v0.1.0` for version `0.1.0`. It attaches the IPK, a `.sha256` file, and `homebrew-channel.tar.gz` to the GitHub Release and deploys the site to Pages. A manual run on a branch produces a downloadable Actions artifact. A manual run on a matching release tag uses the publication path.
