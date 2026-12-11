# nuvio-native vs noir2: what to port

Research only; no app code changed. Written 2026-12-11.

- **noir2** = this repo at `origin/noir2` (`c89f6667`, Better Stremio / Origin 3.1.0, C11/SDL2/GLES2).
- **nuvio-native** = `github.com/Rofocale11/nuvio-native` at `84dd806` (GPL-3.0-or-later, Rust, a fork of the
  Plex client Płyń). Read from a shallow clone outside the repo. Nothing in it was built or run.
- Paths below are relative to each repo's root. nuvio-native paths start with `rust-modules/`, `docs/` or `src/`
  and are always named as nuvio-native's.

Everything here was read from source and from nuvio-native's own docs. Nothing was tested on a TV, and no call was
made to Nuvio's server. Where a statement rests on nuvio-native's device notes or on my inference, it says so.

## Summary

1. **noir2 already has most of what the owner asked for on the account side.** Sign-in by code/QR and by email,
   profiles with the phone's PIN, addons, library, watch progress, watched marks and Nuvio's Home catalogue order
   are all in `src/core/nuvio.c`. The one real risk is that noir2 writes the library with a whole-list replace,
   where nuvio-native writes one title at a time.
2. **nuvio-native's two headline playback features do not do what the brief assumed for Nuvio streams.** Its
   shim hides profile 7 from the player, so a UHD remux plays as **HDR10**, not as converted 8.1. And its shim
   never emits the field the player reads to declare `"immersive":"ATMOS"`, so that flag is **never sent** for a
   Nuvio stream. noir2 already converts profile 7 to 8.1.
3. **A URL-mode load cannot usefully declare Dolby Vision.** nuvio-native's firmware reads show `DolbyHdrInfo` on
   a URL load only relabels the stream; the TV's own demuxer decides. From webOS 10.3 that demuxer reads Dolby
   Vision from MKV, so on the owner's C6 (webOS 26) profile 5 and 8 files should play as Dolby Vision with **no
   re-stream at all**, which also leaves the DD+ Atmos track untouched.
4. **noir2's stream ranking, source memory and skip-intro are ahead of nuvio-native's.** The one parsing gap is
   that noir2 does not fold AIOStreams' decorative Unicode, so a tag written in small capitals (a language such as
   "ᴇɴ", or any other word a formatter styles that way) is not read.
5. **nuvio-native feels fast mainly because it starts work earlier** (streams and a file probe at detail open) and
   because it owns its buffer. noir2 has the same caches; it lacks the early stream fetch.
6. **A buffer-feed player in C is possible but large**, and it is not needed to get Dolby Vision plus DD+ Atmos on
   a webOS 26 set.

---

## 1. Nuvio account

### Sign-in

Both apps use the same flow against Nuvio's Supabase backend.

| step | noir2 (`src/core/nuvio.c`) | nuvio-native (`rust-modules/stremio/src/nuvio.rs`) |
|---|---|---|
| device session | anonymous token, then signup as fallback (`:439`, `:458`) | signup, then anonymous token as fallback (`anonymous_session`, `:359`) |
| start | `rpc/start_device_login_session` with `p_device_type:"tv"`, device name (`:425-427`) | same, plus a fallback to the legacy `start_tv_login_session` (`start_login`, `:380`) |
| poll | `rpc/poll_tv_login_session` (`:506`) | same (`poll_login`, `:427`) |
| exchange | `functions/v1/tv-logins-exchange` (`:482`) | same |
| email + password | yes: `auth/v1/token?grant_type=password` (`:529`), screen in `src/screens/login.c:278` | no |
| token refresh | on a 401 and ahead of expiry, requests queue behind one refresh (`:192-258`) | `fresh()` refreshes with under a minute left (`:464`) |
| backend address and key | scrambled constants from a private keys file at build time (`:1-60`) | build-time env vars from a gitignored file (`:25-29`) |

Gap in noir2: no fallback to the legacy `start_tv_login_session`. It only matters if Nuvio's server drops the
newer RPC, which is unlikely. Low priority.

### What each one syncs

