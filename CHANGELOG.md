# Changelog

## [0.8.2](docs/releases/0.8.2.md)

- On webOS 5.6.x, Noir can automatically convert Dolby Digital Plus 5.1 to Dolby Digital 5.1 on compatible SDR streams to help with [audio dropouts](https://github.com/rrishi0309/nuvio-noir/issues/14). Detected Atmos tracks stay unchanged.
- Automatic Nuvio library syncs on webOS wait until you pause or stop playback. Noir still saves your place locally.
- Playback logs now record audio format changes reported by the TV and gaps between player updates.

## [0.8.1](docs/releases/0.8.1.md)

- **Best for this TV** handles more LG responses for 4K, HDR and Dolby Vision. Noir checks incomplete results again on the next launch.
- On webOS 3 and 4, Noir adjusts video placement to the display and forwards complete HDR10 mastering data to the player. On webOS 5 and later, it identifies remote HLS playlists so live channels can start more reliably.
- Auto now distinguishes more sound outputs. **Settings → About → This TV** retries the model lookup on firmware that rejects the combined request.
- After a reconnect, Noir waits for the audio track list before restoring your selection. If the TV is already playing that track, Noir leaves it alone.

## [0.8.0](docs/releases/0.8.0.md)

- **Live TV → Sport** shows upcoming programmes and Formula 1 session times. Choose **Remind me** and keep Noir open. Each profile has its own reminders and recent channels.
- Search ranks closer title matches first and checks more addon catalogues in groups. Press **OK** on a matching channel or programme to tune in live. Phone Search can load more results and retry failed searches.
- Resume shows the episode and time left when known. Continue Watching keeps focus as the row changes. **My List → In progress** and **Watched** include unsaved titles, and the calendar keeps shows you follow between episodes.
- Original audio is preferred by default. Saved series choices take priority. LG handles reordered tracks and can use a supported MKV track missing from the TV’s list.
- A dropped live channel can reconnect at the current broadcast time, then try another link. Subtitles stay visible while a replacement loads. **Back** dismisses the next episode card.
- Settings explains each option, marks changes and lets you reset a section. Arabic text and keyboard navigation improved. Artwork retries after the network returns, and a delayed sign-in renewal is less likely to sign you out.
- Kept and shared logs omit more viewing details.

## [0.7.1](docs/releases/0.7.1.md)

- Sources gets priority over queued catalogue requests. A background addon check no longer interrupts a lookup when the provider list stays the same. If a request stalls, the picker keeps the results that arrived and offers a retry.
- When a Live TV link fails to start, Noir can try another recent link for the same channel before asking the addon again.
- The playback proxy retries an unreachable redirect destination once through the original link. When the converter exhausts its network retries, the player avoids repeating the same request with different audio or picture settings.
- Remote diagnostics now shows provider response times, redirect retries and error codes from nested LG messages. The Mac watcher can follow the log live.

## [0.7.0](docs/releases/0.7.0.md)

- Set a finish time in **My List → Pick for tonight** to find an unwatched film. Other unlocked profiles can share their favourite genres on this TV and join the pick.
- Use **TV Mix** to alternate between saved shows. Choose unwatched episodes in order or shuffle watched episodes for each show.
- Choose air date, DVD or another available episode order. **Next episode** follows the selection and keeps the original episode numbers.
- Press **Yellow** to jump to a sport or channel list on Live TV. **Blue** shows what’s on now and next. The channel buttons follow the guide order. **A–Z** sorts loaded channels and addon catalogues.
- In **Sources**, mark release groups as preferred or avoided to break ties. **Clear filters** keeps your saved preferences.
- Best no longer favours IMAX or Encore by default. When a better file arrives, focus stays on Best until you move to another file.
- Long titles in Search wrap to two lines. Clicking Clear now works after typing on a keyboard. Menus, player controls and focus highlights have a new look.
- Fixed a playback error where a failed download could leave part of a scene missing. The player can now retry the interrupted segment.

## [0.6.5](docs/releases/0.6.5.md)

- On LG, select **Search** or press Green while browsing to open the TV keyboard in one step. Noir ignores a duplicate opening press and tries once more if the keyboard disappears immediately. Back keeps your text. Press OK in the search field to reopen the keyboard or Yellow to use Noir’s keys.
- Search accepts dictated text even if the LG keyboard briefly disappears. When you submit a search, focus moves to the first result as soon as it arrives. Later replies keep the selected title in focus.
- A search sent from your phone, a suggestion or a recent search clears the old posters immediately.
- Paused playback clears the controls and dimming after eight idle seconds. Episode checkmarks refresh when you return to the series page.
- **Best for this TV** stays above the unfiltered list with **Preserve addon order** enabled. On Home, the hold-OK outline follows the expanded card.

See the [upstream review](docs/research/upstream-after-0.6.4.md) for sources and TV test notes.

## [0.6.4](docs/releases/0.6.4.md)

- Auto audio prefers playable Atmos in the selected language. It matches audio tracks even when LG lists them out of order and can switch once when LG reports a better track shortly after playback starts. Manual choices take priority.
- Auto can try one alternate route for a validated Dolby Vision 8.1 file that starts in HDR10. Compatible Dolby Vision 8.1 video can also keep its Dolby metadata during DTS-to-AC-3 conversion.
- Converted streams can recover from interrupted reads after a redirect. Stats for nerds and Share logs show converter throughput, estimated demand and read-ahead. Share logs retains up to 48 recent playback events.
- With preview volume set to **Muted**, LG plays video-only browsing clips or keeps the artwork on screen if the clip can’t be prepared.

## [0.6.3](docs/releases/0.6.3.md)

- Press Red in Sources to find **Atmos in file**, including tracks that may need conversion or be in another language. **Best for this TV** accounts for preferred audio languages when estimating Atmos playback. In-player badges update from the TV’s report for the active track.
- Updated FreeType and HarfBuzz, which read embedded subtitle fonts and shape text, along with FriBidi, cJSON and libwebp.
- The converter checks the video for matching Dolby metadata before signalling Dolby Vision 8.1 and retains HDR10 PQ when the base picture supports it.
- When Noir has to estimate the **Next Episode** timing, the prompt appears at most 15 seconds before the end. A known credits marker still sets the timing.
- **Force original language** can use an IMDb ID supplied by an addon to look up the original language for more shows, including anime.
- The TV can reuse a local connection to request consecutive converted segments.
- Torrent playback lifts its download cap when the buffer runs low and avoids downloading discarded pieces again until playback requests them.

## [0.6.2](docs/releases/0.6.2.md)

- The Dolby badges and Red button filters now account for AC-3 conversion, HDR10 fallback and changes to your sound output.
- Sources checks for a separate DD+ Atmos track even when an addon lists plain AC-3 first.
- Picture ranking favours higher bitrates among similar files that fit your connection. **May buffer** flags files with little room for bitrate peaks.

## [0.6.1](docs/releases/0.6.1.md)

- Home keeps the selected shelf in view when recommendations or addon catalogues refresh.
- Press Back twice quickly to exit playback from a player menu or Sources. One press still leaves unobstructed video.
- Starfish is on by default for compatible SDR MKVs. Turn it off under **Settings → Playback** to use the regular LG player.

## [0.6.0](docs/releases/0.6.0.md)

- Scan a QR code to paste a Gemini key from your phone. The TV asks before saving it, and you choose separately whether to allow requests.
- Restart the current file from the Audio menu if sound drops out. Changing speakers clears stale Atmos readings. Auto checks receiver formats before choosing TrueHD.
- Select embedded PGS subtitles on supported MKVs. Noir keeps the original lettering, colours and position.
- Converted streams adjust read-ahead to connection speed and available memory. The experimental Starfish player is off by default.
- Shared logs keep recent sound changes, buffering and seek timings together. Translucent panels and subtitles use fewer graphics operations.

## [0.5.0](docs/releases/0.5.0.md)

- Replay a line with temporary captions, search dialogue, display two subtitle tracks or save a scene. Blue sets a sleep timer.
- Filter sources by resolution, cache status and language. Retry an addon that failed. Next episode selection takes the audio language and previous provider into account.
- Set a Nuvio list status, filter by runtime and sort by IMDb rating. Pin collections to Home and use the channel keys on Live TV.
- Watch Together lets a Nuvio profile host or join a room. Each viewer opens their own copy.
- Read summaries of watched episodes or ask Gemini for a recap with your own key. Movie pages can flag scenes in the credits.
- Fixed stalled webOS loads, a pointer left over the picture, nested glass panels, low-memory image handling and failed saves during sign-out.

## [0.4.6](docs/releases/0.4.6.md)

- Hold OK on a movie or a Continue Watching episode to open **Choose source**. The same picker is available during playback, with the current file marked **Now playing**.
- Press Blue to filter by edition and Red to narrow the results to Dolby Vision, Atmos or both. Yellow sorts by quality, file size or upload date.
- Set a favourite cut under **Settings → Preferences → Preferred edition**. Noir recognises 15 edition labels and keeps room for different cuts in long lists.
- A late addon reply can no longer change which file you’re pressing OK on.
- Search tries the LG keyboard first. If the TV can’t open it, Noir’s keyboard takes over.
- The Magic Remote pointer now ignores small movements by default. In **Settings → Appearance**, you can also turn off hover, disable the pointer or restore the original response.

## [0.4.5](docs/releases/0.4.5.md)

- Open **Release calendar** from My List to see when episodes air. Press OK on a listing to open that episode without playing it.
- Pick audio or subtitles for a series once. Noir remembers your choices for later episodes in the same profile.
- Turn on **Seek previews** to see a thumbnail as you move along the timeline on supported streams.
- **Wait for all addons** gives slower sources a chance to appear before autoplay picks a stream.
- The TV icon and startup screen share a new silver and blue N.

## [0.4.4](docs/releases/0.4.4.md)

- The webOS Home screen now shows **Nuvio** so you can try saying **“Open Nuvio”**. Look for **Nuvio Noir** in Homebrew Channel as before.
- If your addons return no streams, select **Try again** with OK or the pointer. You can stay on the episode while Noir checks again.
- Leaving the app saves your progress right away. If you switch apps while a video is still loading, Noir keeps your previous position.
- For high-bitrate video, the converter can open up to four connections when two can't keep up. If playback keeps stalling in the first five minutes, Noir can switch back to the original file when the TV can play its audio.
- Fixed a seek that could get stuck during conversion and a webOS playback error with stream addresses containing quotes or backslashes.
- Noir can open Home while it waits for the TV's language settings. After 30 seconds without input, a still Home screen redraws less often.
- Phone setup keeps your TMDB key and Trakt ID out of the URL. The phone connection still uses unencrypted HTTP. Use a network you trust.
- Noir limits how much memory it uses for each addon response. It also checks for out-of-range timestamps in subtitle files.
- **Report a problem** opens the new bug form. The [contributor guide](CONTRIBUTING.md) explains how to test a fix and send a pull request.

See [what came from Better Stremio 3.3.0](docs/research/upstream-0.4.4.md).

## Releases

| Release notes | What changed |
| --- | --- |
| [0.4.3](docs/releases/0.4.3.md) | Scroll through What’s new, open Filters with Blue and move between seasons with the arrows. Imported TMDB keys now stay with the active profile. |
| [0.4.2](docs/releases/0.4.2.md) | Cached subtitles keep working if the server stops responding. An expired stream link no longer costs you your place. |
| [0.4.1](docs/releases/0.4.1.md) | If webOS can't start a file, Noir can try a different container. Trailers and previews start muted by default. |
| [0.4.0](docs/releases/0.4.0.md) | Discover gained filters and sorting. **Debrid only** also applies when you resume a title or play the next episode. |
| [0.3.0](docs/releases/0.3.0.md) | The stream list groups sources by resolution and highlights **Best for this TV**. |
| [0.2.1](docs/releases/0.2.1.md) | Remote diagnostics became available on your home network. Signing out on the TV leaves your phone signed in. |
| [0.2.0](docs/releases/0.2.0.md) | Noir moved to Better Stremio / Origin 3.1.0, put Nuvio sign-in first and added Dolby Vision and Atmos playback options. |
