# Privacy

The [README privacy section](../README.md#privacy) lists Nuvio Noir's external services and what each is used for.

## Phone pages

On webOS, search input, TMDB key entry, Trakt ID entry and collection import each use their own local HTTP link with a random token. **Share logs** and **This TV** issue separate links that expire after 15 minutes. Opening a new link for the same feature revokes the previous link. A link for one feature cannot open any other phone page. The **This TV** report stays outside the shared log bundle. The Mac preview's phone server listens on loopback so you can open its links in a browser on the same Mac.

**Remote diagnostics** is off by default. When enabled for two or eight hours, its diagnostics traffic stays on the home network. [Remote diagnostics guide](DIAGNOSTICS.md)

Casting on LG and Android responds to compatible applications on the local network. The discovery reply includes device name and network information, app version and pairing state. A paired phone can see the current title and position and control playback. This network traffic stays between local devices.

## Accounts and updates

Nuvio Noir stores your session on the device. Signing out of Nuvio on the TV only ends the TV session. Signing in, using a locked profile, or syncing an account sends the information required by the selected service. A Nuvio sign-in can send the device's name and type to create the QR session. Account requests only go to the configured service endpoints. Nuvio addon failure logs include the hostname and HTTP status. A built-in subtitles request may send a video ID, size and hash, and an external addon can receive the file name as well.

The automatic update check runs after startup and about every six hours while the app stays open. The release manifest and GitHub fallback receive ordinary connection and app-version information. They receive no account, device identifier or watch history. Downloading an update is a separate action and verifies the package's SHA-256 digest.

## Crash information

The app stores logs and crash details locally. **Report a problem** opens a plain link to this project's issues. It includes no device information or logs. On platforms that have their own crash reporter, OS settings govern what the OS sends.
