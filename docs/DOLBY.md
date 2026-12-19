# Dolby Vision and Atmos on the LG C6

The LG OLED65C6PUA running webOS 26 decodes DD+ Atmos (E-AC-3 JOC) for the
Sound Suite M5 speakers over FlexConnect. TrueHD Atmos requires a compatible
eARC receiver. Auto uses direct MKV playback for profiles 5 and 8 on firmware
release 10.3 and later. Stats shows the firmware release and whether the app
expects it to read Dolby Vision from MKV.

## Direct observation on webOS 11.2.0

With FlexConnect on, the C6 played a profile 8.1 MKV with E-AC-3 in Direct
mode. The TV reported Dolby Vision and **ATMOS** in both `audioInfo` (2.9 s)
and `sourceInfo` (3.5 s). Stats showed `declared=unavailable` because ACB
was unavailable. The TV recognised immersive audio on its own. The separate
JOC field remained unreported. This test can't tell us what a receiver
rendered or guarantee detection with other tracks, containers or firmware.

Keep Direct for eligible files. If a file already plays correctly, you
don't need to re-stream it just to get a declaration. The controls and
playback badge use the current audio report. The filename, the capabilities
of the source as a whole or a successful declaration alone can't confirm
what the selected track is playing. Leave Auto and the manual comparison
modes available for other routes. After switching languages, wait for a
fresh audio report and check again.

In Sources, the **Dolby Atmos** badge is an estimate for the current audio
setup. Press Red for **Atmos in file** if you also want to see files whose
addon lists Atmos on a track that may need conversion or may be in another
language. The **Audio** menu shows what webOS reports for the active track.

## Checking the Dolby Vision 8.1 fallback

Compare a known profile 8.1 file with an SDR file labelled as 8.1 and a file
missing its Dolby metadata. When the converter tries 8.1 signalling on a
fallback, only the valid 8.1 video should receive it. Check the selected route
in Stats and the Dolby Vision badge on the TV. Use a profile 5 file as a
separate comparison because it has its own routing.

## One evening on the TV

0. Put the TV on FlexConnect and set **Settings › Audio › Sound system** to
   **TV speakers or LG FlexConnect**.
   Turn on **Remote diagnostics** if someone is watching remotely.
   Turn on **Stats for nerds** in **Settings › About**. Set **Dolby Vision route**
   and **Atmos declaration** to **Auto**. Use **Reset Dolby Vision lessons** there
   before each run. Replay the exact file that previously missed Atmos and
   record the TV’s Dolby Vision badge, the speakers’ Atmos indicator, and a
   photo of Stats with the firmware release.
1. Use one profile 5 WEB-DL MKV with known DD+ Atmos for the route comparison.
   Play it with **Direct file**, then **Re-stream (fMP4)**. Keep the same DD+
   track selected and the declaration on **Auto**. Record the actual route, both
   indicators, and Stats after about 15 seconds. If either indicator is missing
   or the route falls back, try **Re-stream (TS)** and the fMP4 variants
   (**dvh1**, **muxed audio**, **8.1 signalling**) on the same file.
2. Use **Direct file** on the same profile 5 MKV or a profile 8 MKV with known
   DD+ Atmos. Reopen the file for each **Atmos declaration** setting,
   starting with **Auto**, then **Always for DD+**, **None** and finally
   **Don’t send the audio object**.
   Record the speakers’ Atmos indicator and the Stats **declared** and
   **audioInfo** lines each time.
3. On the route that showed both indicators, seek forward and back, compare
   lip sync and subtitle timing with Direct file, then exit and resume.
   Optionally repeat the route comparison on one indexed profile 7 MKV with
   DD+ Atmos. Auto can convert its video to profile 8.1 and copy the audio.
4. After closing playback, use **Settings › About › Share logs** to open and
   save the log on a phone on the same Wi-Fi. Keep the `[dv] summary` lines and
   any fallback messages with the Stats photos. Reset lessons again, return the
   route and declaration to **Auto**, and replay the opening file.

The host CMAF tests check Dolby configuration, JOC signalling, audio packet
integrity, seek timing and empty audio fragments. You still need to check the
Dolby Vision badge, the speakers’ Atmos indicator and playback timing on the C6.
