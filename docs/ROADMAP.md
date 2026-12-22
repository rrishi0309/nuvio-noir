# Roadmap

See the [changelog](../CHANGELOG.md) for the latest release.

Nuvio Noir is based on Better Stremio / Origin 3.1.0 and targets LG webOS TVs. The [compatibility guide](compatibility.md) tracks playback reports across generations. The [Dolby review](reviews/noir2-dolby-review-by-fable.md), [nuvio-native comparison](research/nuvio-native-vs-noir2.md) and [ecosystem scan](research/ecosystem-scan.md) explain the choices behind this plan.

## Ways to help

- Check where focus lands as you navigate and press Back with a Magic Remote, especially in Filters, What’s new and the source list.
- If a translation gets cut off, include the interface language, screen name and a screenshot with personal details removed.
- Test playback on your LG model and [include the TV and sound details](compatibility.md#reporting-your-setup). Reports from older webOS versions and LCD TVs are especially useful.

See the [contributor guide](../CONTRIBUTING.md) or [discuss a proposal](https://github.com/rrishi0309/nuvio-noir/discussions/categories/ideas).

## Done

- **0.2.0** rebuilt Noir on Better Stremio and put Nuvio sign-in first. It included the Dolby Vision and Atmos port, fixes from its review and the Sound system setting. We made Nuvio sync safer, normalized stylized source labels and kept logs on the TV. We also added This TV, removed interface sounds and changed the icon.
- **0.2.1** added Remote diagnostics (off by default, see `docs/DIAGNOSTICS.md`) and fixes from both release reviews.
- **0.3.0** updated the interface.
  - Streams grouped sources by resolution and added format badges, Best for this TV and a sound and HDR summary. Audio and subtitle tracks became easier to identify.
  - Noir started a limited number of source and skip-time lookups when you opened a title or selected an episode.
  - The player added format reports and a diagnostics shortcut. Settings added per-profile library sync status and retry, plus an adjustable OLED dimming delay.
- **0.4.0** followed the first C6 session.
  - **Debrid only** applied everywhere, including resume and the next episode. Noir combined duplicates across addons, ranked cached sources first and read full addon listings for Dolby badges.
  - Noir retried addon reads, shared TMDB requests and limited artwork memory use. Play reused any source lookup in progress.
  - We added native TMDB Discover, catalog filters and sorting, poster ratings, recommendation shelves and recent searches. We also updated the interface, added the cinematic splash screen and switched to TheIntroDB v4.
- **0.4.1** added one retry in a different container for readable MKV, MP4 or MOV files that failed to start on webOS. It fixed MP4 duration and seeking, made MKV parsing safer and added conversion for four more audio formats. Previews defaulted to muted, with one on/off setting for Playback and For You.
- **0.4.2** prioritized the selected subtitle track, kept cached lines after HTTP failures and identified subtitles rendered by the TV. Noir recovered faster from rejected resume links. The player showed time remaining beside the finish time and added AM and PM to the English clock.
- **0.4.3** improved remote navigation, playback and sync.
  - You can now use the remote to scroll through release history, open Filters from any catalog row and move between seasons. Closing Filters, This TV or Remote diagnostics restores navigation. Opening a result directly saves the search when history is enabled.
  - Noir respects subtitle delays and episode air times, recognizes more stylized source labels and shows the total jump after repeated seek taps.
  - Imported TMDB keys stay with the active profile. New progress from a phone can restore a title to Continue Watching, and Noir retries failed saves.
- **[0.4.4](releases/0.4.4.md)** added Try again for empty stream lists and changed the webOS tile to Nuvio. The player protects your position when you switch apps during loading and can recover from repeated buffering. Phone setup keeps credentials out of URLs. Home can open before the TV sends its language settings and redraws less often when idle.

- **[0.4.5](releases/0.4.5.md)** adds a release calendar in My List, per-series track choices, seek thumbnails and an option to wait for slower addons. The startup screen and launcher now share the same icon.

- **[0.4.6](releases/0.4.6.md)** brings the same source list to Home and the player. You can filter by edition, change how the Magic Remote pointer responds and open the LG keyboard in Search.

- **[0.5.0](releases/0.5.0.md)** adds Watch Together, replay with captions, saved scenes, dialogue search, a sleep timer, My List statuses and an optional Gemini episode guide.

- **[0.6.0](releases/0.6.0.md)** adds phone setup for Gemini, audio recovery, PGS subtitles, adaptive buffering and experimental Starfish playback.

- **[0.6.1](releases/0.6.1.md)** keeps Home focus steady as rows load, adds a double press of Back to exit playback and enables Starfish by default for compatible files.
- **[0.6.2](releases/0.6.2.md)** accounts for audio conversion and HDR fallback in Sources, improves bitrate ranking and flags files that may buffer.
- **[0.6.3](releases/0.6.3.md)** adds the Atmos in file filter, updates subtitle libraries, checks Dolby Vision 8.1 fallback, shortens Next Episode estimates, expands original-language lookup and updates converted and torrent playback.
- **[0.6.4](releases/0.6.4.md)** automatically selects playable Atmos in your language, adds a Dolby Vision 8.1 retry and improves recovery on converted streams. Muted previews use video-only clips on LG, and playback diagnostics show converter throughput.
- **[0.6.5](releases/0.6.5.md)** opens the LG keyboard directly from Search, keeps the selected poster in place as results arrive and clears the controls from a paused picture.

- **[0.7.0](releases/0.7.0.md)** adds a Live TV guide, shared movie picks, TV Mix, alternate episode orders and release group preferences.

## Playback checks across LG TVs

1. Start with an SDR H.264 file with AAC audio. Check startup, seeking, lip sync and resume on TV speakers and any available external output. Note if sound cuts out while the picture continues.
2. On Dolby Vision and Atmos setups, follow the [Dolby checklist](DOLBY.md). Compare Direct file and fMP4 on the same profile 5 file with DD+ Atmos. Check whether the TV detects JOC on its own or needs an explicit ATMOS declaration.
3. Measure frame timing and memory use on Home and in the player.
4. Check whether the TV sustains 60 Hz while browsing and how quickly it responds to the first button press after Home has been idle for 30 seconds. Measure the delay after pressing Play, count TMDB requests and check memory use and the active sound output.
5. Try a source that previously failed to start, then return to Home and check the preview volume.
6. Compare seeking with thumbnails on and off on a high-bitrate MKV. Check memory use and listen for audio dropouts. Change episodes and confirm the player selects the right languages even if the track order changes.

## Testing 0.6.3

- Open Sources before the TV reports its audio output, then switch between speakers, FlexConnect and an external output. Try Red with separate DD+ Atmos and TrueHD Atmos tracks, and compare the picker’s estimate with what Audio reports during playback.
- Play a video with embedded ASS fonts and one with Arabic subtitles. Check the styling, letter shapes and memory use on the TV.
- Compare an episode with a known credits marker to one that needs an estimate. Try **Force original language** on an anime episode whose addon supplies an IMDb ID, then switch profiles and try an episode from a different addon.
- Follow the [Dolby Vision 8.1 fallback checks](DOLBY.md#checking-the-dolby-vision-81-fallback). For a converted stream, seek while it’s buffering, then stop it during a segment request. On a torrent stream, seek forward and back across the buffered region and check download traffic and memory use.

## Testing 0.5.0

See the [release notes](releases/0.5.0.md) for the new controls.

- Join a Watch Together room from a second device. Rewind as a guest, catch up, then let the host switch episodes.
- Change a list status on the phone and TV in both orders. Check the calendar after putting a series on hold.
- Try two subtitle languages on an episode with an extra scene. Check dialogue jumps on either side of the cut.
- Open Sources over a playing movie, retry one addon and let the controls fade. Check that the picture keeps its size and the pointer disappears.

## Planned TV work

- Show TMDB's approved logo beside the About acknowledgment.
- If apps can read the panel's HDR mode and the FlexConnect output, compare both with the playback badge.
- During profile 7 conversion, use dovi_tool's crop API to clear only Dolby Vision Level 5 offsets that no longer match the cropped picture.
- Use `tv.model.edidType` as a hint for DTS support. Give actual playback results priority.
- Declare only the groups Noir needs in `requiredACG` and test installs through Developer Mode and Homebrew Channel. LG plans to require the field for CLI packaging and Seller Lounge submissions in March 2027.
- On the MR26 Magic Remote, test the pointer, wheel and Back button. Check voice typing on the TV keyboard and try waking the TV and resuming playback.
- Let viewers rename and delete Nuvio profiles and change avatars on the TV, as in Nuvio's own TV app.

## Keeping up with Better Stremio

The [GitHub review after 0.6.2](research/upstream-after-0.6.2.md) covers the Atmos filter and the subtitle, episode timing and playback work that went into 0.6.3. Earlier notes cover [0.4.3](research/upstream-0.4.3.md) and [0.4.4](research/upstream-0.4.4.md).

The `betterstremio` remote is read-only here. Merge each upstream release into a separate branch, preserve Noir's identity, privacy and Dolby changes, then run CI before merging into the main branch.

## Testing 0.6.0

- Scan the Gemini setup code on a phone. Cancel once, confirm once, then check that a second profile has no saved key.
- Play a DD+ Atmos track on FlexConnect, switch to TV speakers and check the new output report. Try **Restart playback here** while paused. Check the time, audio language and subtitles after resuming.
- Compare LG and experimental Starfish playback on the same SDR MKV. Test resume, long jumps, lip sync and fallback. Check a PGS track before and after seeking.
- Compare converter input speed with the file’s estimated bitrate on a slower connection. Keep the [diagnostics](DIAGNOSTICS.md) with your notes.
