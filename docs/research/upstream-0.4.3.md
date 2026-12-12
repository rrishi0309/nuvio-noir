# Upstream review for Nuvio Noir 0.4.3

Checked December 12, 2026 against Noir 0.4.2. The [Better Stremio comparison](https://github.com/betterstremio/origin/compare/c89f66670377a02dd83f9330a221ed65f4d73003...27c0f736fdc338e8ada9d1b6ef8afcb3427b1ba6) includes changes after [Origin 3.2.1](https://github.com/betterstremio/origin/releases/tag/v3.2.1). Noir already includes [Stremio Origin for webOS 1.2.1](https://github.com/stremio-origin/webos/releases/tag/v1.2.1).

## Included in 0.4.3

| Upstream change | Noir behavior and checks |
| --- | --- |
| [Retry failed saves](https://github.com/betterstremio/origin/commit/271c7ebc096caf7a36fffe2a4e8ee0e2582f4da5) | The state writer retries failures and orders queued writes before a later flush. The store tests exercise unwritable storage, recovery and sign-out. |
| [Repeated seek feedback](https://github.com/betterstremio/origin/commit/510f69b3cce328ee24bda5e4c05d8415cae63a42) | The player measures the change from the first tap. Tests advance the playback clock between taps, reverse direction and check both ends of the video. |
| [Cross-season navigation in NuvioTVSmart](https://github.com/NuvioMedia/NuvioTVSmart/commit/f72b1cf26d90c7b53ff8e5cd4d37d6ccb5dec52f) | A fresh press crosses the episode row boundary. Tests cover key repeats, sparse season numbers, single episodes and specials. |

## Candidates for a later release

1. **Player request encoding.** Compare the [webOS URL escaping fix](https://github.com/betterstremio/origin/commit/2ede8c68a19f9f48f495a1ae200360b8a0b7be1f) with Noir's native load request. Round-trip quotes and backslashes, preserve the HLS transport and resume options, then verify loading on the TV.
2. **Sleep timer.** [Jellysleep](https://github.com/jon4hz/jellyfin-plugin-jellysleep/releases/tag/v0.9.0) is a useful reference for a session-only timer. A native stop-after-episode option could suppress the credits countdown once. Check cancellation, resume, profile changes and the next manual Play.
3. **Episode-specific ZIP subtitles.** [NuvioTVSmart's subtitle selection](https://github.com/NuvioMedia/NuvioTVSmart/commit/b75f59c4b0ac0abf234a9916665dfa5f700cb7e1) and [libzip](https://github.com/nih-at/libzip/releases/tag/v1.12.1) are candidates for subtitle packs. Test ARM build size and memory use, limit decompressed data, and reject malformed archives and ambiguous episode matches.

No new runtime dependency or network service was added for these ideas. Changes to Dolby output and playback speed still need measurements on the target TV.
