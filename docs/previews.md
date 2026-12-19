# Previews

Pause on a card and an IMDb clip plays for about a minute. If there’s no clip for that title, the app plays the trailer from IMDb instead. These previews work without stream addons.

Previews start muted by default. **Settings → Playback → Preview volume** lets you turn on sound, starting at 5%. If you previously chose a volume, the app keeps it. This setting leaves movie sound and the TV volume alone.

On LG TVs, **Muted** gives the player a video-only version of each MP4 clip or trailer. If Noir can’t read the track list, the artwork stays on screen. Trailers you open yourself still play with sound.

Use **Settings → For You → Preview on focus** to choose what plays. **Settings → Playback → Background previews** turns previews on or off.

## The title itself

Choose **The title itself** under **Preview on focus** to play 30 seconds of the film without sound, starting after the opening credits. This mode uses the TV’s volume control for the individual stream and waits for confirmation before playing. **Only use it with a self-hosted AIOStreams or another provider with no public rate limit.** The app asks you to confirm before turning it on.

Each time you pause on a card, the app asks your addons for links, just as it does when you press Play. Public instances count those requests against your limit. ElfHosted's free addons allow 100 requests per internet connection, then one more per minute. Once you run out, the stream list shows only a "rate-limit exceeded" entry and you can't start a film. If an addon reports that you've reached its limit, previews switch to IMDb for the next 30 minutes.

If you host AIOStreams yourself, set `DISABLE_RATE_LIMITS=true`. By default, AIOStreams allows 10 stream requests every 15 seconds. Your debrid service still has its own limits.
