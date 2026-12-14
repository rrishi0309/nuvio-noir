<p align="center"><img src="docs/logo-pill.png" width="160" alt="Nuvio Noir icon: a cobalt glass N"></p>

# Nuvio Noir

**Built by Rishi Ramesh.**

A native media app for LG webOS, based on Better Stremio / Origin 3.1.0. It combines Origin's C, SDL2 and GLES2 interface with Nuvio account sign-in and playback work aimed at Dolby Vision and Dolby Atmos on the LG C6 with LG FlexConnect speakers. The TV's own media pipeline handles playback. Picture and audio behavior on the C6 still needs on-device verification. [C6 capabilities and what to measure](docs/C6-CAPABILITIES.md)

Bring your own Nuvio or Stremio account, addons and media sources. Nuvio Noir ships without content.

## Install on an LG TV

- **Homebrew Channel:** Open **Settings → Repositories**, add `https://rrishi0309.github.io/nuvio-noir/apps.json`, refresh, and install **Nuvio Noir**. [Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel)
- **Developer Mode:** Download the ARM IPK, pair the TV with the webOS CLI, then install it with `ares-install`. The app ID is `io.github.rrishi0309.nuvionoir`. [Releases](https://github.com/rrishi0309/nuvio-noir/releases) · [Developer Mode instructions](docs/building.md#developer-mode)

Releases include Nuvio sign-in: the app opens on Nuvio and offers phone or QR sign-in, with Stremio as the second choice. The release carries only Nuvio's public sign-in settings, the same server address and app key that Nuvio's own apps ship. No personal keys, such as TMDB or Trakt, are built into a release. [Build configuration](docs/building.md#nuvio-account-configuration)

## Remote shortcuts

- In **Settings → About**, press Up from the first option to reach **What’s new**. Use Up, Down or the wheel to read current and earlier releases. Channel Up and Channel Down move a page at a time.
- Press **Blue** on an addon shelf to browse it. In the catalogue or Discover, press **Blue** from any row to open Filters. Back discards pending changes and keeps your selection. The Mac preview maps Blue to F4.
- In a show's episode row, press the arrow again at either end to cross into the adjacent season. Holding the arrow stops at the boundary.

## Contribute

Nuvio Noir is open source under [GPL-3.0](LICENSE). You can report a problem, suggest a feature, test a change on your TV or send a pull request. The host tests run without a TV or an account.

[Contributor guide](CONTRIBUTING.md) · [Roadmap](docs/ROADMAP.md) · [Report a bug](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml) · [Request a feature](https://github.com/rrishi0309/nuvio-noir/issues/new?template=feature_request.yml) · [Discussions](https://github.com/rrishi0309/nuvio-noir/discussions)

## Building

Run `KEYS=/dev/null SB_SHOW=1 tools/build.sh mac --run` for the Mac preview. Run `tools/build.sh webos` for the TV binary and `bash packaging/webos/pack.sh` to stage it with the native engine and converter. The Mac preview requires SDL2 and OpenGL. The TV build uses Zig and the openlgtv SDK. GitHub Actions runs the host tests and webOS build on branch pushes and pull requests. A matching `v*` tag publishes the IPK to GitHub Releases and the feed to Pages. [Build and release instructions](docs/building.md)

## Privacy

Nuvio Noir has no analytics, crash uploader or developer log relay. **Settings → About → Share logs** saves a scrubbed snapshot and shows a QR code for a local HTTP page that expires after 15 minutes. **This TV** keeps its own report and offers a separate 15-minute phone link. Your settings, account session and logs are stored on your device. Opening **Report a problem** takes you to GitHub Issues. You choose what to submit.

**Remote diagnostics** is off by default. If enabled, the time-limited feed and watcher stay on your home network. [Remote diagnostics guide](docs/DIAGNOSTICS.md)

Requests reveal your IP address to the recipient. Most app requests also identify the version and platform in the User-Agent. Which services receive requests depends on the features you use:

| External hosts | Why the app contacts them |
| --- | --- |
| `rrishi0309.github.io`, `api.github.com`, `github.com` and GitHub's release asset redirects such as `release-assets.githubusercontent.com` | Check the release manifest and GitHub release listings, or download an update when requested. **Report a problem** opens a plain GitHub URL. |
| `nuvio.tv` and the primary and optional fallback Nuvio Supabase hosts configured in a private build | Phone sign-in, session and profile operations, avatars, addons, library and playback progress. A QR request sends the device display name and type to Nuvio. The account service may supply additional avatar URLs. |
| `api.strem.io`, `link.stremio.com` | Stremio QR and email sign-in, session, addons, library and playback progress. |
| `v3-cinemeta.strem.io`, `images.metahub.space`, `episodes.metahub.space` | Catalogues, title and episode details, cover art and trailer references. |
| `api.themoviedb.org`, `image.tmdb.org`, `www.themoviedb.org` | Metadata, artwork, ratings, recommendations and key validation when a TMDB key is configured. The website link opens the key instructions. |
| `api.trakt.tv`, `trakt.tv` | Ratings, reviews and validation if you provide a Trakt client ID. The website link opens when you choose to obtain an ID. |
| `v3.sg.media-imdb.com`, `api.graphql.imdb.com` | Search suggestions, artwork and trailer lookup. Artwork can come from IMDb-supplied image URLs. |
| `query.wikidata.org`, `en.wikipedia.org`, `upload.wikimedia.org` | Ratings and cast information or pictures. |
| `graphql.anilist.co`, `kitsu.io`, `anime-kitsu.strem.fun`, `arm.haglund.dev` | Anime catalogues, metadata and ID mapping. |
| `api.tiffara.com`, `api.aniskip.com`, `api.introdb.app`, `api.theintrodb.org` | Parental guidance and intro or recap markers. |
| `opensubtitles-v3.strem.io` | Built-in subtitle lookup and sync. A lookup can use the title ID, file size and a hash of the first and last 64 KB. |
| `www.youtube.com`, `pipedapi.kavin.rocks`, `api.piped.private.coffee`, `pipedapi.reallyaweso.me`, `pipedapi.ducks.party`, `pipedapi.adminforge.de` | Trailer lookups, previews and playback. These services can supply additional media URLs. |
| `speed.cloudflare.com`, `cloudflare-dns.com`, `dns.google` | Optional stream-selection bandwidth test and DNS fallback for TMDB and Trakt. |
| `dht.libtorrent.org`, `tracker.opentrackr.org`, `open.demonii.com`, `open.stealth.si`, `tracker.torrent.eu.org`, `exodus.desync.com`, `explodie.org`, `tracker.dler.org`, `opentracker.io`, `tracker.tiny-vps.com`, `tracker.theoks.net`, `tracker1.bt.moack.co.kr`, `tracker.tamersunion.org` | BitTorrent bootstrap and the engine's configured tracker list when using P2P. The HTTPS tracker requires a build with OpenSSL. P2P reaches other trackers and peers and can upload pieces to them during playback. |
| Addon, debrid, media, subtitle, artwork and redirect hosts supplied by your addons or selected services | Search, catalogue requests and playback. An addon can provide stream headers. These hosts vary with your setup and what you watch. |

The automatic update check sends version and platform information. Turn it off in **Settings → About → Check for updates automatically**. [More about local network features and platform behavior](docs/privacy.md)

## Credits

- [Better Stremio / Origin](https://github.com/betterstremio/origin), by nesgarbo and the Origin contributors. [Upstream history](https://github.com/betterstremio/origin/graphs/contributors)
- [Stremio Origin](https://github.com/stremio-origin/webos) and [Stremio Origin for Samsung](https://github.com/stremio-origin/tizen), whose native app and Samsung backend Origin builds on.
- [Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy) for webOS playback ideas and the legacy Tizen host, and [NuvioTVSmart](https://github.com/NuvioMedia/NuvioTVSmart) for the account and collections design.
- [Nuvio Engine](https://github.com/NuvioMedia/nuvio-engine), libtorrent and Boost for P2P. FFmpeg and libdovi provide audio conversion, remuxing and Dolby Vision handling. The libdovi dependency notices list the Rust libraries included in the converter. [Native library notices](third_party/licenses/README.txt) · [libdovi dependency notices](third_party/licenses/dovi)
- SDL2, FreeType, HarfBuzz, FriBidi, libass, libwebp, zlib, cJSON, stb and qrcodegen. Networking and cryptography use curl, platform TLS or Mbed TLS and OpenSSL, crypto-algorithms and micro-ecc. Other targets use AndroidX Media3 / ExoPlayer and AndroidX Annotation, mpv, ANGLE, MinGW-w64 and winpthreads, and the Vulkan loader. The Apple TV port also links libplacebo, MoltenVK and their dependencies. [Complete library notices](third_party/licenses/README.txt)
- Onest, Atkinson Hyperlegible, Noto Sans Arabic and Unicode CLDR. Interface sounds by Kenney and glass effects adapted from rdev's liquid-glass-react. [Font notices](assets/fonts) · [Interface Sounds](https://kenney.nl/assets/interface-sounds) · [liquid-glass-react](https://github.com/rdev/liquid-glass-react)

Nuvio, Stremio, Dolby Vision, Dolby Atmos and LG are trademarks of their owners. Nuvio Noir is independent and unofficial.

## License

GPL-3.0. [Project license](LICENSE) · [Third-party licenses](third_party/licenses/README.txt)
