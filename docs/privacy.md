# Privacy

Noir saves your session, logs and crash reports on your device. The [README](../README.md#privacy) lists the services Noir contacts when you sign in, browse or play something.

## Episodes and playback

Noir keeps audio and subtitle choices for up to 100 series per profile on this device. **Settings → Preferences → Clear saved tracks** removes those choices. To stop saving new choices, turn off **Remember tracks by series**.

Each profile keeps its recent channels, programme reminders, titles hidden from viewing history and the times you marked titles watched on the phone locally on this device.

Opening the release calendar can ask your metadata providers for missing episode lists. The calendar uses the same providers as the series page.

Seek previews are off by default. If you turn them on, seeking or pointing at the timeline can request additional parts of the video from the stream host. The TV decodes each thumbnail locally and keeps it in memory.

Starting in 0.5.0, Noir saves up to 100 scene bookmarks per profile, with a limit of 12 per film or episode. Each bookmark contains a timestamp and a hash of the title and episode identifiers. Dialogue search runs on the subtitles already loaded on the TV. Addon health uses the requests you make while browsing and resets when you change profiles or quit.

## Shared movie picks

**Share my genres** is off by default. When you turn it on under **My List → Pick for tonight**, Noir saves up to six of the most common genres in your saved movies. Other unlocked profiles on this account and TV can include you in a pick. They can see your profile name. The picker uses your genres without opening your list or viewing history.

Turn off sharing in the same menu to remove the saved genres. To refresh them after changing your library, turn sharing off and back on. A PIN-protected profile can't participate.

Movie picks and TV Mix can ask your configured metadata providers for missing movie details and episode lists. Live TV can request dated programme listings from the channel addon. Episode orders can send a series identifier and episode group ID to TMDB when you use a TMDB key. Your mix, episode order and release group preferences stay with your profile on this device.

## Watch Together

Watch Together is off by default. Each Nuvio profile can turn it on under **Settings → Account**. When you start or join a room, Noir sends Nuvio your profile name, colour, profile number and a random identifier it keeps on this device for that profile. Nuvio handles room membership and playback updates.

Other people in the room can see who joined, what’s playing and playback activity. Room messages can include the title, episode, media identifiers, position and pause or seek events. Each viewer gets their stream from their own addons. Keep the invitation code private. Select **Leave party** to disconnect.

## Episode guide

Reading **Episode summaries** uses the show information on the TV. You can do this without a Gemini key.

For AI recaps and character notes, open **Settings → Keys → AI episode guide**, add your own key and select **Allow Gemini requests**. The TV stores the key **unencrypted** in this profile. Anyone with access to the app’s data files could read it.

On LG, **Use your phone** shows a single-use QR code for five minutes. Scan it on a trusted network. Your phone encrypts the key before sending it to the TV. The QR link carries the pairing secret after the `#`. Keep the code private. The page itself loads over HTTP, so someone who can change traffic on the network could replace it. Use the TV keyboard if you don’t trust the network.

Select **Save on this TV** within two minutes. Back, leaving the app or switching profiles discards an unconfirmed key. Replacing a key turns requests off until you allow them again.

Each time you choose an **Ask Gemini** action, Noir sends Google the key, the interface language and up to three episode summaries. It picks aired episodes marked watched up to your selection. Summaries can identify the show and reveal plot details. The request leaves out your account, stream links and library. Responses can include errors or spoilers.

**Turn off Gemini requests** keeps the key on the TV. **Remove Gemini API key** deletes it from this profile and turns requests off.

## Search on the TV

Title searches can send your query to up to 64 eligible addon catalogues in batches. Live TV search and Sport request channel lists and programme times from your configured addons. Noir matches those listings on your device.

When you open **Live TV → Sport → Formula 1**, Noir can fetch the current season’s schedule from `api.jolpi.ca`. After the final race it can also request the next season. These requests omit your search terms, profile and viewing history.

When you open the LG keyboard, Noir shares the current query with it and receives text as you type. If the keyboard offers dictation, the TV handles voice input. Noir has no access to microphone audio through this feature. Your search addons receive the query as they do when you type.

## Phone pages

Use a network you trust. The links you scan on the TV use local HTTP, so the connection between your phone and the TV is unencrypted.

On webOS, search, Gemini and TMDB key entry, Trakt ID entry and collection import each have a separate link with a random token. A search link can only open the search page. Ask for a new link and the old one for that feature stops working. The Mac preview only accepts connections from a browser on the same Mac.

Starting with 0.4.4, your phone sends your TMDB key or Trakt ID in the request body. In 0.4.3, those details could appear in the URL. Both versions use local HTTP.

**Share logs** and **This TV** each give you a link that expires after 15 minutes. The TV report stays separate from the logs you share. [Remote diagnostics](DIAGNOSTICS.md) is off by default. You can turn it on for two or eight hours. The diagnostics feed stays on your home network.

When you cast on LG or Android, nearby apps on the same network can discover Noir. The reply includes the device name, network information, app version and pairing status. A paired phone can see what you're watching, read the playback position and control playback. These messages stay on your local network.

## Accounts and updates

Signing out of Nuvio on the TV leaves your phone signed in. For sign-in, profile locks and sync, Noir sends account requests only to the configured service. Nuvio may need the device name and type to create a QR sign-in session. If a Nuvio addon request fails, Noir logs the host name and HTTP status.

When you look for subtitles, the built-in service may receive the video ID, file size and hash. External addons can also receive the file name.

Noir checks for updates after startup and about every six hours while the app is open. The release server and GitHub fallback receive ordinary connection details and the app version. The request leaves out your account, device identifier and watch history. You choose when to download an update. Noir checks its SHA-256 digest before installing it.

## Crash information

**Report a problem** opens the GitHub bug form. It leaves the logs and device details on your TV. You decide what to include. If your operating system has its own crash reporter, its settings control what it sends.
