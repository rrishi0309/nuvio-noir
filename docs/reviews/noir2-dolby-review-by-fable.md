# Review: the Dolby Vision + Atmos port on noir2

Reviewed: the six commits merged at `42de54b3` (`6ff8f1b1` … `f2d66359`), diffed against `c89f6667`.
Reviewer: Fable. Date: 2026-12-11. No app code was changed.

## Verdict

**Ready for the on-TV test after the three must-fix items; not ready to release as "Atmos fixed".**

Nothing in the port makes Dolby Vision + DD+ Atmos less likely on the C6 than the base did for a profile 5 or 8
MKV: those still play directly, and the ACB declaration is never worse than the base's fixed `none`. The risks
are in the new fMP4 route (two proxy bugs I reproduced on the Mac) and in one default-track rule that can pick a
commentary. The most important gap is not a bug: on direct play the app declares `ATMOS` only when the track's
**name** says Atmos, so the owner's commonest file (a WEB-DL whose DD+ track is unnamed) is bound exactly as the
base bound it.

## What I ran

| Check | Result |
|---|---|
| `tools/build.sh mac`, `tools/build.sh webos` | Both build. No new warnings in the files this change touches. |
| `bash tests/run-all.sh` | 13 of 17 groups pass as run. `best/early.sh`, `mkvidx`, `subs` failed only because this Mac's SDL2 headers are not on the default include path; with `CPATH=/opt/homebrew/include` all three pass. |
| `tests/nuvio/run.sh` | `merge` and `home` pass. The `store` test aborted once and hung once on this Mac. Neither it nor `src/core/store.c` is in this diff; I did not find the cause. |
| `tests/dts/cmaf.sh` (after `tools/build-ffmpeg.sh mac`) | Passes. |
| My own probes against the real proxy and converter | Reproduced must-fix 1 and 2 below. Harness and fixtures were temporary and are not committed. |

Not verifiable here: anything LG's player does. Every statement about the TV below is marked as a guess.

---

## Must fix before release

### 1. An audio request two segments ahead cancels the video segment in progress

`src/core/hproxy.c:1080`. For fMP4, any request more than one segment away from the running one is treated as
a seek: it sets `stop`, bumps `seek` (which drops every request already queued) and shuts the running socket.
The only exemption is an audio request whose fragment is already cached. Video and audio are separate
renditions with separate downloaders, so "audio is two segments ahead of video" is not a seek.

Reproduced: 40 s fixture, 4 MB video segments read at a realistic pace, audio downloader three segments ahead
with 0.6 s between requests. **5 of 17 responses were cut**; the proxy log shows `segment N (seek) … stopped`
for each video segment, then the same segment made again. With 0.25 s between audio requests, 1 of 13.

Whether LG's player fetches audio 4 s ahead of video is a **guess**, but it is the normal shape for a demuxed
rendition (small audio fragments, large video ones, separate buffers). If it does, the TV sees truncated video
segments on the default fMP4 route, and the likely end is a load error, a fall back to MPEG-TS, and (see
should-fix 4) a 14-day "fMP4 doesn't work" lesson.

Related cost, same cause: an audio request that arrives first waits 1 s (`:1090-1096`), then runs the whole
segment alone with the video discarded, and the video request reads it again.

Fix: decide "seek" per rendition. Keep the last video segment and the last audio segment requested, and stop
a run only when the **same** rendition jumps by more than one. An audio request should never stop a video run;
let it wait on `runMu`.

### 2. A segment with no audio packets kills the fMP4 route

`tools/dts/sbdts.c:1624-1627` returns `-1` with "an MP4 segment has no audio fragment" when a segment has
video but no audio. `hproxy.c:1145-1150` turns any `-1` with text into `copyFailed`, and
`player.c:3122` then calls `dts_conv_failed`.

Reproduced: 8 s of video with audio ending at 5 s. `3.m4s` came back truncated, `a3.m4s` empty, and the proxy
reported `pack_failure=1 … lesson_ready=1`. In the app that means: the stream is torn down mid-film, reloaded
as MPEG-TS, and `dv81Fmp4` is learned as "no" unless a "yes" was recorded earlier in the same playback.

Real files that trigger it: audio that ends before the last keyframe segment, or a gap in the audio track at
least one segment long. Uncommon, but the TV fetches the last segment well before the end, so the reload lands
during the final scene.

