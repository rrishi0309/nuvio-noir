# Movie, series and Live TV ideas after Noir 0.7.1

December 21, 2026

## In the audio preview

[Better Stremio’s LG investigation](https://github.com/betterstremio/origin/pull/383) shows how a TV can put a file’s default track first and change the order seen by the player. The Noir preview checks the file and TV lists, handles missing tags and different channel counts, and can copy a supported MKV track by its file position when LG omits it. The earlier TV logs recorded the failed choices but lacked the individual track details needed to identify the exact mismatch.

Original audio is preferred by default for films and series. A saved series choice takes precedence. Explicit original-language metadata from an addon, a Matroska original-track flag and TMDB can identify the language. A configured second choice covers missing or unidentified tracks. Manual changes remain available during playback.

## Recommended next changes

These are proposals for Noir. The linked projects run on different players and platforms.

1. **Make Resume name the episode and show minutes left.** [Nuviofy 2.1.6](https://github.com/jyan1992/nuviofy/releases/tag/v2.1.6) gives viewers that information before pressing Play. Noir should compare the selected episode ID with the saved progress entry. When they differ, offer Play for the selected episode and leave the saved position alone. Keep focus on the same title if a Continue Watching refresh moves it, as in [Nuvio TV beta 9](https://github.com/NuvioMedia/NuvioTV/releases/tag/1.2.0-beta.9).
2. **Keep working subtitles during a failed switch.** [Better Stremio’s subtitle retry](https://github.com/betterstremio/origin/pull/480) addresses short provider outages. Keep both current tracks visible while downloading a replacement. Retry a transient failure once, ignore responses for an earlier choice and cancel the retry on Off.
3. **Show viewing history for unsaved titles.** [Origin 3.3.10](https://github.com/betterstremio/origin/releases/tag/v3.3.10) includes previously played titles in In progress and Watched. Noir currently filters out temporary entries before building those views. Keep history separate from saved membership, respect explicit removals and keep each profile isolated.
4. **Find more results without slowing down the first page.** [Origin 3.3.10](https://github.com/betterstremio/origin/releases/tag/v3.3.10) raised its search limit from 16 to 32 catalogues. Noir could request the next group in batches, preserve focus when late rows arrive and cancel earlier queries when the viewer types again.
5. **Recover live streams at the current broadcast time.** [Nuvio TV Smart 1.8.0](https://github.com/NuvioMedia/NuvioTVSmart/releases/tag/1.8.0) reconnects live channels at the live edge. Try one bounded reconnect for a dropped live stream, with a separate path for catch-up, movies and episodes that preserves their positions.

## Smaller improvements for the living room

- [Nuvio Arc’s scheduled night mode](https://www.reddit.com/r/NuvioForks/comments/1ykf908/android_tv_ysosrs123_nuvio_arc_120arc61_liquid/) could inspire a per-profile schedule for softer menus, dimmer subtitles and muted Home previews. Leave the movie picture, HDR output and system volume alone.
- [Stremio Web’s Next Up contrast change](https://github.com/Stremio/stremio-web/pull/1680) suggests a useful test for Noir’s translucent controls. Check the countdown, focus ring and Back hint over a bright scene, a dark end card and a subtitle-heavy shot. Increase the local panel opacity if text loses contrast.

## Finding F1 with the remote

Noir already exposes provider categories with Yellow and a channel guide with Blue. The [Nuvio + IPTV Smart TV fork](https://github.com/tacodong/NuvioPlusIPTV-SmartTV/releases/tag/1.7.1) has several features that would complement those controls.

- Start with [channel and programme search](https://github.com/tacodong/NuvioPlusIPTV-SmartTV/blob/3dca224ba534229ea957c347708ee581df562f9a/js/livetv/search/liveTvSearch.js#L109-L192). Let a two-character search for F1 find Formula 1 and Grand Prix in current and upcoming programmes. Mark results as partial when only the active catalogue has loaded.
- Add a [race weekend schedule](https://github.com/tacodong/NuvioPlusIPTV-SmartTV/blob/3dca224ba534229ea957c347708ee581df562f9a/js/livetv/sports/sportsFeeds.js#L188-L279) in local time. Include practice, sprint qualifying, sprint, qualifying and race sessions when scheduled. Keep scores hidden and offer a reminder. Only offer Watch when a configured provider supplies a channel.
- Let viewers [correct a channel match](https://github.com/tacodong/NuvioPlusIPTV-SmartTV/blob/3dca224ba534229ea957c347708ee581df562f9a/js/livetv/sports/sportsPickedChannels.js#L255-L307) for one event or a competition. [Community reports](https://www.reddit.com/r/NuvioForks/comments/1xb4rch/android_tv_nuvio_iptv_now_has_a_sports_hub_live/) explain why an automatic match needs an escape route. Save the channel identity per profile and provider, and recheck it after playlist refresh.

An event schedule can tell the viewer when to tune in. Playback still depends on the viewer’s available channels. A single-channel path also avoids assuming the LG can decode several streams at once.
