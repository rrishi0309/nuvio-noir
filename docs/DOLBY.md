# Dolby Vision and Atmos on the LG C6

The LG OLED65C6PUA running webOS 26 decodes DD+ Atmos (E-AC-3 JOC) for the
Sound Suite M5 speakers over FlexConnect. TrueHD Atmos requires a compatible
eARC receiver. Auto uses direct MKV playback for profiles 5 and 8 on firmware
release 10.3 and later. Stats shows the firmware release and whether the app
expects it to read Dolby Vision from MKV.

## Direct observation on webOS 11.2.0

A Direct profile 8.1 MKV with E-AC-3 showed Dolby Vision and **ATMOS** in
both `audioInfo` (2.9 s) and `sourceInfo` (3.5 s) on the C6 with FlexConnect.
Stats showed `declared=unavailable` because ACB was unavailable. The TV
recognised immersive audio on its own. The independent JOC field remained
unreported. This observation does not establish what a receiver rendered
or guarantee detection with other tracks, containers or firmware.

Keep Direct for eligible files. There is no need to re-stream a working
file just to obtain a declaration. The controls and playback badge use
the current audio report. A filename, a source-wide capability, or a
successful declaration alone cannot confirm what the selected track is
playing. Leave Auto and the manual comparison modes available for other
routes. Repeat after a language switch and wait for a fresh audio report.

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
   DD+ Atmos. Reopen it under each **Atmos declaration** setting in order
   **Auto**, **Always for DD+**, **None**, **Don’t send the audio object**.
   Record the speakers’ Atmos indicator and the Stats **declared** and
   **audioInfo** lines each time. Profile 8 always plays directly.
3. On the route that showed both indicators, seek forward and back, compare
   lip sync and subtitle timing with Direct file, then exit and resume.
   Optionally repeat the route comparison on one indexed profile 7 MKV with
   DD+ Atmos. Auto can convert its video to profile 8.1 and copy the audio.
4. After closing playback, use **Settings › About › Share logs** to open and
   save the log on a phone on the same Wi-Fi. Keep the `[dv] summary` lines and
   any fallback messages with the Stats photos. Reset lessons again, return the
   route and declaration to **Auto**, and replay the opening file.

The host CMAF tests check Dolby configuration, JOC signalling, audio packet
integrity, seek timing and empty audio fragments. The Dolby Vision badge, the
speakers’ Atmos indicator, and playback timing still need the C6 test.