Fix: a segment without audio is valid. Write an empty audio fragment (a `moof` with no samples) or serve a
zero-length one, and do not set `fragmentTracks != 3` as an error for the audio side.

### 3. The default track can become a commentary

`src/screens/player.c:2412-2429` (`audio_file_default`). When the track chosen by language needs conversion,
**any** other track in that language that does not need conversion wins, with no look at channels or name.

Failing input (FlexConnect, so TrueHD does not pass): track 0 `A_TRUEHD` eng, default, 7.1; track 1 `A_AC3`
eng "Commentary" 2.0. `pick = 0`, quality −1; track 1 scores 1; the film starts with the commentary. The base
converted the TrueHD to AC-3 5.1. The same happens with a DTS-HD main track when DTS needs conversion, and
with an AAC, Opus or FLAC second track (quality 0 beats −1).

Fix: accept a stand-in only when it has at least as many channels as the pick, capped at 6
(`MkvAudio.channels` is there), and its name does not contain "comment", "description" or "AD". Otherwise keep
the pick and convert it as before.

---

## Should fix

### 4. A converter or source failure teaches "the TV can't play fMP4"

`player.c:3187-3190`. `dts_conv_failed` learns `dv81Fmp4 = no` whenever `hls_conv_lesson_ready()` is true,
and that is true after two segments made at speed (`hproxy.c:610-617`). It is also the path taken for a pack
failure (`player.c:3122`), which by definition is the converter's or the source's trouble: a debrid link that
expires mid-film, a Wi-Fi drop, or must-fix 2. One such event blocks fMP4 on Auto for 14 days
(`LEARNED_NO_DAYS`), unless the TV had already reported Dolby Vision in that playback.

Fix: pass the cause into `dts_conv_failed` and learn nothing on a pack failure. For a TV-side failure, keep
the rule, but require it on two separate playbacks before writing "no".

### 5. Forced test routes write the lessons Auto reads

`player.c:3153-3154` and `:3187`. The fMP4 lesson is written whenever `P.dts.fmp4 == DV_FMP4`, with no check
that the route is Auto. Step 3 of `docs/DOLBY.md` selects **Re-stream (fMP4)** by hand. If that run shows
HDR10 or fails, step 5 ("return to Auto and check") will no longer try fMP4, and the tester cannot tell why.
The Atmos lessons in `dv_immersive_tick` are correctly limited to Auto (`:3019`).

Fix: write `dv81Fmp4`/`dv5Fmp4` only when `dv_route() == DV_AUTO`, and add a "Forget what playback learned"
row next to the route setting.

### 6. On direct play, `ATMOS` is declared only for tracks named Atmos

`player.c:2239-2241` (`audio_hint_file`) and `video_webos.c:348-357`. The hint needs `aud_atmos_named`, which
reads the Matroska track name. Many WEB-DLs leave the DD+ track unnamed or call it "English". Then the bind
sends `none`, as the base did, unless the TV's own `sourceInfo`/`audioInfo` says `ATMOS` first. If the TV's
report merely reflects what was declared (**guess**), an unnamed JOC track never gets the flag, and the
owner's original symptom is unchanged for the commonest file.

This is not a regression, so it is not in must-fix. But it decides whether the port does anything for direct
play. Options, in order: (a) also use the stream's label (`best_audio_of(P.sname …)` already says
"EAC3 Atmos") when the file has one E-AC-3 track in the chosen language; (b) read the JOC flag from the first
E-AC-3 frame, as the converter already does (`avpriv_eac3_joc_complexity`); (c) the test switch in "The test
procedure" below, which tells you whether the flag matters at all.

### 7. Only the exact string `ATMOS` counts as Atmos

`video_webos.c:642` and `:697` use `strcasecmp(immersive, "ATMOS")`. Any other non-empty value, such as
"DOLBY_ATMOS" (**guess**: I do not know every value the firmware emits), is treated as an explicit "not
Atmos": it raises the one-time question (`player.c:3030`) and writes an Atmos lesson. Use
`strcasestr(immersive, "atmos")`, and log the raw value once.

### 8. The media playlist lost its bounds checks

