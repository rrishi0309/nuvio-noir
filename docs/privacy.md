# Privacy

Noir saves your session, logs and crash reports on your device. The [README](../README.md#privacy) lists the services Noir contacts when you sign in, browse or play something.

## Episodes and playback

Noir keeps audio and subtitle choices for up to 100 series per profile on this device. **Settings → Preferences → Clear saved tracks** removes those choices. To stop saving new choices, turn off **Remember tracks by series**.

Opening the release calendar can ask your metadata providers for missing episode lists. The calendar uses the same providers as the series page.

Seek previews are off by default. If you turn them on, seeking or pointing at the timeline can request additional parts of the video from the stream host. The TV decodes each thumbnail locally and keeps it in memory.

## Search on the TV

When you open the LG keyboard, Noir shares the current query with it and receives text as you type. If the keyboard offers dictation, the TV handles voice input. Noir has no access to microphone audio through this feature. Your search addons receive the query as they do when you type.

## Phone pages

Use a network you trust. The links you scan on the TV use local HTTP, so the connection between your phone and the TV is unencrypted.

On webOS, search, TMDB key entry, Trakt ID entry and collection import each have a separate link with a random token. A search link can only open the search page. Ask for a new link and the old one for that feature stops working. The Mac preview only accepts connections from a browser on the same Mac.

Starting with 0.4.4, your phone sends your TMDB key or Trakt ID in the request body. In 0.4.3, those details could appear in the URL. Both versions use local HTTP.

**Share logs** and **This TV** each give you a link that expires after 15 minutes. The TV report stays separate from the logs you share. [Remote diagnostics](DIAGNOSTICS.md) is off by default. You can turn it on for two or eight hours. The diagnostics feed stays on your home network.

When you cast on LG or Android, nearby apps on the same network can discover Noir. The reply includes the device name, network information, app version and pairing status. A paired phone can see what you're watching, read the playback position and control playback. These messages stay on your local network.

## Accounts and updates

Signing out of Nuvio on the TV leaves your phone signed in. For sign-in, profile locks and sync, Noir sends account requests only to the configured service. Nuvio may need the device name and type to create a QR sign-in session. If a Nuvio addon request fails, Noir logs the host name and HTTP status.

When you look for subtitles, the built-in service may receive the video ID, file size and hash. External addons can also receive the file name.

Noir checks for updates after startup and about every six hours while the app is open. The release server and GitHub fallback receive ordinary connection details and the app version. The request leaves out your account, device identifier and watch history. You choose when to download an update. Noir checks its SHA-256 digest before installing it.

## Crash information

**Report a problem** opens the GitHub bug form. It leaves the logs and device details on your TV. You decide what to include. If your operating system has its own crash reporter, its settings control what it sends.
