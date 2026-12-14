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

On webOS, the app tries the TV player first. If playback fails to start and a byte-range read confirms an MKV or MP4/MOV file, the app can retry the same file once through FFmpeg. The file must be readable and the TV must be able to decode the video.

FFmpeg keeps the H.264 or HEVC video intact and can pass supported audio through unchanged. It can convert DTS, TrueHD, FLAC, ALAC, Opus and Vorbis to Dolby Digital stereo or 5.1. Conversion can lose immersive audio metadata.

If the server rejects the request with HTTP 400, select another source. Press OK when the error appears on the TV to try the next stream. If the app picked the stream automatically, it moves on to another stream when playback fails to start.

See [preview sound settings](previews.md) to adjust menu previews independently of a film.

## Install
- Download the `.ipk` from Releases and install it on a TV in Developer Mode.