`hproxy.c:1008-1034`. The base guarded every append with `k < cap`. The new loop does not. `cap` allows 40
bytes a segment and each line is normally 22-30, so real files are safe. But `seg_dur` comes from the file's
index, and a crafted or corrupt file with very large timestamps makes each line longer than 40; once `k`
passes `cap`, `cap - k` wraps and `snprintf` writes past the allocation. Put the guard back (stop and return
404 when `k >= cap`). Same family: the master playlist sends `n` bytes from `pl[640]` without checking
`n < sizeof pl` (`:988-994`); my worst case is about 460 bytes, so this one is a nit.

### 9. The one-time question is spent even when nobody answers it

`player.c:4098` stores `dvAtmosAsked = true` before the card is drawn. Back, or any automatic dismissal (a
route retry, `audio_restore_native`), leaves the preference on "Ask once" and never asks again. Back on the
card itself works: it closes the card and leaves the film playing (`player.c:5960`). Set the flag only when a
button is chosen, or after an explicit Back.

Also: the question appears after a single report five seconds into playback. Given item 7 and how little is
known about when the TV updates `immersive`, wait for the same non-Atmos value on two readings a few seconds
apart.

### 10. The Atmos hint does not survive a reload of the same source

`video_webos.c:1173` clears the whole state, hint included, on every `start_load`. After a pipeline death
(`:1746-1752`) the track is restored with `video_select_audio(resume.aud)` but the hint is not, so the next
bind says `none`. Save and restore `atmosHint` with `resume.aud`.

---

## Nits

- `src/core/fmtfacts.c` (512 lines) is compiled only by its test. Nothing in the app calls it. Either wire it
  in or say in the file that it is waiting for the player strip.
- `dv7_defer_wanted` (`player.c:2794-2795`): `fel` and `mel` now count without a Dolby Vision word, so a title
  with the word "Mel" in its label waits for the file's head. Costs a short delay only. Put them back inside
  `dv && (…)`.
- eARC: `dv7_convert` returns early for a TrueHD track that passes (`player.c:2757-2758`), so a profile 7
  remux plays directly and the TV shows HDR10, while `best.c:861` still gives it the +92 Dolby Vision score.
  Not the owner's case. Either score profile-7-looking labels lower on an eARC path or say so in Settings.
- eARC: an unnamed TrueHD track scores 4, a DD+ track named Atmos scores 8 (`audio_file_default`), so the
  DD+ track wins over a TrueHD track that is probably Atmos too.
- `LANGUAGE="und"` and three-letter Matroska codes go into the master playlist; HLS asks for BCP 47. Harmless
  for one rendition.
- "DDPA5.1" in a release name is read as plain DD+ (`best.c:276`). Older than this change.
- `DOLBY.md` says "On webOS 10.3 and later"; the TV's Settings screen says "webOS 26". Say both.

---

## Checked and found correct

- **Profile 5 and 8 stay direct.** Profile 8 never reaches the converter: `dv7_wanted` returns 0 before it
  reads the route (`player.c:2735`). Profile 5 returns 0 on 10.3+ under Auto (`:2739`).
- **The 10.3 threshold.** `best_native_dv_mkv` parses `"LG webOS <major>.<minor>"` from
  `/var/run/nyx/os_info.json`; 11.x is true, 10.3 is true, 10.2 and an unreadable release are false. A false
  answer gives the base's behaviour, not a re-stream.
- **The fallback chain ends at the file.** fMP4 → MPEG-TS → original, no loop: `dv_retry_ts` clears `fmp4`
  first, `dvSeen` is reset when the TS stream starts (`:3098`), and a TS picture that is not Dolby Vision goes
  back to the file (`:3159`). Worst case before a picture: two 30 s opening waits.
- **The declaration follows the right track.** `set_audio` sets the hint and the selection with the same
  index; a pick from the TV's own list clears it; the re-streamed route declares index 0 of a one-track stream.
  A change after the bind is re-sent only for the bound session (`video_webos.c:470-472`).
- **Threads.** Sound-path callbacks arrive on the main thread through `plat_luna_pump`; the ARC probe hands
  its answer over under `mailMu`; `parse_audio_info` and the hint are under `mu`. The audio cache is written
  only under `runMu`. A closed client socket returns −2, not −1, so a seek does not count as a pack failure.
