# Using Nuvio Noir

[Installation](../README.md#install-on-an-lg-tv) · [Compatibility](compatibility.md) · [Privacy](privacy.md)

## Phone setup and playback

- **Paste your Gemini key from your phone.** Open **Settings → Keys → AI episode guide → Use your phone**, scan the code and tap **Send to TV** after pasting your key. Confirm on the TV, then select **Allow Gemini requests**. Use trusted Wi-Fi. [How the TV stores your key](privacy.md#episode-guide)
- **If only Noir goes silent**, open **Audio → Restart playback here** during a movie or episode. It keeps your place and track choices.
- **Switching devices?** On LG TVs, Noir saves your place locally during playback. With a Nuvio account, automatic library sync waits until you pause or leave the player. Give it a few seconds before you continue on another device.
- **Look for PGS** in Subtitles on Blu-ray MKVs. Image captions keep their original lettering and colours.

The [playback notes](releases/0.6.0.md) cover buffering, the experimental Starfish player and what to look for in a sound report.

## Useful controls

See the [0.5.0 guide](releases/0.5.0.md) for watch parties and more shortcuts.

- During a movie or episode, **Red** replays ten seconds with captions, **Green** toggles subtitles, **Yellow** saves a scene and **Blue** opens the sleep timer. Change the buttons in **Settings → Playback**.
- Open **More → Search dialogue** to find a line in the loaded subtitles. Open **More → Saved scenes** to revisit a bookmark.
- Press **Blue** on a saved Nuvio title in My List to change its status. Above the list, you can filter by status or runtime.
- Pin collections in **Settings → Appearance → Home rows**.
- **Watch Together** and Gemini recaps are optional. See [what each one shares](privacy.md#watch-together) before turning them on.

## Remote shortcuts

- **Check upcoming episodes.** In My List, press Yellow or select **Release calendar** above the filters. Left and Right change the month. Up and Down select an episode. Press OK to open its details or Green to return to this month.
- **Change the source.** Hold OK on a movie or a Continue Watching episode, then select **Choose source**. During playback, open **Sources** to change files at the current position. Different cuts may put the same scene at different times.
- **Dictate a search.** Select Search or press Green while browsing. If the LG keyboard offers a microphone, select it to speak. Back keeps your text. Press OK in the search field to reopen the keyboard or Yellow to use Noir’s keys. You can also scan the QR code from a phone on the same network and use the phone keyboard’s microphone.
- **Adjust the pointer.** Go to **Settings → Appearance → Magic Remote pointer**. **Steady** ignores small movements and waits briefly before moving focus. **Click only** lets you point and click without changing focus as you pass over other titles. **Off** keeps the arrow keys, OK and the wheel. **Immediate** restores the original response.
- **Browse an addon.** Press Blue on its shelf. Once you're in the catalogue or Discover, Blue opens Filters from any row. Back discards your edits and returns to the poster you were on. Use F4 in the Mac preview.
- **Change seasons.** At the last episode, press Right again to go to the next season. At the first episode, press Left to go back a season. Holding the arrow stops at the end of the row. The directions reverse in right-to-left layouts.
- **Read older release notes.** Go to Settings → About and press Up from the first option to reach What’s new. Scroll with Up, Down or the wheel. Channel Up and Channel Down move a page at a time.

## Live TV

Search includes channels and programmes alongside movies and shows. **Live TV → Sport** shows the next 24 hours of listings and the Formula 1 weekend. Keep Noir open to see reminders.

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

Noir tries [Starfish playback](compatibility.md#starfish-playback) first on compatible SDR MKVs. To use the usual LG player for those files, turn off **Starfish playback** under **Settings → Playback** and reopen the video.

For Dolby Vision and Atmos, [check what your TV reports during playback](DOLBY.md). The guide includes an example from an LG C6 with FlexConnect speakers.

Nuvio Noir is an independent, unofficial project. Nuvio, Stremio, Dolby and LG are trademarks of their owners.
