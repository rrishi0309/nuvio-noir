# Compatibility

Noir ships one [ARM IPK for LG webOS TVs](../README.md#install-on-an-lg-tv). You can try it on OLED and LCD models. Check the webOS version installed on your TV, since updates can change it.

[Better Stremio / Origin](https://github.com/betterstremio/origin/blob/cfb30431d25a299e35ae845fe4a1d261755f3687/docs/compatibility.md) lists webOS 3 as its minimum. [Stremio Origin for webOS](https://github.com/stremio-origin/webos/blob/e1e99aaa8f97377f98ad588c192db43072861fc5/docs/compatibility.md) also collects reports from viewers. These upstream results help estimate where Noir might run. Only the last column describes Noir itself.

| Installed webOS | Upstream evidence | Noir playback evidence |
|---|---|---|
| 3.x | Origin users report success | Unconfirmed |
| 4.x | Both projects tested 4.4 | Unconfirmed |
| 5.x | Origin user reports success | [Brief audio dropouts reported on 5.6.9](https://github.com/rrishi0309/nuvio-noir/issues/14) |
| 6.x | Better Stremio tested an LG C1 on 6.5 | Unconfirmed |
| 22 | Origin users report success | Unconfirmed |
| 23 and 24 | Origin expects these to work | Unconfirmed |
| 25 | Origin users report success | Unconfirmed |
| 26 | Origin users report success | [An LG C6 on 11.2.0 played a Dolby Vision 8.1 MKV and reported Atmos](DOLBY.md#direct-observation-on-webos-1120) |

A successful test covers that setup and file. Codec support, HDR and audio passthrough can vary with the model, firmware and connected equipment.

## What Noir detects

You don’t need to pick a TV model. **Best for this TV** checks the panel resolution, HDR and Dolby Vision support. If the TV leaves out a display setting, Noir checks the broader model report and tries again on the next launch if the answer is still missing.

Leave **Settings → Audio → Sound system** on **Auto** to follow the output selected in webOS. Some TVs report built-in speakers even when wireless speakers are paired. Open **Audio** during playback to check the selected track.

On webOS 3 and 4, Noir checks the display size before positioning the picture and passes along complete HDR10 mastering data when available. On newer TVs, it identifies remote HLS playlists for the LG player. These changes follow [Stremio Origin’s webOS player](https://github.com/stremio-origin/webos/blob/e1e99aaa8f97377f98ad588c192db43072861fc5/src/platform/webos/video_webos.c). If the standard system report is missing, Noir checks the [alternate webOS release file used by Nuvio Native Legacy](https://github.com/iqui27/nuvio-native-legacy/blob/cfff24c5f7a6eab4e437e783c0547eec0dd99eef/src/webosver.c).

## Reporting your setup

Open **Settings → About** in Noir for the app version. Select **This TV** and look for the **LG webOS** line, `modelName` or `model_name` and, if available, `firmwareVersion`. If a field is missing or the app won’t start, check the TV’s own information screen.

In a [bug report](https://github.com/rrishi0309/nuvio-noir/issues/new?template=bug_report.yml), include those values and the shortest steps that reproduce the problem. For sound issues, mention the format shown under **Audio** during playback, which streams are affected and whether you use TV speakers, FlexConnect, HDMI ARC/eARC, optical or Bluetooth. Keep serial numbers, device IDs and the full report private.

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