| data | noir2 | nuvio-native |
|---|---|---|
| **Addons** | Pull only. Table read by owner and profile, then `sync_pull_addons` (`nuvio.c:1093-1103`). Keeps a manifest for a day; a dead addon never loses its place (`:872`, `:1059-1060`). | Pull only. One cheap fingerprint read at start, manifests only when it changed (`nuvio.rs:681-720`). |
| **Profiles** | `sync_pull_profiles`, avatars from `get_avatar_catalog`, add a profile (`nv_profile_add`, `:735-839`). No rename, delete or avatar change. | Pull, plus rename, delete, avatar and "share main addons" (`push_profiles` `:565`, `delete_profile` `:574`). |
| **Profile PIN** | The **phone's PIN**, checked by the server: `sync_pull_profile_locks` (`:645`) and `verify_profile_pin` (`:722-724`). | A **TV-only PIN** kept on the device as a PBKDF2 hash (`rust-modules/nuvio-store/src/pins.rs`). Its notes say the public API has no PIN check, so the account's lock flag is advisory. |
| **Library / watchlist** | Two-way. Pull (pages of 500), merge on a thread, push the **whole merged list** with `sync_push_library` (`nuvio.c:1582`, `nuvio_merge.c:270-380`). | Two-way, **one title per write**: `sync_push_library_items` / `sync_delete_library_items` (`nuvio.rs:1070-1103`), confirmed by a fresh pull. |
| **Watch progress, Continue Watching** | Two-way, newest row wins per title. Pull all rows, push **all rows back** with the changed ones replaced (`nuvio_merge.c:381-547`). During a film a sync runs at most every 3 minutes; stopping syncs at once (`nuvio.c:1595-1602`). | Two-way. Pushes only the changed entry (at most 50 a call), every 60 s while playing and at once on pause or stop. Failed pushes go to a durable outbox. (`docs/nuvio/WATCH-PROGRESS.md`) |
| **Watched marks** | Two-way: movies and per-episode marks, with removals tracked against the last pull (`nuvio_merge.c:548-660`). | Two-way: `sync_push_watched_items` (upsert) and `sync_delete_watched_items`. |
| **Settings** | Reads Nuvio's Home catalogue order (`sync_pull_home_catalog_settings`, `:1197`) and the profile's saved TMDB key (`sync_pull_provider_credentials`, `:1141`). Writes none. | Syncs its own preferences in a private namespace, `p_platform = "webos-native"` (`nuvio.rs:63-65`, `:613-640`). Only other nuvio-native installs read it. |

### Where noir2 is missing something

- **Per-title library writes.** See the risk below. This is the one that matters.
- **Profile rename, delete and avatar from the TV.** Convenience only; the phone can do it.
- **A retry queue for failed pushes.** noir2 does not need one: each sync rebuilds what to push from the device
  state against a fresh pull, so a failed push is simply sent again next time.
- **Progress cadence.** 3 minutes against 60 seconds. If the TV loses power mid-film, the phone's Continue
  Watching can be up to 3 minutes behind. Minor.

### Where noir2 is ahead

- The phone's real PIN, checked server-side, instead of a second TV-only PIN.
- Email sign-in.
- Nuvio's Home catalogue order and titles, and the account's TMDB key.
- Per-profile data kept on the device, so switching profile downloads nothing (`nv_profile_select`).

### Risks

**noir2: whole-list library replace (medium risk, worth fixing).** `sync_push_library` replaces the profile's
list. noir2 guards it well: it always pulls first, refuses to push a list under half the size of what came down
(`nuvio_merge.c:367-371`), and never pushes from a capped or partial pull. What is left is a race: a title added
on the phone between noir2's pull and its push is deleted by the push. nuvio-native's author moved to the
per-item RPCs for exactly this reason and states their signatures were checked against the deployed backend's
OpenAPI schema (`nuvio.rs:1070-1071`). I did not call the server to confirm.

**noir2: progress push sends every row back (low to medium, unverified).** nuvio-native documents
`sync_push_watch_progress` as an upsert of at most 50 entries. noir2 sends the full merged set, with no cap
(`nuvio_merge.c:522-545`). If the server enforces 50, a profile with more than 50 resume points would have its
push refused. If it does not, the push still carries rows the TV never changed, each with the timestamp it had at
pull time, which can overwrite a newer position the phone wrote in between. Whether 50 is a server limit or only
nuvio-native's own is not something I could tell from code.

