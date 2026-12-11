# Nuvio Noir

**Built by Rishi Ramesh.**

A native media app for LG webOS TVs, tuned for the LG C6 (2026, webOS 26) and built
around the best picture and sound the TV can give: **Dolby Vision with Dolby Atmos
first**.

It's written in C on SDL2 + GLES2 and plays through the TV's own video pipeline, so the
UI stays at 60 fps and the TV itself decodes the picture and sound. On a C6 with
LG FlexConnect speakers or the TV speakers, Dolby Atmos arrives as Dolby Digital Plus
(E-AC-3 JOC); with an eARC receiver, TrueHD Atmos can pass through too.

> Status: 0.1.0, the first release. Built and tested on a Mac and in CI; not yet
> verified on a C6. The new **Noir** look is opt-in (Settings › Home Studio › Layout ›
> Noir) until its frame timing is measured on the TV. See [docs/ROADMAP.md](docs/ROADMAP.md).

## Why this exists

| App | What's good | What's missing |
|---|---|---|
| [Stremio Origin](https://github.com/stremio-origin/webos) | Fast, native, runs very well on a C6 | Atmos drops out on many files: TrueHD becomes Dolby Digital 5.1, and Dolby Vision MKVs are re-streamed in a form that can lose the Atmos signal |
| [Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy) | Dolby Vision + Atmos passthrough | The look |
| [Nuvio TV (official)](https://github.com/NuvioMedia/NuvioTVSmart) | The nicest design | Web-based, slow on the TV |

Nuvio Noir takes Origin's engine, works on keeping Atmos end to end, and rebuilds the
interface in the Nuvio style with Netflix-style browsing and recommendations. The Atmos
changes are tested on a Mac but not yet confirmed on a C6.

## Building

The Mac preview and LG webOS ARMv7 package use tools installed outside the repo
in `~/origin-build`. [Build and release instructions](docs/BUILDING.md)

**Never commit keys or personal data.** TMDB/Trakt keys, debrid tokens, account
sessions and your TV's address belong in `~/origin-build/keys.env` or your shell
environment, never in this repository, and published releases are built without keys.

## Privacy

Nothing is uploaded about you. Share logs opens them on your phone over your home Wi-Fi
for 15 minutes; nothing leaves your network. The app has no analytics.

To show what you browse and play, the TV talks to these services directly:

- Catalogs and posters: Stremio's Cinemeta and metahub, TMDB, IMDb, Kitsu, Wikidata,
  Wikipedia/Wikimedia
- Your accounts, only if you sign in: Stremio (addons and library), Trakt
- Your addons and your debrid service, as you add them
- Trailers: YouTube through public Piped mirrors
- Skip intro: AniSkip, IntroDB, TheIntroDB
- Parents guide (age notes): api.tiffara.com
- Subtitles: OpenSubtitles (Stremio's addon)
- Network speed test: speed.cloudflare.com
- Update check: GitHub (this repository's releases)

## Install on the TV

Install through Developer Mode or the Homebrew Channel. The app ID is
`io.github.rrishi0309.nuvionoir` and supports side-by-side installation with
Stremio Origin. [TV installation instructions](docs/BUILDING.md#install-on-an-lg-tv)

## Credits

- **[Stremio Origin](https://github.com/stremio-origin/webos)** (GPL-3.0): the engine
  this is forked from. Its README is kept at
  [docs/UPSTREAM-README.md](docs/UPSTREAM-README.md) and its third-party notices at
  [third_party/licenses](third_party/licenses/README.txt). Upstream is tracked as the
  `upstream` git remote.
- **[Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy)** (GPL-3.0):
  reference for webOS media-pipeline audio handling.
- **[Nuvio TV](https://github.com/NuvioMedia/NuvioTVSmart)** (GPL-3.0): design reference.

"Nuvio", "Stremio", "Dolby Vision", "Dolby Atmos" and "LG" are trademarks of their
owners. This project isn't affiliated with any of them. It ships no content and plays
only what your own addons and services return.

## License

GPL-3.0, see [LICENSE](LICENSE).
