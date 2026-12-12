# Previews

Rest on a card and a short clip plays for about a minute. Clips and trailers come from IMDb. A title with no clip plays its trailer. These previews work without stream addons.

Previews start muted by default. **Settings → Playback → Preview volume** lets you turn on sound, starting at 5%. If you previously chose a volume, the app keeps it. This setting leaves movie sound and the TV volume alone.

Use **Settings → For You → Preview on focus** to choose what plays. **Settings → Playback → Background previews** turns previews on or off.

## The title itself

Preview on focus also offers The title itself: the film, past its opening credits, silent, for 30 seconds. **Only use it with a self-hosted AIOStreams or another provider with no public rate limit.** The app asks you to confirm before turning it on. If an addon reports that its rate limit is reached, previews use IMDb for the next 30 minutes. It asks your addons for links as soon as you pause on a card, the same request Play makes, and public instances count those requests. ElfHosted's free addons give each internet connection 100, then one more a minute, and once they run out the stream list only shows a "rate-limit exceeded" entry, so films you actually want to watch stop playing too. If you host AIOStreams yourself, set `DISABLE_RATE_LIMITS=true`, because by default it allows 10 stream requests every 15 seconds. Your debrid service has its own limits either way.
