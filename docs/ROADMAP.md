# Roadmap

Nuvio Noir is built on Better Stremio / Origin 3.1.0 for the LG C6 (webOS 26) with LG FlexConnect speakers. Sources
for this plan: [the Dolby review](reviews/noir2-dolby-review-by-fable.md),
[nuvio-native research](research/nuvio-native-vs-noir2.md) and [the ecosystem scan](research/ecosystem-scan.md).

## In progress for 0.4.4

- Keep phone setup keys out of URLs and save state promptly when the app leaves the foreground.
- Retry an empty stream list from the episode and improve recovery when a converted stream stalls.
- Reduce startup waits and idle drawing on TV. Tune high-bitrate reads without changing the preferred Dolby route.

## Ways to help

- Check focus and Back on a Magic Remote, particularly in Filters, What’s new and the source list.
- Report clipped translations with the interface language, screen name and a redacted screenshot.
- Compare direct and converted playback using the [TV checklist](DOLBY.md). Include the TV model, firmware and audio output.

See the [contributor guide](../CONTRIBUTING.md) or [discuss a proposal](https://github.com/rrishi0309/nuvio-noir/discussions/categories/ideas).

## Done
- **0.2.0:**
  - the rebuild on Better Stremio;
  - Nuvio sign-in first;
  - the Dolby Vision + Atmos port, its review fixes, and the Sound system setting;
  - safer Nuvio sync and decorated-label folding;
  - local-only logs, This TV, no interface sounds and the new icon.
- **0.2.1:** Remote diagnostics (off by default, `docs/DIAGNOSTICS.md`) and the fixes from both release reviews.
- **0.3.0 interface pass:**
  - Format badges, Best for this TV, and the sound and HDR setup summary.
  - Sources grouped by resolution, clearer audio and subtitle pickers.
  - Budgeted source and skip-time prefetch when opening a title or selecting an episode.
  - Playback format reports and a shortcut to diagnostics.
  - Per-profile library sync status and retry.
  - Configurable OLED idle dim.
- **0.4.0** (from the first C6 session):
  - Debrid only enforced everywhere, including resume and next episode.
  - Cross-addon dedupe, cached-first ranking and Dolby badges read from full addon listings.
  - Addon read retry, TMDB request sharing, Play joining the in-flight lookup, and artwork memory limits.
  - Native TMDB Discover, catalog filters and sorting, poster ratings, recommendation shelves and recent searches.
  - TheIntroDB v4, the modern interface pass and the cinematic splash.
- **0.4.1**
  - One compatibility retry for readable MKV and MP4/MOV files that fail to start on webOS.
  - MP4 duration and seeking fixes, safer MKV parsing and conversion for four more audio formats.
  - Muted previews by default and a shared on/off setting across Playback and For You.
- **0.4.2**
  - Prioritize the selected subtitle track and keep cached lines after HTTP failures.
  - Recover faster from rejected resume links and identify subtitles rendered by the TV.
  - Show time remaining beside the finish time and AM/PM on the English clock.
- **0.4.3**
  - Scroll through release history, open Filters from any catalogue row, and move between seasons with the remote.
  - Restore navigation after closing Filters, This TV or Remote diagnostics. Save direct searches when history is enabled.
  - Respect subtitle delays, episode air times and stylised source labels. Keep repeated seek feedback stable.
  - Isolate imported TMDB keys, restore Continue Watching after new phone progress, and retry failed state writes.

## Then: the C6 session (needs the owner)
1. Run the session in [DOLBY.md](DOLBY.md):
   - Direct file vs fMP4 on a profile 5 DD+ Atmos file;
   - each Atmos declaration setting;
   - seeking and sync.
2. Tune Auto from the results. Decide whether ATMOS must be declared, or whether the TV finds JOC by itself.
3. Measure frame timing and memory on Home and in the player.
4. Check the current release on the TV for sustained 60 Hz, Play latency, TMDB request counts, memory and FlexConnect output.
5. Try a source that previously failed to start, then return to Home and check the preview volume.

## 0.5.0
- Show TMDB's approved logo beside the About acknowledgment.
- Read the panel's real HDR mode and the FlexConnect readback, and compare them with the badge (if an app may read them).
- Clear foreign Dolby Vision Level 5 offsets in the profile 7 conversion (dovi_tool's crop API).
- Read `tv.model.edidType` as a DTS hint; actual playback still wins.
- Minimal `requiredACG` declarations, tested in Developer Mode and through Homebrew Channel. LG makes them mandatory
  from March 2027.
- Magic Remote MR26 checks: pointer, wheel, Back, voice typing in the TV keyboard, and wake/resume.
- Nuvio profiles: rename, delete and avatar from the TV, following Nuvio's own TV app.

## Keeping up with Better Stremio
- See the [December 12 upstream review](research/upstream-0.4.3.md) for the changes included in 0.4.3 and candidates for later testing.
- The `betterstremio` remote is read-only here. Merge its releases on a branch, keep our identity, privacy and
  Dolby changes, run CI, then merge.

## Later, only if needed
- A buffer-feed player that hands the TV's player elementary streams directly (as Kodi for webOS and nuvio-native
  do). Weeks of device work, and not needed on webOS 26.
