# Noir 0.4.0 · Design for the sofa

A film occupies the canvas. At rest the eye should find the title, the current choice and the next action, in that order. While moving through a row, the focus stays easier to track than the changing picture. In playback, the film regains the whole screen as soon as the controls leave.

## Direction

The [Netflix TV redesign](https://www.netflix.com/tudum/articles/netflix-new-tv-layout) puts useful title information close to browsing. [Apple’s focus guidance](https://developer.apple.com/design/human-interface-guidelines/focus-and-selection/) explains how expansion and separation make remote navigation legible. [Spotify’s TV experience](https://newsroom.spotify.com/2023-11-09/find-your-favorite-audio-more-easily-with-the-redesigned-spotify-on-tv-experience/) makes it possible to inspect the queue without losing playback. Here those ideas apply to a single active rail, continuous artwork and an in-place source picker.

### Surface and type

- Work in 1920 × 1080 design units. Allow artwork to bleed. Keep controls roughly 5% in from the sides and leave room for a focus outline, including on the trailing side in RTL.
- Near-black ink, a cool graphite panel and a cobalt light edge form the neutral palette. Preserve chosen accents and artwork colours. Use a white highlight and a dark foreground for strong contrast where the selected item carries a lot of text. Distinguish selected, focused and playing by shape or words as well as colour.
- Keep the existing shaped type and localisation. Set display titles in a tight bold face, section headings around 36–44, source names at 27 and supporting lines at 22–26. Reserve all caps for short markers. Measure text before allocating trailing actions.
- Use a directional scrim over full-bleed art, a small contact shadow at focus, and a single soft glass surface over the title. Bake the covered area once. Video lives on another plane and gets a darker translucent backing. Do not sample the decoder or allocate a new full-size blur pass.

### Motion

Remote focus changes immediately. A critically damped spring carries position and velocity through repeated arrows and settles without oscillation. Aim for most travel within 140 ms and a precise landing around 230 ms. Fade supporting labels over 120–180 ms. Keep the focused hit target in its logical place. A large jump or a stalled frame must finish predictably.

The title mark follows its matching key from Home into detail, and on into the player. Use the existing shared-element registry and draw one copy above page opacity. Allow 220–320 ms according to distance and about 180 ms for the player. When an image is missing, keep the text title and never delay input for an asset. No interface sounds.

## Screens

| Place | Composition and behaviour |
| --- | --- |
| Home | A wide hero, shaded reading edge and a clear title above the active shelf. Artwork lifts inside a bright rim. Preserve the next shelf as a direction cue and keep hover from moving a row. |
| Title | Give the art the right side. Group metadata and format evidence with the title, then the synopsis and cast. Keep Play or Resume prominent. Move the same title mark across the page change. |
| Streams | Darken the underlying title slightly. Dock a soft sheet with safe outer padding. Give the long-press instruction its own space. Show formats and source size near the best pick, with compact groups below. Keep raw details one hold away. |
| Player | Use a lower scrim and a restrained transport line. Keep actual TV format reports distinct from claims. Let audio, subtitle and source trays sit over dark glass. Show the playing mark independently of focus. |
| Settings | Separate the section index from the reading pane with spacing and depth. Use an anchored section title, one strong focus treatment and muted explanatory lines. Preserve the deep links and remote shortcuts. |
| Profiles | Centre a short row of large portraits or initials, lift the active one and keep names and locks clear. The picker remains above the launch gate. Never draw protected content to create a backdrop. |

## C6 budget and acceptance

Target 16.67 ms when the compositor sustains 60 Hz. Keep the measured 48/50 Hz fallback. Check p95, the worst frame and consecutive misses with Stats during a rail sweep, opening Streams, playing, changing audio and returning. Count driver waits separately. A 120 Hz panel does not prove the app can present at 120 Hz.

Aim to stay near the observed 153–218 MB app footprint. Keep the picture allowance bounded, reuse existing textures and limit request caches. No new startup downloads, fonts, permanent full-screen targets or per-frame source parsing. Check evictions and repeated decodes alongside RSS after a long browse. Measure cold and warm Play-to-first-frame separately. These are targets pending TV validation.

## What shipped in the worktree

### Typography and continuity

The bundled Onest variable face covers both the display and reading roles. Large titles use weight 730 with the font’s first stylistic set and −2.35 design units of tracking at 76–78 px. The same letterforms appear on the expanded card, title page and loading screen. The transition scales the destination text texture and moves its anchor, including a change from left aligned to centred. This avoids a cache entry for each intermediate size. The title block also moves gently if cast information arrives late.

Synopses and secondary source lines use weight 450. Both pickers set the release at 27 px bold with formats and a smaller provider, size and language line below. Clocks and countdowns use Onest’s tabular figures. Arabic retains its existing Noto faces, script fallback stays in place, and the subtitle font remains a separate choice. Check small text against bright footage and subtitles at normal viewing distance.

### Motion and surfaces

The spring advances the exact critically damped solution with angular frequency 8 divided by the requested duration. At that duration less than 0.31% of a stationary start’s initial displacement remains. The final tick snaps to the target. A repeat in the same direction carries bounded velocity. A reversal discards velocity pointing away from the new target. The 0.27 s settings glide takes about 224 ms after the app’s motion multiplier. The 180 ms player handover and the 220–320 ms page handover use elapsed time directly.

The Streams sheet reserves 80 units on each side of a 1,008-unit surface. A separate header slot holds the long-press hint. The title remains visible behind the sheet’s existing captured blur and a dimming layer. Trays over the decoder use a dark, translucent gradient and a fine edge. Opening a tray hides the status badge. The profile chooser covers Home during its entrance. All these screens reuse the existing rendering primitives.

On webOS the picture budget is capped at 96 MiB. Smaller budgets stay smaller. Recent complete metadata responses share an 8 MiB, 128-entry memory cache with a five-minute lifetime. These limits are independent of the decoder, glyph atlas, GL driver and other app memory.

### Browsing, search and discovery

Show a small provider-labelled score on each poster when a rating is already available. Expanded cards move that information to the line beneath the image. The artwork can fill the frame without hiding the title. The Blue shortcut and its pointer target open the selected addon shelf. The grid reserves a line beneath each of six posters for the caption. Its dark filter panel gives the current row a white background. Required provider choices stay in place and pagination tracks raw results independently of the sorted view.

With a personal TMDB key, Discover joins the top bar. Apply changes the query and saves the movie or series filters for this profile. Back cancels the draft. Reset clears the draft for the current media type. Popularity, rating, votes and year are service-wide sorts. Runtime bounds go into the query. Sorting by runtime needs durations on loaded titles. A Discover tile can render before it has an IMDb ID. Resolve that mapping when opened.

The recommendation plan puts Top rated, Hidden gems and eligible Because you watched shelves near the front. Limit each plan to 16 candidates and the history sample to six strong seeds. Fetch playable IDs for the billboard and first two rows, then fill the focused row and start the next after the remote rests. On webOS, leave Shows, Movies and Catalogue cold until opened. This trades a possible delay on the first tab switch for fewer speculative requests. A full translated series page may still request multiple seasons.

Search keeps up to eight explicit choices in local profile storage. The empty query shows an individual remove control, Clear all and an option to stop saving history. Search terms do not become a shared account setting.

### Frame and artwork limits

The idle probe requests a blocking swap interval without a simultaneous software wait. Require at least 40 of 60 intervals to agree with the median rate. Reject mixed or implausible runs and revisit a slow sample after video. The app still follows 25/50 fps material on a 60 Hz base. Swap intervals indicate timing at the application boundary. Supported EGL display timestamps give independent evidence of presentation.

Use existing card art first. A sharp hero upgrade must remain wanted as focus settles. The soft texture budget halves under moderate pressure and falls to at most 12 MiB during playback or 4 MiB under critical pressure. Pending pixels pause speculative work at 12 MiB and resume it below 6 MiB. Visible requests retain priority.

## Offline screen comparison

Each pair uses the same fictional fixture and remote sequence. The older binary is from `c9c46448`. The clock and seek position can vary slightly. The desktop video stub leaves the movie plane black and simulates the format and track reports. The older stub does not accept the immersive audio override. Neither image measures a physical display or speaker output.

| View | 0.3.0 | 0.4.0 |
| --- | --- | --- |
| Home with navigation focused | [![Earlier Home](before/home.png)](before/home.png) | [![Home with shelf artwork](home.png)](home.png) |
| Focused shelf | [![Earlier card](before/rail.png)](before/rail.png) | [![Expanded card with focus rim](rail.png)](rail.png) |
| Movie | [![Earlier detail page](before/title.png)](before/title.png) | [![Artwork and file formats](title.png)](title.png) |
| Streams | [![Six offers](before/streams.png)](before/streams.png) | [![Four distinct releases](streams.png)](streams.png) |
| Player | [![Earlier controls](before/player.png)](before/player.png) | [![Simulated active Atmos track](player.png)](player.png) |
| Sources | [![Multiline descriptions](before/sources.png)](before/sources.png) | [![Compact playing row](sources.png)](sources.png) |
| Settings | [![Earlier preferences](before/settings.png)](before/settings.png) | [![Section index](settings.png)](settings.png) |
| Profiles | [![Earlier profile chooser](before/profiles.png)](before/profiles.png) | [![Opaque profile chooser](profiles.png)](profiles.png) |

The new [audio](audio.png) and [subtitle](subtitles.png) pickers use the same surface. Only embedded tracks are supplied. The online subtitle column has no live provider in this fixture.

| Additional native captures | What to check |
| --- | --- |
| [Discover](discover.png) · [Movie filters](filters.png) · [Addon filters](catalog.png) | Score origins, provider options, captions, focus contrast and loaded-title scope |
| [Recent searches](recent.png) · [Empty list](empty-list.png) | Remove, clear and disable controls, and a useful empty state |
| [No results](empty-results.png) · [Offline](offline.png) | Distinguish an empty page from a failed request with Retry |
| [Sign in](login.png) · [Missing artwork](fallback.png) | Final bundled backdrops with legible foreground text |

The sign-in code encodes only the words “Offline preview only”. Discover uses a local fixture with a dummy value. Its empty and unavailable variants return an empty page and an HTTP 503 response respectively.

### Reproduce on macOS

Use the existing Mac build dependencies, Python 3, NumPy, Pillow with variable-font support and the macOS sandbox utility. From the repository root, run the following commands.

```sh
KEYS=/dev/null tools/build.sh mac
python3 tools/shot-noir.py
```

To capture just the two lists, run `python3 tools/shot-noir.py streams sources`. The [fixture script](../../../tools/shot-noir.py) generates the landscapes, posters, profiles and listings in memory or temporary storage. It starts a loopback fixture on a random port and invokes [the native capture tool](../../../tools/shot.sh) in a sandbox that permits outbound connections only to that fixture. Each scene has an isolated home and `SB_DATA`. The video plane uses `SB_VID_HDR`, `SB_VID_SUBS`, `SB_VID_AUDIO` and `SB_VID_IMMERSIVE`. The script sets `SB_CLEAN_SHOT=1` to hide development counters.

To reproduce the earlier frames without touching the current checkout, use the same script and an isolated build of the release.

```sh
base=$(mktemp -d)
git archive c9c46448 | tar -x -C "$base"
(cd "$base" && KEYS=/dev/null BUILD_ROOT="$base/build" tools/build.sh mac)
python3 tools/shot-noir.py --version 0.3.0 --build "$base/build" \
  --out docs/design/0.4.0/before home rail title streams player sources settings profiles
```

See [validation](VALIDATION.md) for host checks and the device checklist.