**noir2: `sync_pull_watch_progress` is called with no `p_limit`** (`nuvio.c:1340`). nuvio-native passes 200. If
the server's default is small, noir2 sees a partial list and, with the previous point, would push a partial list
back. noir2 has cap flags for the library and watched pulls (`libCapped`, `watCapped`) but none for progress.
Worth one check against a test account.

**nuvio-native: profile push and delete are destructive.** `sync_push_profiles` deletes any slot left out of the
payload, and `sync_delete_profile_data` is irreversible. nuvio-native always sends the full roster. noir2's
`nv_profile_add` also rebuilds the full list first (`nuvio.c:735-832`). If rename or delete is ported, keep that
rule.

**Both: tokens.** noir2 keeps the access and refresh tokens as plain store values (`nvAccess`, `nvRefresh`,
`nuvio.c:201-203`). nuvio-native keeps them in an AES-GCM envelope in its one database. This belongs to the
identity/privacy agent; noted here only so it is not lost.

---

## 2. Playback for Dolby Vision and Atmos on LG

### What nuvio-native actually does for a Nuvio stream

The inherited Płyń player demuxes in the app with a bundled FFmpeg and feeds LG's `StarfishMediaAPIs` elementary
streams (`BUFFERSTREAM`). Its Load payload is built in `rust-modules/play-feed/src/lib.rs:491-607`.

- **Dolby Vision node.** `"DolbyHdrInfo":{"trackType":"single","encryptionType":"clear","profileId":N}` is
  spliced into `option.externalStreamingInfo.contents` (`lib.rs:578-607`). The codec string stays `"H265"`.
  `profileId` must be a JSON integer. It is sent only when the TV's config answers exactly `true` for
  `tv.config.supportDolbyHDRContents` (`docs/dolby-vision.md` §1, §2a).
- **Atmos node.** `"immersive":"ATMOS"` in the same place, only when the fed audio is E-AC-3
  (`lib.rs:560-575`, `rust-modules/media/src/route/plan.rs:3905-3925`).
- **Profile 7.** The Płyń player can convert profile 7 to 8.1 in the feed (drop the enhancement layer, rewrite
  each RPU with the `dolby_vision` crate; `docs/dolby-vision.md` §1).

Two things in the Nuvio fork undo this for Nuvio streams. Both are verified in code.

1. **Profile 7 plays as HDR10.** The shim omits every `DOVI*` field for a profile 7 file whose base layer is
   HDR10 or SDR compatible (`rust-modules/pmsshim/src/shim_probe.rs:980-992`). The player then sees plain HEVC.
   `docs/nuvio/PLAYBACK.md` ("Dolby Vision on the CX") records this as a deliberate decision.
2. **The Atmos flag is never set.** The player reads Atmos from the audio stream's `profile` text
   (`rust-modules/data/src/metadata.rs:1060`). The shim's audio rows carry `codec`, `channels`, `title` and
   `displayTitle` but no `profile` (`shim_probe.rs:1022-1033`), so `has_atmos()` is always false. The shim only
   puts "Atmos" in the track's title.

So the owner's good experience with Atmos on nuvio-native comes from the TV's decoder finding the JOC data in the
E-AC-3 stream by itself. That is my inference; nuvio-native's notes show the decoder reporting `ATMOS : 1` for
such a stream (`docs/dolby-vision.md` §6e) and I found nothing that contradicts it.

### What a URL-mode load can carry

