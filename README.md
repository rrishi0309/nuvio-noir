<p align="center"><img src="assets/icon.png" width="96" alt="Nuvio Noir"></p>

# Nuvio Noir

Nuvio Noir is a native LG webOS app for watching movies and shows with your Nuvio or Stremio account. Sign in, pick a profile and open a title to see what your addons find. Noir doesn’t come with any movies or shows, so you’ll need your own addons and sources.

[Download the latest release](https://github.com/rrishi0309/nuvio-noir/releases/latest) · [Check your TV](docs/compatibility.md) · [What’s new in 0.8.1](docs/releases/0.8.1.md) · [Ask a question](https://github.com/rrishi0309/nuvio-noir/discussions)

| Discover | Movie details |
| :---: | :---: |
| [![Discover with movie posters and the Filters button selected](docs/shots/noir/discover.png)](docs/shots/noir/discover.png) | [![Ray Gunn details with the cast, audio format and playback controls](docs/shots/noir/movie.png)](docs/shots/noir/movie.png) |

Screenshots from the Mac preview, signed in to Nuvio.

## Install on an LG TV

LG OLED and LCD TVs use the same ARM package. Noir checks the TV’s display and sound settings automatically. [Origin](https://github.com/betterstremio/origin/blob/main/docs/compatibility.md) targets webOS 3 and up. Check the [compatibility guide](docs/compatibility.md) to see which versions people have tried with Noir.

### Homebrew Channel

1. Open **Settings → Repositories** in [Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel).
2. Add `https://rrishi0309.github.io/nuvio-noir/apps.json`.
3. Refresh the list and install **Nuvio Noir**.

### Developer Mode

Download the file ending in `_arm.ipk` from [Releases](https://github.com/rrishi0309/nuvio-noir/releases/latest). Follow the [Developer Mode guide](docs/building.md#developer-mode) to pair your TV and install the file with `ares-install`. The app ID is `io.github.rrishi0309.nuvionoir`.

### First launch

Open **Nuvio** on the TV’s Home screen. Scan the QR code with your phone or sign in with your email and password. If you use Stremio, switch to **Stremio** on the same screen before signing in.

<details>
<summary>Opening Noir by voice</summary>

Hold the Magic Remote’s voice button and say **“Open Nuvio”**. With [hands-free control](https://www.lg.com/us/support/help-library/how-to-change-the-wakeup-word-on-your-lg-tv-CT10000018-20155410111858) enabled, try **“Hi LG, open Nuvio”**. For versions before 0.4.4, use **“Open Nuvio Noir”** to match the older tile.

LG handles [voice commands](https://www.lg.com/uk/lg-experience/lg-lab/magic-remote-user-guide/). If it opens a different app, select the tile on Home.

</details>

## Using the remote

Press **Green** while browsing to search. Hold **OK** on a movie or an episode in Continue Watching and pick **Choose source** to see the files your addons found.

These are the default buttons during playback. You can change them in **Settings → Playback**.

| Button | Default action |
| --- | --- |
| Red | Replay the last ten seconds with captions |
| Green | Turn subtitles on or off |
| Yellow | Save the scene |
| Blue | Open the sleep timer |

Missed a line? Open **More → Search dialogue** to find it in the subtitles. **More → Saved scenes** takes you back to your bookmarks.

The [remote guide](docs/using-noir.md) covers voice search, pointer settings, the release calendar and Live TV. See the [changelog](CHANGELOG.md) for earlier releases.

## Choosing a source

**Best for this TV** uses the formats your TV reports, your sound output and your preferences. **May buffer** means the file’s estimated bitrate is close to your last speed test result. A smaller file can still have the same picture quality if it has fewer soundtracks.

During playback, open **Sources** to switch files at your current position. If you switch to a different cut of the film, the same scene may start a few minutes earlier or later.

[Sorting, filtering and release groups](docs/using-noir.md#choosing-a-source)

## Picture and sound

Open **Audio** during playback to see what webOS reports for the current track. A file can have Atmos in one language and stereo in another. [How to check Dolby Vision and Atmos](docs/DOLBY.md)

If only Noir goes silent, try **Audio → Restart playback here**. It keeps your place and track choices. If an SDR MKV stutters, turn off [Starfish playback](docs/compatibility.md#starfish-playback) under **Settings → Playback** and reopen the file to try the usual LG player.

Noir remembers audio and subtitle choices for each series, including when you turn subtitles off. You can clear those choices under **Settings → Preferences**. [More playback settings](docs/using-noir.md#picture-and-sound)

## Contribute

Found a bug? [Tell us how to reproduce it](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml). Include the app version, LG model and webOS version. **Settings → About → This TV** can help you [find the model and software details](docs/compatibility.md#reporting-your-setup). For a remote problem, include the screen where you started and the buttons you pressed.

You can also [request a feature](https://github.com/rrishi0309/nuvio-noir/issues/new?template=feature_request.yml), join [Discussions](https://github.com/rrishi0309/nuvio-noir/discussions) or pick something from the [roadmap](docs/ROADMAP.md). The [contributor guide](CONTRIBUTING.md) covers forks, pull requests and tests you can run without a TV or an account.

## Building

Rishi built Noir on [Better Stremio / Origin](https://github.com/betterstremio/origin) 3.1.0. The interface is written in C with SDL2 and GLES2. The TV handles playback.

Release builds include the public server address and app key used by Nuvio’s own apps. You supply any personal TMDB or Trakt keys. [How sign-in is configured](docs/building.md#nuvio-account-configuration)

The Mac preview uses SDL2 and OpenGL. After [building SDL2](docs/building.md#mac-preview), run `KEYS=/dev/null SB_SHOW=1 tools/build.sh mac --run`.

The TV build uses Zig and the openlgtv SDK. Run `tools/build.sh webos` to build the app, then `bash packaging/webos/pack.sh` to package it with the native engine and converter. The [build guide](docs/building.md) covers the dependencies and release process.

GitHub Actions runs the host tests and webOS build on branch pushes and pull requests. Pushing a matching `v*` tag publishes the IPK to GitHub Releases and the Homebrew Channel feed to GitHub Pages.

## Privacy

Your settings, session, logs and crash reports stay on the device. Noir has no analytics, crash uploader or developer log relay. **Report a problem** opens GitHub. You decide what to include.

To read a log on your phone, open **Settings → About → Share logs** and scan the QR code. The TV serves a scrubbed copy over local HTTP for 15 minutes. **This TV** has its own report and a separate 15-minute link. [Remote diagnostics](docs/DIAGNOSTICS.md) is off by default. If you turn it on, the feed and watcher run on your home network.

Services you use can see your IP address. Most requests, including update checks, also include the app version and platform in the User-Agent. You can turn off automatic checks under **Settings → About → Check for updates automatically**. See [Privacy](docs/privacy.md) for details about account sync, casting and phone links.

<details>
<summary>Which services does Noir contact?</summary>

| Hosts | What they're used for |
| --- | --- |
| `rrishi0309.github.io`, `api.github.com`, `github.com` and GitHub download hosts such as `release-assets.githubusercontent.com` | Checking the update manifest and release listings, downloading an update you request and opening the bug report form. |
| `nuvio.tv` and the Nuvio Supabase hosts configured for the build, including an optional fallback | Phone sign-in, sessions, profiles, avatars, addons, library, progress and optional Watch Together rooms over Nuvio Realtime. The QR request includes the device's display name and type. Nuvio can supply other avatar URLs. |
| `generativelanguage.googleapis.com` | Optional episode recaps and character notes when you ask Gemini. |
| `api.strem.io`, `link.stremio.com` | Stremio sign-in by QR or email, sessions, addons, library and progress. |
| `v3-cinemeta.strem.io`, `images.metahub.space`, `episodes.metahub.space` | Catalogues, title and episode details, artwork and trailer links. |
| `api.themoviedb.org`, `image.tmdb.org`, `www.themoviedb.org` | With a TMDB key, Noir checks the key and requests metadata, art, ratings and recommendations. The website has instructions for getting a key. |
| `api.trakt.tv`, `trakt.tv` | Client ID validation, ratings and reviews if you provide an ID. The website opens when you choose to get one. |
| `api.jolpi.ca` | Formula 1 schedules when you open **Live TV → Sport → Formula 1**. |
| `v3.sg.media-imdb.com`, `api.graphql.imdb.com` | Search suggestions, artwork and trailers. IMDb can also supply other image URLs. |
| `query.wikidata.org`, `en.wikipedia.org`, `upload.wikimedia.org` | Ratings, cast details and photos. |
| `graphql.anilist.co`, `kitsu.io`, `anime-kitsu.strem.fun`, `arm.haglund.dev` | Anime catalogues, metadata and matching IDs across services. |
| `api.tiffara.com`, `api.aniskip.com`, `api.introdb.app`, `api.theintrodb.org` | Parental guidance, intro markers and recap markers. |
| `opensubtitles-v3.strem.io` | Subtitle lookup and sync. Requests can include the title ID, file size and a hash of the first and last 64 KB. |
| `www.youtube.com`, `pipedapi.kavin.rocks`, `api.piped.private.coffee`, `pipedapi.reallyaweso.me`, `pipedapi.ducks.party`, `pipedapi.adminforge.de` | Trailers, previews and playback. These services can return other media URLs. |
| `speed.cloudflare.com`, `cloudflare-dns.com`, `dns.google` | Optional bandwidth test for choosing a stream, and DNS fallback for TMDB and Trakt. |
| `dht.libtorrent.org`, `tracker.opentrackr.org`, `open.demonii.com`, `open.stealth.si`, `tracker.torrent.eu.org`, `exodus.desync.com`, `explodie.org`, `tracker.dler.org`, `opentracker.io`, `tracker.tiny-vps.com`, `tracker.theoks.net`, `tracker1.bt.moack.co.kr`, `tracker.tamersunion.org` | BitTorrent discovery and the engine's configured trackers. The HTTPS tracker requires OpenSSL. During P2P playback, the app can contact other trackers and peers and upload pieces to peers. |
| Hosts chosen by your addons or services, including debrid, media, subtitle, artwork and redirect hosts | Search, browsing and playback. An addon can supply stream headers. The hosts depend on your setup and what you watch. |

</details>

## Credits

[Better Stremio / Origin](https://github.com/betterstremio/origin) is the work of nesgarbo and the [Origin contributors](https://github.com/betterstremio/origin/graphs/contributors). Origin builds on the native [Stremio Origin](https://github.com/stremio-origin/webos) app and the [Samsung backend](https://github.com/stremio-origin/tizen).

Watch Together adapts [Better Stremio’s room support](https://github.com/betterstremio/origin/pull/329). The [webOS fork by kbarni05](https://github.com/kbarni05/webos) inspired replay with captions, dialogue search and saved scenes.

[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy) contributed ideas for webOS playback and the legacy Tizen host. The account and collections design comes from [NuvioTVSmart](https://github.com/NuvioMedia/NuvioTVSmart).

[Nuvio Engine](https://github.com/NuvioMedia/nuvio-engine), libtorrent and Boost handle P2P. FFmpeg and libdovi handle audio conversion, remuxing and Dolby Vision. See the [native library notices](third_party/licenses/README.txt) and the [Rust dependencies included with libdovi](third_party/licenses/dovi).

The interface uses SDL2, FreeType, HarfBuzz, FriBidi, libass, libwebp, zlib, cJSON, stb and qrcodegen. Thanks to the authors of Onest, Atkinson Hyperlegible, Noto Sans Arabic and Unicode CLDR, to Kenney for [Interface Sounds](https://kenney.nl/assets/interface-sounds), and to rdev for [liquid-glass-react](https://github.com/rdev/liquid-glass-react), which the glass effects draw on. [Font notices](assets/fonts)

Networking and cryptography use curl, platform TLS or Mbed TLS and OpenSSL, crypto-algorithms and micro-ecc. Other targets use AndroidX Media3 / ExoPlayer and AndroidX Annotation, mpv, ANGLE, MinGW-w64 and winpthreads, and the Vulkan loader. The Apple TV port also links libplacebo, MoltenVK and their dependencies. [Complete library notices](third_party/licenses/README.txt)

Nuvio Noir is an independent, unofficial project. Nuvio, Stremio, Dolby Vision, Dolby Atmos and LG are trademarks of their owners.

## License

Nuvio Noir is open source under [GPL-3.0](LICENSE). The [third-party notices](third_party/licenses/README.txt) cover the libraries that ship with it.
