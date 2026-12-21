<p align="center"><img src="assets/icon.png" width="128" alt="Nuvio Noir"></p>

# Nuvio Noir

Nuvio Noir is a native LG webOS app for watching movies and shows with your Nuvio or Stremio account. Sign in, pick a profile and open a title to see the streams your addons offer. You'll need your own addons and sources. The app doesn't come with any movies or shows.

Rishi built Noir on [Better Stremio / Origin](https://github.com/betterstremio/origin) 3.1.0. The interface runs in C with SDL2 and GLES2. The TV handles playback.

[Download the latest release](https://github.com/rrishi0309/nuvio-noir/releases) · [Changelog](CHANGELOG.md) · [Ask a question](https://github.com/rrishi0309/nuvio-noir/discussions)

## Install on an LG TV

In [Homebrew Channel](https://github.com/webosbrew/webos-homebrew-channel), open **Settings → Repositories** and add `https://rrishi0309.github.io/nuvio-noir/apps.json`. Refresh the list, then choose **Nuvio Noir** and install it.

For **Developer Mode**, download the ARM IPK from [Releases](https://github.com/rrishi0309/nuvio-noir/releases), pair your TV with the webOS CLI and run `ares-install`. The app ID is `io.github.rrishi0309.nuvionoir`. The [Developer Mode guide](docs/building.md#developer-mode) has the commands.

On first launch, you can sign in to Nuvio from your phone or scan the QR code. Choose Stremio on the same screen if that's the account you use. Release builds include the public server address and app key used by Nuvio's own apps. No personal TMDB or Trakt keys ship with the app. [How sign-in is configured](docs/building.md#nuvio-account-configuration)

### Open the app by voice

From 0.4.4 onward, the tile on your TV says **Nuvio**. Earlier versions show **Nuvio Noir**. In Homebrew Channel, look for **Nuvio Noir**.

Hold the Magic Remote's voice button and say **“Open Nuvio”** or **“Open Nuvio Noir”** to match the tile. With [hands-free control](https://www.lg.com/us/support/help-library/how-to-change-the-wakeup-word-on-your-lg-tv-CT10000018-20155410111858) enabled, try **“Hi LG, open Nuvio”** for the shorter name.

LG handles [voice commands](https://www.lg.com/uk/lg-experience/lg-lab/magic-remote-user-guide/). If the TV can't find the app or opens a different one, select the **Nuvio** tile on Home.

## What’s new in 0.8.0

- **Live TV → Sport** shows the next 24 hours of listings and the Formula 1 weekend. Set a reminder and keep Noir open to see it.
- **Search** finds channels and programmes alongside movies and shows. Press **OK** on a live result to tune in.
- **My List → In progress** and **Watched** include titles you played without saving. Resume shows the episode and time left when available.
- **Audio** prefers the original language when known. Your saved choice for a series still comes first.

[Read the release notes](docs/releases/0.8.0.md) · [Previous releases](CHANGELOG.md)

## Phone setup and playback

- **Paste your Gemini key from your phone.** Open **Settings → Keys → AI episode guide → Use your phone**, scan the code and tap **Send to TV** after pasting your key. Confirm on the TV, then select **Allow Gemini requests**. Use trusted Wi-Fi. [How the TV stores your key](docs/privacy.md#episode-guide)
- **If only Noir goes silent**, open **Audio → Restart playback here** during a movie or episode. It keeps your place and track choices.
- **Look for PGS** in Subtitles on Blu-ray MKVs. Image captions keep their original lettering and colours.

The [playback notes](docs/releases/0.6.0.md) cover buffering, the experimental Starfish player and what to look for in a sound report.

## Useful controls

See the [0.5.0 guide](docs/releases/0.5.0.md) for watch parties and more shortcuts.

- During a movie or episode, **Red** replays ten seconds with captions, **Green** toggles subtitles, **Yellow** saves a scene and **Blue** opens the sleep timer. Change the buttons in **Settings → Playback**.
- Open **More → Search dialogue** to find a line in the loaded subtitles. Open **More → Saved scenes** to revisit a bookmark.
- Press **Blue** on a saved Nuvio title in My List to change its status. Above the list, you can filter by status or runtime.
- Pin collections in **Settings → Appearance → Home rows**.
- **Watch Together** and Gemini recaps are optional. See [what each one shares](docs/privacy.md#watch-together) before turning them on.

## Remote shortcuts

- **Check upcoming episodes.** In My List, press Yellow or select **Release calendar** above the filters. Left and Right change the month. Up and Down select an episode. Press OK to open its details or Green to return to this month.
- **Change the source.** Hold OK on a movie or a Continue Watching episode, then select **Choose source**. During playback, open **Sources** to change files at the current position. Different cuts may put the same scene at different times.
- **Dictate a search.** Select Search or press Green while browsing. If the LG keyboard offers a microphone, select it to speak. Back keeps your text. Press OK in the search field to reopen the keyboard or Yellow to use Noir’s keys. You can also scan the QR code from a phone on the same network and use the phone keyboard’s microphone.
- **Adjust the pointer.** Go to **Settings → Appearance → Magic Remote pointer**. **Steady** ignores small movements and waits briefly before moving focus. **Click only** lets you point and click without changing focus as you pass over other titles. **Off** keeps the arrow keys, OK and the wheel. **Immediate** restores the original response.
- **Browse an addon.** Press Blue on its shelf. Once you're in the catalogue or Discover, Blue opens Filters from any row. Back discards your edits and returns to the poster you were on. Use F4 in the Mac preview.
- **Change seasons.** At the last episode, press Right again to go to the next season. At the first episode, press Left to go back a season. Holding the arrow stops at the end of the row. The directions reverse in right-to-left layouts.
- **Read older release notes.** Go to Settings → About and press Up from the first option to reach What’s new. Scroll with Up, Down or the wheel. Channel Up and Channel Down move a page at a time.

## Live TV

The Live TV tab appears when an enabled addon offers channels. Move down to a channel shelf and press **Yellow**. Pick an addon or category, or jump straight to a list such as **Live Formula 1** if your addon offers it. Press **Blue** to open the shelf you’re on.

If the addon supplies a programme guide, you’ll see what’s on now, how far along it is and what’s next. Times follow the TV’s local clock.

- Use **Up** and **Down** to move one channel or **CH+** and **CH−** to move a page. **Blue** opens Filters, where **A–Z** sorts the channels you’ve loaded. You can also sort movie and series addon catalogues this way.
- In the list, **OK** follows your automatic playback setting. **Play** picks a source straight away. Hold **OK** and select **Choose source** to pick one yourself.
- During playback, **CH+** and **CH−** change channels in the list you opened. Save a favourite to find it again under **My List → Channels**.

## Choosing a source

Move through the list to compare file size, picture format and sound. Hold OK to read the original addon description.

Open **Release groups** to mark a group as **Preferred** or **Avoided**. This breaks ties between comparable files. **Reset release groups** clears all eight slots for the current profile.

**Best for this TV** uses your ranking settings and the formats your setup can play. With picture ranking, a higher bitrate gives a file an edge when the other details are similar. Extra audio tracks can make a file larger without improving the picture. **May buffer** means the estimated bitrate leaves little room for peaks at your last measured connection speed.

The **Dolby Atmos** badge marks a file that could play in Atmos on your setup. **Atmos in file** means the addon lists an Atmos track, but it might be in another language or need conversion. For example, converting TrueHD to AC-3 keeps the picture in Dolby Vision if supported, but drops Atmos. Look for **DD+ Atmos** if you use the TV speakers or FlexConnect. Open **Audio** during playback to see what the TV reports.

- **Yellow** cycles through quality, largest first, smallest first and, when an addon supplies upload dates, newest first. Undated files come last in date order.
- **Blue** cycles through the editions in the list, such as IMAX, Encore, Director’s cut and Remastered.
- **Red** filters for Dolby Vision, Dolby Atmos or both. If more files list Atmos, **Atmos in file** shows them alongside the playback candidates. You can combine Red with Blue. To clear a filter, cycle back to **All formats** or **All editions**.
- **Green** asks your addons for a fresh list.

You can also filter by resolution, cached sources or preferred audio. **Clear filters** returns to all addons and removes the filters you applied to this list. It keeps the sort order and your language settings. Open **Addon health** to check for errors and retry an individual addon. **Settings → Playback → Preserve addon order** changes how you browse while keeping your autoplay ranking.

**Best for this TV** ignores edition labels by default. To favour a particular cut, choose it under **Settings → Preferences → Preferred edition**. You can still find Encore with **Blue** in Sources. A newer upload can break a tie between otherwise similar files.

Noir reads the filename, description and any edition label the addon supplies. For example, a file marked “Director’s Cut Remastered” shows up under both filters. If a cut has its own catalogue entry, open that entry to see its files.

## Picture and sound

Noir remembers the audio and subtitles you pick for each series, including when you turn subtitles off. You can turn this off or clear the saved choices under **Settings → Preferences**. Each profile has its own choices on this TV.

To see a thumbnail while you move along the timeline, turn on **Settings → Playback → Seek previews**. This uses extra data. On streams that don't support previews, you can still seek as usual.

If your preferred addon often finishes last, turn on **Settings → Autoplay → Play automatically**, then **Wait for all addons**. Noir waits for the last reply or 30 seconds, whichever comes first.

An addon can list Atmos even when the TV plays a different audio track. Open Audio to check what webOS reports. If you switch speakers, give the TV time to send a fresh report. Converting to AC-3 removes Atmos.

Noir tries [Starfish playback](docs/compatibility.md#starfish-playback) first on compatible SDR MKVs. To use the usual LG player for those files, turn off **Starfish playback** under **Settings → Playback** and reopen the video.

Much of the Dolby Vision and Dolby Atmos work targets the LG C6 with LG FlexConnect speakers. Some combinations still need a check on that setup. See [what the C6 reports](docs/C6-CAPABILITIES.md) and [how to test a file](docs/DOLBY.md).

## Contribute

Found a bug? [Tell us how to reproduce it](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml). For a remote problem, a few button presses and the name of the screen where you started are often enough.

You can also [request a feature](https://github.com/rrishi0309/nuvio-noir/issues/new?template=feature_request.yml), join [Discussions](https://github.com/rrishi0309/nuvio-noir/discussions) or pick something from the [roadmap](docs/ROADMAP.md). The [contributor guide](CONTRIBUTING.md) covers forks, pull requests and tests you can run without a TV or an account.

## Building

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