nuvio-native's authors read LG's player libraries across ten firmware images (`docs/uri-mode.md`, "Dolby Vision
on the load", static reads with no device). Their findings:

- On a URL load, `DolbyHdrInfo` is checked **for presence only**. It pins the reported `hdrType` to
  `DolbyVision` and stops later HDR reports. `profileId` and `trackType` are read only by the buffer-feed
  pipeline.
- Whether the picture is really Dolby Vision is decided by **the TV's own demuxer**:

  | firmware | MKV | MP4 |
  |---|---|---|
  | webOS 4.x to 9.x | no Dolby Vision read from Matroska | yes; profile 7 excluded from 5.5 on |
  | webOS 10.3 and 11.2 (webOS 25 and 26) | yes; profile 7 plays as HDR10 | yes |

- On an LG C1 (webOS 6), adding the node to a URL load only switched the panel into its Dolby Vision mode over
  the base-layer decode: a wrong picture with a correct-looking badge
  (`rust-modules/os/src/devcaps.rs:210-225`).
- The same docs record an LG G4 on webOS 26 playing "4K picture, Dolby Vision and Atmos through the TV's
  pipeline" from a plain URL load with `windowId` (`docs/uri-mode.md`, results table).
- I found no `immersive` handling on the URL path in `rust-modules/play-uri`. The TV reports Atmos back in its
  `audioInfo` event instead.

What this means for noir2 (`src/platform/webos/video_webos.c:1179-1182` builds the load):

- **Do not add `DolbyHdrInfo` to noir2's URL load.** It cannot turn Dolby Vision on. It would make the TV report
  `DolbyVision` regardless, and noir2 uses that report to learn whether a conversion worked
  (`native_shows_dv`, `src/screens/player.c:2549-2554`; the `dv81Hls` and `dv5Hls` lessons).
- **On webOS 10.3 and later, profile 5 and 8 in MKV need no re-stream.** noir2 already leaves profile 8 alone
  and converts profile 5 only when the user turns `dv5Convert` on (`player.c:2555-2575`). On the C6 that setting
  should be off and hidden, and the "wait for the file's head" delay (`dv7_defer_wanted`, `player.c:2590`) is
  only needed for profile 7.
- **Profile 7 is the only case that needs the local converter**, and noir2 already has it: `libsbdts`
  (`tools/dts/sbdts.c`, `tools/dovi/`) rewrites to 8.1 and serves local HLS (`src/core/hproxy.c:890-910`). Here
  noir2 is ahead of nuvio-native.

### The Atmos problem in noir2's profile 7 path

The project memory names "DV-in-MKV re-stream as HLS-TS loses DD+ Atmos" as the main suspect. From the code:

- A profile 7 remux usually carries TrueHD as its main track. `libsbdts` decodes that and encodes **AC-3 5.1**
  (`tools/build-ffmpeg.sh` header; `audio_convert` in `player.c:2490-2530`). Atmos cannot survive that, and this
  TV cannot decode TrueHD (`src/core/best.c` caps notes: "TrueHD: never counted").
- When the file has an E-AC-3 track, noir2 copies it (`aud_copyable`, `player.c:2448`). The Atmos data is then
  still in the stream. If the TV stops flagging it, the likely cause is signalling. noir2 serves a bare media
  playlist (`hproxy.c:903`). Dolby's HLS guidance, as quoted in nuvio-native's `docs/dolby-vision.md` §6e,
  declares Atmos in a **master** playlist with `CODECS="...,ec-3"` and `CHANNELS="16/JOC"`. noir2 sends no master
  playlist. **This is a guess**, to be tried on the TV.

Options, cheapest first:

1. For a profile 7 file with no E-AC-3 track, there is no Atmos to keep on this setup. Prefer a profile 5 or 8
   WEB-DL source with DD+ Atmos. noir2's ranking already leans that way (`best.c:795-816`: a TrueHD-only source
   loses 45 points, E-AC-3 gains 14, Atmos 6).
2. Serve a master playlist with `CHANNELS="16/JOC"` when the copied track is E-AC-3 with Atmos.
3. If that fails, have the converter write fragmented MP4 or Matroska instead of MPEG-TS. LG's MP4 demuxer reads
   Dolby Vision on every image nuvio-native examined, and from 10.3 the Matroska one does too. This is a larger
   change to `sbdts.c` and to how `hproxy.c` serves seeks. Also a guess until tried.

### Other things nuvio-native learned that noir2 can use in URL mode

- **Ground truth for "is the panel in Dolby Vision".** `luna://com.webos.settingsservice/getSystemSettings`
  with `{"category":"picture","keys":["pictureMode"]}` returns `dimension.dynamicRange` (`dolbyHdr`, `hdr`,
  `sdr`) (`docs/dolby-vision.md` §6a). That is a better source for noir2's lessons than `hdrType`.
  nuvio-native ran it from a root shell. Whether an app's own bus handle may call it is **not established**.
- **DTS in URL mode.** From webOS 8 the TV's player exposes DTS only when `tv.model.edidType` contains `"dts"`
  (`rust-modules/media/src/route/uri_preflight.rs:306-318`). noir2 learns this by trying and failing
  (`best_learn("dts")`). Reading that config key at the caps probe (`best.c:1799-1890`) gives the answer up
  front.
