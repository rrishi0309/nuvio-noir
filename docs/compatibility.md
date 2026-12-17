# Compatibility

| webOS | Status |
|---|---|
| 3.x (2016 to 2017 TVs) | Should work, not tested yet |
| 4.x (2018 to 2019 TVs) | Tested on webOS 4.4 |
| 5.x | Should work, not tested yet |
| 6.x (2021 TVs) | Tested on webOS 6.5 (LG C1) by Better Stremio |
| 22 to 25 | Should work, not tested yet |
| 26 (2026 TVs, webOS TV 11.2) | Nuvio Noir targets the LG C6. Compatibility on the TV is still unverified. |

## When a file will not start

By default, the app tries the LG player first. If playback fails to start and a byte-range read confirms an MKV or MP4/MOV file, the app can retry the same file once through FFmpeg. The file must be readable and the TV must be able to decode the video.

FFmpeg keeps the H.264 or HEVC video intact and can pass supported audio through unchanged. It can convert DTS, TrueHD, FLAC, ALAC, Opus and Vorbis to Dolby Digital stereo or 5.1. Conversion can lose immersive audio metadata.

If the server rejects the request with HTTP 400, select another source. Press OK when the error appears on the TV to try the next stream. If the app picked the stream automatically, it moves on to another stream when playback fails to start.

See [preview sound settings](previews.md) to adjust menu previews independently of a film.

## Starfish playback

Noir tries Starfish first for compatible files. If you notice stuttering, sound out of sync or trouble seeking, turn off **Settings → Playback → Starfish playback (experimental)** and reopen the file. The playback log shows which route ran. In version 0.6.0, Starfish was off by default.

On compatible LG firmware, Noir can read a direct MKV and feed the compressed audio and video to the TV. It needs a server that honours byte ranges and a file with one 8-bit SDR H.264 or HEVC video track and one AAC-LC, AC-3 or plain E-AC-3 audio track. Dolby Vision, HDR, Atmos, multiple soundtracks, live channels and converted streams use the usual playback routes.

If the file doesn’t qualify or playback stalls, Noir tries the LG player at the current position. If the first decoder fails to release, Noir stops with an error to avoid running both at once. Picture quality, lip sync and seeking still need testing on LG hardware.

## Blu-ray captions

On LG, an embedded **PGS** track can be the primary subtitle on an MKV. Select a text track for the second language or to search dialogue. Large or unusually complex bitmap captions can exceed the player’s memory limits. Try a text subtitle if lines are missing.

## Install
- Download the `.ipk` from Releases and install it on a TV in Developer Mode.
