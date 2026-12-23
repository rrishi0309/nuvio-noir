# LG TV compatibility

[Install Nuvio Noir](../README.md#install-on-an-lg-tv) using the same ARM package on LG OLED and LCD TVs. Picture and sound depend on the model, the installed webOS version and what’s connected to the TV.

## What Noir detects

You don’t need to pick a TV model. **Best for this TV** checks the panel resolution, HDR and Dolby Vision support. If the TV leaves out a display setting, Noir checks the broader model report and tries again on the next launch if the answer is still missing.

Leave **Settings → Audio → Sound system** on **Auto** to follow the output selected in webOS. Some TVs report built-in speakers even when wireless speakers are paired. Open **Audio** during playback to check the selected track.

On webOS 3 and 4, Noir checks the display size before positioning the picture. For HDR10 films, it passes the mastering data to the player when the full set is available. On webOS 5 and later, Noir tells the player when a link points to an HLS playlist.

## Playback reports

These are the results we have from TVs running Noir. We still need reports from other models and webOS versions.

| TV and software | What happened |
| --- | --- |
| webOS 5.6.0 with TV speakers or a Vizio soundbar over HDMI ARC | A viewer reported [brief audio dropouts](https://github.com/rrishi0309/nuvio-noir/issues/14) about every three minutes on both outputs. The [five-minute log](https://github.com/rrishi0309/nuvio-noir/issues/14#issuecomment-7992938748) shows Direct playback with Dolby Digital Plus 5.1 and no recorded stalls or reconnects. |
| LG C6 running webOS 26, release 11.2.0 | The TV [played a Dolby Vision 8.1 MKV and reported Atmos](DOLBY.md#direct-observation-on-webos-1120) with FlexConnect speakers. |

## Reporting your setup

Open **Settings → About** in Noir for the app version. Select **This TV** and look for the **LG webOS** line, `modelName` or `model_name` and, if available, `firmwareVersion`. If a field is missing or the app won’t start, check the TV’s own information screen.

In a [bug report](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml), include those values and the shortest steps that reproduce the problem. For sound issues, mention the format shown under **Audio** during playback, which streams are affected and whether you use TV speakers, FlexConnect, HDMI ARC/eARC, optical or Bluetooth. Keep serial numbers, device IDs and the full report private.

## If the sound cuts out

On webOS 5.6.x, leave **Settings → Audio → Sound system** on **Auto** and play the same stream as usual. If the TV reports SDR video and plain Dolby Digital Plus 5.1, Noir checks whether it can play that track as Dolby Digital 5.1. It does this automatically on compatible MKV and MP4 files. The picture may pause briefly near the start while the player switches over.

The conversion keeps all six channels but recompresses the audio. Noir keeps the video unchanged. It skips the switch for detected Atmos tracks, uncertain track matches, live channels and watch parties. If the check fails, the original stream keeps playing. If the TV rejects the converted stream, Noir goes back to the original at your place.

### If the problem continues

Try the same scene with the TV’s built-in speakers, then switch back to your soundbar. Leave the stream and audio track unchanged. If the dropouts are intermittent, play long enough to cover the usual gap between them. Note whether the picture pauses too.

Note the time on the movie’s progress bar when the sound cuts out. Open **Audio** and check the selected track. If the same file offers a different format, such as AAC or Dolby Digital, replay the same stretch with that track. The startup badge alone can’t tell you what the soundbar received.

After the test, open **Settings → About → Share logs**. Include the [playback section](DIAGNOSTICS.md#reading-a-playback-report) and the times you noted. Keep the QR code and sharing link private.

## When a file will not start

Except for [eligible Starfish files](#starfish-playback), the app tries the LG player first. If playback fails to start and a byte-range read confirms an MKV or MP4/MOV file, the app can retry the same file once through FFmpeg. The file must be readable and the TV must be able to decode the video.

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

Follow the [Homebrew Channel or Developer Mode instructions](../README.md#install-on-an-lg-tv).
