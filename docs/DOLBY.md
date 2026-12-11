# Dolby Vision and Atmos on the LG C6

The LG OLED65C6PUA with Sound Suite M5 speakers over FlexConnect decodes audio in the TV.
Use **E-AC-3 JOC (DD+ Atmos)** for the checks below. TrueHD Atmos requires a separate
eARC receiver that can accept it. Automatic selection favors playable Dolby Vision
and Atmos within the existing bandwidth and language rules.

On webOS 10.3 and later, Auto plays profile 5 and 8 MKVs directly. The developer
route setting can force a profile 5 re-stream. Auto tries fMP4 for indexed profile 7
with copyable audio, then MPEG-TS and the original file if necessary. Profile 7
re-streaming converts the picture to single-layer 8.1 and copies DD+ audio.

## One session on the C6

1. Put the TV on FlexConnect and set **Settings › Audio › Sound system** to
   **Auto**. In **Settings › About**, turn on **Stats for nerds** and leave
   **Dolby Vision route** on **Auto**.
2. Play a profile 5 MKV and a profile 8.1 MKV with DD+ Atmos. For each, verify
   that Stats shows **Direct**, the TV shows its Dolby Vision badge, and the
   Sound Suite indicates Atmos. Record the Stats immersive value even if it
   says `unreported`. If Auto selects plain audio from a file with both tracks
   in the preferred language, pick its DD+ Atmos track and record both results.
3. Use one indexed profile 7 MKV with a known DD+ Atmos track for all route
   comparisons. Select **Re-stream (fMP4)**, reopen the same file, and record the
   route Stats actually shows, the TV's Dolby Vision badge, and the Sound
   Suite's Atmos indicator. Save the `[dv]` fallback line if the route changes.
4. Reopen the same profile 7 file with **Direct file** as the audio control and
   **Re-stream (TS)** as the re-stream baseline. If the first fMP4 run misses
   either format, try **Re-stream (fMP4, dvh1)**, **Re-stream (fMP4, muxed audio)**,
   and **Re-stream (fMP4, 8.1 signalling)** in order. Keep the same track selected.
   Back dismisses the preference question without choosing a format.
5. On the best route, seek forward and back, check lip sync and subtitle timing
   against Direct file, then exit and resume. If possible, repeat the winning
   fMP4 test with the profile 5 MKV. Return the route setting to **Auto** and check
   that the saved preference under **Settings › Audio** takes effect when offered.

## Verification limits

Host tests check the fMP4 playlists and Dolby configuration boxes, JOC signalling,
unchanged audio packets, seek timing, MPEG-TS conversion and the profile 7 RPU rewrite.
LG playback, the Atmos indicator, and AV and subtitle timing on the C6 are still
unverified. The reported profile in Stats comes from the app's container reading
or remux decision. Use the TV badge to verify the display mode.

The webOS 10.3 direct-play threshold and the risks of declaring
`DolbyHdrInfo` in a URL load come from firmware research. Verify the threshold
with the two direct MKVs above. The app reads `audioInfo` for the TV's immersive
report. The native ACB path also declares `ATMOS` for the selected JOC track
when the firmware exposes ACB. [URI playback reference](https://github.com/Rofocale11/nuvio-native/blob/main/docs/uri-mode.md) · [Dolby Vision reference](https://github.com/Rofocale11/nuvio-native/blob/main/docs/dolby-vision.md)