- **Buffers.** `acb_tell_audio` (160 bytes), the `EXT-X-MEDIA` line (192) and the load payload (length
  checked) have room. `audio_file_playable` skips unmapped tracks before indexing `native[]`.
- **Ranking, FlexConnect.** Scores from `best_rate` for real release names: DV + DD+ Atmos WEB-DL 621.8; DV +
  DD+ 5.1 587.8; HDR10 and HDR10+ with DD+ Atmos both 529.8; DV TrueHD Atmos remux 529.0 and flagged weak; a
  remux naming TrueHD Atmos and DD+ Atmos 566.3. The WEB-DL wins the pick.
- **Ranking, eARC.** With `SOUND_PASS_TRUEHD` the TrueHD Atmos remux scores 660.0 and wins.
- **Personal data.** New traffic is local only: `getSystemSettings` (sound keys), `getARCState`, the load's
  `mediaTransportType`, and the ACB audio line with the media id. Nothing new goes to the network. The new log
  lines carry route, profile, codec and the TV's flags, no addresses or titles. No keys, tokens or IP
  addresses in the diff.

---

## The test procedure in docs/DOLBY.md

It will show whether each route gives the badge and the Atmos light. It will **not** tell you why, and three
things can spoil the session:

1. **It cannot separate "the TV needs the `ATMOS` declaration" from "the TV finds JOC itself".** Add a
   developer setting beside the route: *Atmos declaration: Auto / Always for DD+ / None (as the base) / Don't
   send*. Play the same direct MKV under each. This is the one experiment that explains the owner's original
   report, and the only safe way to learn whether declaring `ATMOS` on a non-JOC track does harm.
2. **Steps 3 and 4 need a profile 7 MKV with a DD+ Atmos track.** Remuxes carry TrueHD, so most testers will
   not have one. Make the profile 5 WEB-DL the main fMP4 test (it is the only file that plays both Direct and
   forced through every route with a known Atmos track), and the profile 7 file the second. Note that profile
   8 cannot be forced through a route at all.
3. **Forced routes change what Auto does afterwards** (should-fix 5). Until that is fixed, the procedure
   should end with clearing the lessons, and say how.

Also add: a step 0 that replays the exact file on which Atmos was missing on the base; how to get the log off
the TV; and "note the webOS release shown in Stats".

### What to add to Stats and the log

One line each, so a photo of the screen is a complete record:

| Add | Why |
|---|---|
| What the app declared (`ATMOS`/`none`), why (track name, label, packet, TV report), and the return value of `setMediaAudioData` | Today Stats shows only what the TV reported. The declaration is only in the log. |
| The TV's raw `immersive` string, from both `sourceInfo` and `audioInfo`, with the time it last changed | Settles should-fix 7 and whether the report follows the declaration. |
| JOC complexity from the converter (`ci.joc`) next to "named Atmos" | Shows whether the name-based hint and the bitstream agree. |
| Raw `soundOutput`, `digitalSoundOutput`, `eArcSupport`, and the resulting path ("TV decodes" / "TrueHD passes") | Nobody knows what the TV calls FlexConnect. A wrong reading here changes both ranking and track choice. Until it is seen once, tell the owner to set Sound system to "TV speakers or LG FlexConnect" by hand. |
| webOS release and "reads DV from MKV: yes/no" | Confirms the threshold on this set. |
| The TV's raw HDR type and the time of the first Dolby Vision report | The lesson is taken 3 s in; this shows whether that is long enough. |
| For a re-stream: playlist fetched, init fetched, segments requested (video/audio), runs cut short, pack failure text | Shows must-fix 1 at a glance, and whether the TV asks for audio first. |
| The lessons in force (`dv81Fmp4`, `dv5Fmp4`, `dv81Hls`, `hlsHevcOk`, the four Atmos ones) | Explains why Auto chose a route. |

And one `[dv] summary` line when the player closes, holding all of the above.

## Confidence

Unchanged from my review of the earlier, Origin-based version (tag `v0.1.0`): about 40% that the C6 shows Dolby Vision and Atmos
together on the fMP4 route as built, lower if the TV fetches audio ahead of video (must-fix 1). For the
common case, a profile 5 or 8 WEB-DL played directly, the picture side is likely (it rests on the firmware
reads, unverified); the Atmos side is exactly as likely as on the base unless the track is named, which is
why the declaration switch is the first thing to try on the TV.