- **Track order.** On webOS 5.6 the TV listed audio tracks in a different order from the container
  (`docs/uri-mode.md`, "Driving it"). nuvio-native refuses multi-audio files in URL mode for this reason. noir2
  selects by the TV's own index (`video_select_audio`, `video_webos.c:1483-1497`), which is the right side of
  that problem, but any code that maps a Matroska track number to a TV index should be checked.
- **Capability key.** nuvio-native gates on `tv.config.supportDolbyHDRContents`; noir2 reads
  `tv.model.supportDolbyVisionHDR` (`best.c:1817-1822`). Both are fine on a C6. Not worth changing.
- **Dolby Vision active-area bug.** Re-encodes cropped from a letterboxed master keep the master's Level 5
  offsets, and the TV blanks real picture. nuvio-native zeroes those offsets while feeding
  (`docs/dolby-vision.md` §1a). In URL mode nothing can be done for a direct play, but noir2's profile 7
  converter already rewrites every RPU and could apply the same rule there.

### Would a buffer-feed path in C be worth it later?

What it would buy: Dolby Vision from MKV on webOS 4 to 9 (not the owner's TV), profile 7 as 8.1 without a local
HLS hop, an explicit Atmos declaration, full control of buffering and seeking, and no dependence on LG's
Matroska demuxer (noir2's issue #81 workaround exists because of it).

What it would cost:

- nuvio-native's player is about 37,000 lines in `play-feed`, 162,000 in `media` and 5,500 in
  `platform-webos`, tests included, plus 1,000 lines of C that bind LG's C++ library (`src/starfish.c`,
  `src/video_plane.c`). Much of that is firmware quirks found on devices: a one-nanosecond timestamp nudge to
  stop a 2 Hz brightness pulse on profile 5, a splitter that only accepts an IDR first on webOS 5.5, a sample
  rate that must be given in kHz.
- noir2 already owns the hard inputs: a static FFmpeg with Matroska and MP4 demuxers and the profile 7 to 8.1
  rewrite (`libsbdts`), its own subtitle rendering, and the plane binding for both webOS generations
  (`video_webos.c`).
- A minimal C version (HEVC/H.264 with AC-3, E-AC-3 and AAC; seek by flush and re-demux; one audio track at a
  time) is roughly 3,000 to 5,000 new lines behind the existing `core/video.h` interface. The code is the small
  part. The device time to make seek, pause, track switch, end of stream and error recovery reliable is the
  large part. **Size L, high risk.**

Recommendation: not now. On webOS 26 the URL path already delivers Dolby Vision for profiles 5 and 8, and the
converter covers profile 7. Revisit only if the Atmos signalling fixes above fail on the TV, or if support for
older LG sets becomes a goal.

---

## 3. Streams

| topic | noir2 | nuvio-native | better |
|---|---|---|---|
| Label parsing | `src/core/best.c`: resolution, HDR, audio with channels, size, seeds, source, languages, cached state, 2,484 lines | `rust-modules/stremio/src/classify.rs`: resolution, HDR, codecs, Atmos, size, bitrate, seeders, cached, 762 lines | noir2, except Unicode folding |
| Decorative Unicode | Not folded. `lower()` is ASCII only (`best.c:53-60`); `best_stream_info` folds spaces only (`:116-147`) | `fold()` maps small capitals, super and subscripts, zero-width joiners to ASCII before matching (`classify.rs:79-160`) | **nuvio-native** |
| Ranking | A score per stream from TV caps, measured line speed, languages, source type, bitrate, plus a user-ordered criteria list (`best.c:750-900`, `:1046-1140`) | One fixed sort: direct before torrent, resolution, undecodable audio last, seeders, HDR, size (`rust-modules/pmsshim/src/shim_media.rs:76-110`) | noir2 |
| Source memory | The played stream is saved per title and survives a restart (`sb_remember_stream`, `player.c:7538`). The next episode prefers the same `bingeGroup` (`player.c:3961`, `best_choose_preferred` at `:6608`) | In memory only, per series, lost on restart; matches by info hash, then file name, size, height, `bingeGroup` (`rust-modules/pmsshim/src/shim_source_memory.rs`) | noir2; nuvio-native's fallback match keys are a small extra |
| Debrid cached state | Label words and bracket tags, pending versus ready, the addon's own `behaviorHints.cached`, and a remembered stream refreshed from the addon's new answer (`best.c:61-82`, `src/core/streamid.h`) | A cached flag from label text (`classify.rs:404-420`) | noir2 |
| Probe before play | Reads the MKV head when the player opens: tracks, audio codecs, Dolby Vision profile, index (`src/core/mkvsubs.h:37-58`) | Probes with FFmpeg before play is allowed, caches the verdict by content, and pre-probes the leading stream when the detail page opens (`docs/nuvio/PLAYBACK.md`, "Real metadata") | **nuvio-native** for timing; noir2 has the reader |
| Stream fetch timing | Starts when the streams screen opens or Play is pressed (`src/screens/streams.c:616`; none in `detail.c`). I found no cache of addon stream answers | Starts when the detail page opens, off the paint path (`docs/nuvio/DETAIL-LATENCY.md`, stage 1A) | **nuvio-native** |
| Failed addon vs no streams | Not examined in depth | A fault is never cached as "no streams"; 30 s back-off and a Retry row (`docs/nuvio/ARCHITECTURE.md`, cache tables) | unverified for noir2 |
| Skip intro | File chapters, TheIntroDB, IntroDB, AniSkip (`player.c:3063`, `:3257`, `:3419-3427`) | Named chapters, IntroDB (intro, recap, outro), SkipDB outro, warmed at detail open (`rust-modules/pmsshim/src/shim_introdb.rs`) | noir2 for sources; nuvio-native has a separate recap marker and the early warm |

The Unicode gap matters for this owner because they use AIOStreams, whose formatters can style words in small
capitals and subscripts. nuvio-native's own test fixture (`classify.rs:727`) has the language and bitrate written
that way (`ᴇɴ · sᴜʙ`, `25 ᴹᵇᵖˢ`) with the Dolby Vision and Atmos tags in plain letters. So what is verified is that
noir2 misses the audio language and "sub" markers in such a label, which feeds its language tiers. A formatter
that styles "DV" or "Atmos" the same way would hide those too; I did not find a real label that does.

The stream picker and player UI are the parts of nuvio-native the owner dislikes, and there is nothing in them to
port.

---

## 4. Performance

Why nuvio-native feels fast, from its docs and code:

- **It starts early.** Streams fan out when the detail page opens. The leading stream is probed in the
  background. Skip markers are fetched before play. A card focused for 750 ms warms its detail data
  (`docs/nuvio/DETAIL-LATENCY.md`, `docs/nuvio/ARCHITECTURE.md` "Focus-warm").
- **It avoids repeat work at launch.** One fingerprint read decides whether addons changed; Home paints from a
  stored catalogue cache at any age and refreshes behind it; the profile's library paints from a stored copy.
- **It keeps metadata on disk.** Title metadata for 30 days (films) or 6 hours (series), TMDB enrichment for 30
  days, IMDb to TMDB ids forever.
- **It shares DNS and TLS sessions** across requests with one curl share handle.
- **Its images** go through a disk cache (128 MiB, 8,192 files), six decode workers and a 44 MiB texture budget
  (`docs/image-cache.md`).
- **It owns the playback buffer.** Play is held until the TV has 3 seconds of video, so a film does not start,
  stall and start again (`docs/nuvio/PLAYBACK.md`, "Startup prime").

What noir2 already has:

- Catalogues and metadata with disk caches, cached copy first then the fresh one (`src/core/stremio.h:74-97`).
- Metadata for the focused Home card (`src/screens/board.c:1567`).
- Picture disk cache, worker decode, a memory budget, look-ahead for the row being scrolled (`src/ui/img.h`,
  `board.c:3425-3505`).
- A curl share handle with locks (`src/core/net.c:259-280`).
- A day-long manifest cache, so a start costs one addon query (`nuvio.c:1060`).
- A background network lane so previews never hold up a title page (`src/core/net.h`).

What noir2 lacks that would be felt on a C6:

1. **Streams fetched at detail open.** Today the addons are asked only after Play or the streams screen. With
   AIOStreams resolving debrid links this is the longest wait in the whole flow.
2. **The file head read ahead of Play** for the stream that will be auto-picked or resumed. noir2 has the reader
   (`mkv_open`) and a link pre-resolver (`net_resolve`, used only for background trailers today,
   `src/core/bgtrailer.c:327`).
3. **Skip markers fetched before play** rather than during it.

I did not measure either app. The list above is from reading where each one starts its work.

---

## 5. Risks in nuvio-native to avoid

- **TrueHD, DTS and Opus are decoded in the app to stereo 48 kHz PCM** when the TV has no decoder
  (`docs/nuvio/PLAYBACK.md` "Audio"; `rust-modules/src/app/nuvio.rs:711-715`). The shim counts such a track as
  playable and picks the container's default track (`shim_probe.rs:1002-1008`). A remux whose default track is
  TrueHD Atmos therefore plays in stereo even when the same file has a 5.1 track the TV could decode. noir2
  converts to AC-3 5.1 or copies a decodable track instead. Keep noir2's behaviour.
- **Profile 7 plays as HDR10**, as described in section 2.
- **The Atmos declaration is dead code for Nuvio streams**, as described in section 2.
- **The Plex shim.** About 41,000 lines (`rust-modules/pmsshim`, of which `shim_pms.rs` alone is 22,000)
  translate Nuvio and Stremio into a fake Plex server on loopback, with ids mapped to Plex rating keys and a
  growing list of merge conflicts against upstream (`docs/nuvio/MERGE-AUDIT-HISTORY.md` is 2,700 lines). It also
  explains the clunky stream picker: streams are presented as Plex "versions". None of it should come across.
  Only the Nuvio client (`stremio/src/nuvio.rs`) and the small pure modules are worth reading.
- **A TV-only PIN** that differs from the phone's, with a QR reset flow. noir2's server check is simpler and
  matches the phone.
- **One maintainer, verified on one TV.** nuvio-native's README names an LG 45UR7500PSC on webOS 10.3.1 as the
  only verified set. Its Dolby Vision notes come from upstream Płyń's webOS 4 dev set and from testers. None of
  it was measured on a C6.
- **Diagnostic trigger files in `/tmp`** can force capability answers (`docs/dolby-vision.md` §5). Fine for a
  lab, not something to copy into a release build.
- **Licence.** nuvio-native is GPL-3.0-or-later and noir2 is GPL-3.0, so code and ideas can be ported with
  attribution. Its bundled torrent engine and trailer helper are separate components and are not needed.

---

## Prioritized port list

Sizes: S is under a day, M is a few days, L is weeks. "Where" columns name the starting points, not every file.

| # | What | Why it matters for this owner | Where in nuvio-native | Where in noir2 | Size | Risk |
|---|---|---|---|---|---|---|
| 1 | **Dolby Vision policy by firmware for URL mode.** On webOS 10.3+, never re-stream profile 5 or 8 MKV, hide `dv5Convert`, skip the head wait unless the label suggests profile 7. Never send `DolbyHdrInfo` on a URL load. | Dolby Vision by default with the DD+ Atmos track untouched, and no local conversion for the common WEB-DL case. | `rust-modules/os/src/devcaps.rs:210-225`, `rust-modules/media/src/route/uri_preflight.rs:301-304`, `docs/uri-mode.md` "Dolby Vision on the load" | `src/screens/player.c:2555-2600` (`dv7_wanted`, `dv7_defer_wanted`), `src/core/best.c:1795` (`webos_major`), `src/screens/settings.c` | S | Low. Rests on static firmware reads; confirm once on the C6 with a profile 5 and a profile 8 MKV. |
| 2 | **Per-title library writes.** Replace the whole-list `sync_push_library` with `sync_push_library_items` and `sync_delete_library_items`. | Signing in on the TV can no longer delete a title just added on the phone. | `rust-modules/stremio/src/nuvio.rs:1070-1103` | `src/core/nuvio_merge.c:270-380` (emit adds and removes instead of the full list), `src/core/nuvio.c:1582`, `tests/nuvio` | M | Medium. RPC shapes come from nuvio-native, not from a call I made. Test on a throwaway account first. |
| 3 | **Fold decorative Unicode before reading stream labels.** | AIOStreams labels that style words in small capitals currently hide the audio language (and any other styled tag) from ranking and badges. | `rust-modules/stremio/src/classify.rs:79-160` (`fold`, `fold_char`) | `src/core/best.c:116-147` (`best_stream_info`), so every reader gets folded text; `tests/` for best | S | Low. Pure function with a test table. |
| 4 | **Keep Atmos through the profile 7 conversion.** Copy an E-AC-3 track when the file has one; serve a master playlist with `CHANNELS="16/JOC"`; if that fails, output fragmented MP4 or Matroska instead of MPEG-TS. | The one path where noir2 itself can drop Atmos. | `docs/dolby-vision.md` §6e (the Dolby HLS signalling), `docs/uri-mode.md` demuxer table | `src/core/hproxy.c:890-910`, `tools/dts/sbdts.c`, `src/screens/player.c:2490-2530` | M (playlist) to L (container change) | Medium. The cause is a guess until tried on the TV. Coordinate with the Dolby Vision/Atmos agent. |
| 5 | **Send only changed progress rows, capped at 50, with a `p_limit` on the pull and a cap flag.** Optionally shorten the in-film cadence to 60 s. | Protects the phone's newer positions and avoids a refused push on a large history. | `rust-modules/stremio/src/nuvio.rs:1136-1175`, `docs/nuvio/WATCH-PROGRESS.md` "The RPCs", "Push" | `src/core/nuvio_merge.c:436-547`, `src/core/nuvio.c:1340`, `:1595-1602` | M | Medium. Depends on server behaviour I could not confirm; check the 50-row limit and the pull default first. |
| 6 | **Fetch streams when the detail page opens**, keep the answer briefly, and read the head of the stream that would be auto-picked or resumed. | The longest wait in the app moves off the Play press. | `docs/nuvio/DETAIL-LATENCY.md` stage 1A, `docs/nuvio/PLAYBACK.md` "Real metadata" | `src/screens/detail.c` (start), `src/core/stremio.c` (a short-lived answer cache for `sb_streams`), `src/core/best.c` (`best_choose`), `src/core/mkvsubs.c` | M | Medium. More addon and debrid requests per title opened; needs a budget and cancel on leaving the page. |
| 7 | **Read the panel's real dynamic range** for the "did the conversion show as Dolby Vision" lessons. | Makes noir2's self-learning trustworthy instead of relying on a label. | `docs/dolby-vision.md` §6a | `src/platform/webos/luna_webos.c`, `src/screens/player.c:2549-2554` | S | Medium. An app may not be allowed to make this call; unverified. |
| 8 | **Read `tv.model.edidType` for DTS** at the caps probe. | Removes one failed-play-then-retry on DTS sources. | `rust-modules/media/src/route/uri_preflight.rs:306-318` | `src/core/best.c:1799-1890` | S | Low. |
| 9 | **Fetch skip markers at detail open, and add a separate recap marker.** | Skip button is ready at the first second; "Skip recap" as its own button. | `rust-modules/pmsshim/src/shim_introdb.rs`, `docs/nuvio/PLAYBACK.md` marker paragraph | `src/screens/player.c:3063-3430` | S | Low. |
| 10 | **Clear a foreign Dolby Vision active area** in the profile 7 converter's RPU rewrite. | Stops cropped re-encodes from showing as a thin strip. | `docs/dolby-vision.md` §1a | `tools/dovi/src`, `tools/dts/sbdts.c` | S | Low; only reaches converted files. |
| 11 | **Profile rename, delete and avatar from the TV.** | Convenience; the phone already does it. | `rust-modules/stremio/src/nuvio.rs:531-610` | `src/core/nuvio.c:735-839`, `src/screens/profiles.c` | M | Medium. Destructive RPCs; always send the full roster and never delete slot 1. |
| 12 | **Legacy QR start fallback** (`start_tv_login_session`). | Only if Nuvio's server changes. | `rust-modules/stremio/src/nuvio.rs:380-425` | `src/core/nuvio.c:420-430` | S | Low. |
| 13 | **Buffer-feed player in C.** | Not needed on webOS 26. Would add Dolby Vision from MKV on older LG sets and full buffer control. | `src/starfish.c`, `src/video_plane.c`, `rust-modules/play-feed/src/lib.rs`, `docs/dolby-vision.md` | a second backend behind `src/core/video.h`, fed by `libsbdts`'s demuxer | L | High. Months of device work. Defer. |

Not worth porting: the Plex shim, the TV-only PIN, in-app stereo PCM decode, the private settings namespace, and
nuvio-native's ranking and source memory (noir2's are better).
