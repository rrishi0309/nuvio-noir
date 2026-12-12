# Compatibility

| webOS | Status |
|---|---|
| 3.x (2016 to 2017 TVs) | Should work, not tested yet |
| 4.x (2018 to 2019 TVs) | Tested on webOS 4.4 |
| 5.x | Should work, not tested yet |
| 6.x (2021 TVs) | Tested on webOS 6.5 (LG C1) by Better Stremio |
| 22 to 25 | Should work, not tested yet |
| 26 (2026 TVs, webOS TV 11.2) | Nuvio Noir's target (LG C6); not verified on the TV yet |

## When a file will not start

On webOS, the app tries the TV player first. If startup fails and a byte-range read confirms an MKV or MP4/MOV file, the app can try the same file once through FFmpeg. This keeps the H.264 or HEVC video intact. Supported audio can pass through unchanged. The converter can turn DTS, TrueHD, FLAC, ALAC, Opus and Vorbis into Dolby Digital stereo or 5.1. Conversion can lose immersive audio metadata.

This retry requires a readable file and a video format the TV can decode. If the server rejects the request with HTTP 400, select another source. On the TV, press OK at the error to try the next stream. Automatic picks already move to another stream when startup fails.

See [preview sound settings](previews.md) to adjust menu previews independently of a film.

## Install
- Download the `.ipk` from Releases and install it on a TV in Developer Mode.
