# Review: Dolby Vision + Atmos over fMP4 HLS (M1 v2)

Reviewed: `synaptic/dolby-vision-atmos-cmaf` at `a794d04`. Reviewer: Fable. Date: 2026-12-11.

## Verdict

**Merge with fixes.** The remuxer output is correct against the specs I could check it
against, the fallback chain ends at the original file, and nothing regresses for non-DV
files. Nobody has seen it on the TV, so the merge should be read as "ready for the A/B
test", not "Atmos fixed".

Confidence that the C6 plays **Dolby Vision and Atmos together on the fMP4 route as
built: about 40%**. Roughly: the TV loads this playlist shape (demuxed audio, `dvhe`)
about 75%, shows it as Dolby Vision about 65%, and keeps Atmos once the E-AC-3 reaches
its decoder intact about 75%. If the first attempt fails, about 60% that one of the two
variations under "If fMP4 fails on the TV" gets there.

I made the small fixes as one commit on top of `a794d04` (`00531a9`, see "Fixed in this
review"). The list below is what is still open, most important first.

## Fixes still open

1. **The FFmpeg patch does not apply to 7.1.6.** `synaptic/library-performance-audit`
   (`75f3ed2`) moves to 7.1.6, which already fixed the `dec3` reserved bits. Two of the
   six `movenc.c` hunks are rejected and the build stops (loudly, `set -e`).
   `ffmpeg-hevc-ps-order.patch` applies cleanly. A rebased patch that applies to the
   7.1.6 tarball (SHA-256 matches that branch's pin) is in
   `docs/reviews/atmos-v2-ffmpeg-7.1.6-mov-dolby.patch`: whichever branch merges second
   swaps it in. I checked that it applies; I did not build 7.1.6 with it.
2. **A TV that hangs on the fMP4 playlist costs 25 s on every DV title.** The new
   `dvFmp4` lesson only records a "no" when at least two segments were made at speed
   (the existing rule that keeps a slow source from teaching anything). If the C6 loads
   the master and never asks for a segment, nothing is learned and every playback waits
   25 s before MPEG-TS. Count segment requests in `hproxy.c` and learn "no" when the
   playlist was fetched but no segment was asked for.
3. **Audio fetched before video makes every segment twice.** The proxy builds both
   tracks in one pass and keeps the audio fragment for the companion request. If the TV
   asks for `aN.m4s` before `N.m4s`, the audio request runs the whole segment and throws
   the video away, then the video request seeks back and runs it again. With the 32 MiB
   read ring the second pass is served from memory, so it costs CPU, not bandwidth; with
   the 4 MiB ring (TV free memory under 150 MB or unknown) it reads the network twice.
   Let an audio request wait a second or two for the video run of the same segment
   before running alone.
4. **A seek waits for the segment in progress.** For fMP4, `conv_serve` never sets
   `c->stop`, and a run only notices a closed connection when it flushes at the end. A
   seek therefore waits for up to two stale segment runs. Fine at 2 s segments on a fast
   line; slow on long-GOP encodes or a slow source. Stop the run when the new request is
   not a cache hit and is more than one segment away.
5. **The "TV didn't report Atmos" toast fires when the TV reports nothing.** With an
   empty `immersive` field, nothing is learned (correct) but the toast shows on every DV
   title with a JOC track, on the direct route too. Toast only on an explicit non-Atmos
   value; leave "unreported" to the info line.
6. **Owner decision: Auto silently flips to HDR10 + Atmos.** The roadmap said "ask once,
   then remember". The branch instead sets `dvAtmosFailed` after one explicit non-Atmos
   report 5 s into playback, and from then on every JOC title with an HDR10 base plays
   the MKV directly, with a toast once and an Audio-menu row to go back. It only clears
   when a later fMP4 play reports Atmos, which Auto no longer tries. Either ask, or
   require the non-Atmos value on two playbacks. The flag also lives in the synced
   settings store, not in the per-TV lessons (`tvCaps2`).
7. **The route line is in the main info strip, untranslated.** "fMP4 · DV 8.1 · EAC3 ·
   Immersive unreported" is right for the A/B test and wrong for the finished player.
   After verification, keep it in Stats for nerds only. The new setting label uses a
   straight apostrophe where the file uses a typographic one.
8. **Run `tests/dts/cmaf.sh` in CI.** Main now has a CI workflow; this test needs a host
   `ffmpeg` with libx265.

## 1. Will LG's player accept it and keep both?

What I verified by dumping the proxy's output for synthetic DV 8, 5 and 7→8.1 sources:

| Item | Output | Assessment |
|---|---|---|
| Sample entry | `dvhe`, `hvcC` then `dvvC`/`dvcC`, brands `iso6 cmfc dby1 mp41` | Correct. See `dvhe` vs `dvh1` below |
| `dvvC` for 8.1 | `01 00 10 35 10`: profile 8, level 6, RPU 1, EL 0, BL 1, compat 1 | Correct, including the converted profile 7 |
| `dec3` | `18 08 20 0f 00 01 10`: 24-bit substream entry, then flag and complexity 16 | Correct per ETSI TS 102 366 F.6 and TS 103 420 |
| Master | `CODECS="dvhe.08.06,ec-3"`, `VIDEO-RANGE=PQ`, `CHANNELS="16/JOC"`, `AUDIO` group | Consistent with the init segments |
| Media playlists | version 7, `EXT-X-MAP`, VOD, `ENDLIST`, 2 s keyframe-aligned segments | Correct |
| Timing | Video and audio both sit at source time + 4 frames; `tfdt` absolute | A/V in sync; after a seek `tfdt` matches the in-order value within 1 ms |
| Audio | Packet hashes equal the source's | Byte for byte |

**`dvhe` vs `dvh1`.** `dvhe` is the formally right entry here: the samples carry
parameter sets in-band (the hevc-ps-order fix puts the header's sets in front of each
keyframe's own), which `dvh1` forbids. Apple's HLS spec requires `dvh1`, but that binds
Apple players. LG TVs are reported to play `dvhe` MP4 files as Dolby Vision. The one
data point for webOS over HLS that I know of (Jellyfin's fMP4 remux, played by the TV's
native HLS) uses `dvh1` with audio muxed into the same segments. Both are from memory,
not checked for this review. So `dvhe` is defensible, and `dvh1` is the first variation
to try if the TV shows HDR10.

**CODECS for 8.1.** Current Apple and Dolby guidance signals 8.1 as
`CODECS="hvc1…"` plus `SUPPLEMENTAL-CODECS="dvh1.08.06/db1p"` (8.4: `/db4h`, HLG). The
branch writes `dvhe.08.06` directly, which is the older form. A player that filters
variants on `CODECS` could reject either form; I expect the TV to decide from the init
segment, not the playlist. Profile 5 (`dvhe.05.xx`, PQ) and 8.4 (`VIDEO-RANGE=HLG`) are
signalled correctly.

**`EXT-X-INDEPENDENT-SEGMENTS`** is absent. I did not add it: segments start at
Matroska cue keyframes, which in open-GOP encodes (x265's default, UHD Blu-ray) are CRA
pictures with leading frames, so the tag would not be strictly true.

**Complexity → `CHANNELS`.** The proxy writes the source's own complexity index
(`12/JOC` for a 12-object stream), read from the `addbsi` field of the first
independent frame, the same place FFmpeg's decoder looks for Atmos. That follows
Dolby's wording. Every commercial playlist I know of says `16/JOC`, and a player that
parses this attribute most likely looks for `/JOC`. Low risk either way. With no JOC
found, it writes the plain channel count.

**Not verifiable here:**
- Whether `com.webos.media` accepts a demuxed audio rendition from a local server.
- Negative composition offsets (`trun` version 1, from `movflags cmaf`): some frames
  have PTS below DTS. Standard CMAF; an old demuxer could mis-time them.
- Which clock the TV reports. Media time starts 4 frames (0.17 s at 24 fps) after
  playlist time. If the TV reports raw media time, app-drawn subtitles run 0.17 s late.
- The test fixtures carry a DV configuration but no RPU. The 7→8.1 RPU rewrite in fMP4
  shares its code with the TS path but has not run on a real profile 7 file here.

## 2. The FFmpeg patch

- **Correct.** I checked `avpriv_eac3_joc_complexity` field by field against the BSI
  syntax and FFmpeg's own `eac3dec.c`; it bounds its reads to the first syncframe. The
  `dec3` reserved-bits change (5 → 3) is a real upstream bug fix: 7.1.6 carries the same
  change.
- **Minimal enough.** Four parts: JOC parse, `dec3` extension, `dvhe` in the tag table
  (needed: the muxer rejects unlisted tags), and a per-track marker. The marker hunk
  reuses `SYNC_POINT`/`BOUNDARY_POINT` to mean video/audio, which is not upstreamable;
  `mp4_write` could route by reading `moof`/`mdat` sizes and the `tfhd` track ID
  instead, and drop that hunk. Optional.
- **Licence and network.** The configure line only gains `--enable-muxer=mp4`. Still
  LGPL 2.1+, `--disable-network`, no GPL or nonfree parts. `ffmpeg-SOURCE.txt` matches
  what the build writes. `libsbdts.so` is 3.4 MB.
- **7.1.6:** see fix 1.

## 3. Fallback and the runtime check

The chain is fMP4 → MPEG-TS → original file, with no loop: `dv_retry_ts` clears `fmp4`
before restarting, and the TS failure paths are the ones main already had.

| Failure | What happens |
|---|---|
| Converter can't open as fMP4 (no cues, odd codec, bad init) | TS at once |
| fMP4 opening takes over 25 s | TS, or the file if TS is ruled out (fixed here) |
| TV load error | TS |
| No picture after 25 s | TS; see fix 2 |
| TV rejects the copied audio, or lists no audio after 4 s | TS |
| Plays as HDR10, not Dolby Vision (3 s in) | TS on Auto, and `dvFmp4` learned (fixed here) |
| Mid-play stall | Not detected, same as main |
| Plays, TV reports non-Atmos | No automatic switch: toast, Audio-menu row, `dvAtmosFailed` |

Threads and memory: one conversion at a time as before; the audio cache is touched only
under `runMu` and freed with the last reference; `hls_conv_start` stops the previous
conversion; the init buffers are immutable after open. No files are written. Player
state is cleared by the `memset` on open, so a new source starts clean; a seek stays
inside the same conversion.

Default for a FlexConnect user who never opens Settings: fMP4 first, which is the right
first try. What happens after a failure is fix 6.

## 4. Regressions

- **Non-DV files, DTS/TrueHD conversion:** unchanged path. `tests/dts/run.sh` on a DTS
  fixture passes (playlist decodes, seek gives the same video). TS segment names are now
  matched exactly (`N.ts`), where a prefix used to do.
- **Older webOS sets:** on main, a learned "no" stopped conversion. At `a794d04`, Auto
  tried fMP4 on every DV MKV regardless, then retried TS even where TS was known not to
  work, and stayed there in HDR10. Fixed here; fix 2 is the remaining gap.
- **eARC:** the Atmos check is skipped when the TV does not decode. TrueHD passthrough
  titles still play directly. DV MKVs with AC-3/E-AC-3/AAC now go fMP4 first.
- **Subtitles, seek previews:** code untouched; subtitle timing depends on the clock
  question above.
- **CPU and memory on ARMv7:** a segment is held in memory until it is complete (the TS
  path streams as it reads). At 2 s segments that is up to about 25 MB at 100 Mbit/s,
  twice that briefly while the buffer grows. A 10 s GOP at 80 Mbit/s needs about 100 MB.
  The TV receives nothing until the segment is whole, so first-frame time after a seek
  grows by one segment's read time. Opening reads the start of the file once more to
  build the init segment.

## 5. Code quality

Matches the codebase's style. No new warnings on either target (the 16 webOS warnings
are in `plat_webos.c`, untouched). `player.c` gains about 150 lines; `dv_report_tick`
ran every frame (fixed here).

## Fixed in this review (`00531a9`, on top of `a794d04`)

- fMP4 has its own lesson, `dvFmp4`, kept with the others in `tvCaps2`: learned from
  what the TV shows 3 s in, and from a failed load when the converter kept ahead. Auto
  skips fMP4 after a "no"; the route setting and the Audio-menu row still force it.
- A failed fMP4 attempt retries TS only where TS is still allowed; otherwise the file
  plays as it is. An fMP4 opening that times out no longer waits forever in that case.
- The no-wait shortcut before loading is back once every lesson says no.
- `dv_report_tick` runs twice a second.
- The audio fragment cache holds 16 segments instead of 4 (8 s was thin for a player
  that fetches audio behind video).

## What I ran

| Command | Result |
|---|---|
| `tools/build-ffmpeg.sh mac`, `tools/build.sh mac` | Pass, at `a794d04` and with the fixes |
| `tools/build-ffmpeg.sh webos`, `tools/build.sh webos` | Pass, both |
| `tests/dts/cmaf.sh` | Pass, both |
| `tests/best/run.sh`, `tests/dts/sound.sh`, `tests/audorig/run.sh` | Pass, both |
| `tests/dts/run.sh` on a DTS fixture | Pass, with the fixes |
| Both patches on the FFmpeg 7.1.6 tarball, dry run | hevc-ps-order applies; mov-dolby fails 2 hunks |

Not run: anything on the TV, and the player logic itself (no test drives `player.c`).

## The owner's A/B test

Use one DV 8.1 MKV with a DD+ Atmos track, and set **Settings › About › Dolby Vision
route**. The info strip and the app log (`[dv] …`) show route, profile, codec and the
TV's immersive flag.

Look at these first, in this order:

1. **Re-stream (fMP4): does it start, and does the strip still say `fMP4`?** A silent
   fallback shows as `TS` and logs `[dv] fMP4 failed (…), trying MPEG-TS`. The reason in
   that line is the most useful single fact.
2. **The TV's own Dolby Vision badge** when playback starts, and the strip's HDR chip.
3. **`Immersive ATMOS` in the strip, and the Atmos indicator on the Sound Suite.** If
   the strip says `unreported` but the speakers show Atmos, the TV does not fill that
   field for HLS and the runtime check needs another signal.
4. **Direct file with the same track.** This is the control: if it is also non-Atmos,
   the track or the sound path is the cause, not the re-stream.
5. **Re-stream (TS).** This is today's behaviour and the baseline the roadmap suspects.
6. On the winning route: a seek forward and back, lip sync, subtitle timing against the
   direct route, and resume position.

Then repeat for DV 7 and DV 5 MKVs.

### If fMP4 fails on the TV

Try these in order, one change at a time:

1. `dvh1` in place of `dvhe`, in the sample entry and in `CODECS`.
2. Audio muxed into the video segments with a single media playlist. This is the layout
   known to load on webOS, at the cost of `CHANNELS`, which exists only on
   `EXT-X-MEDIA`.
3. For 8.1: `CODECS="hvc1…"` with `SUPPLEMENTAL-CODECS="dvh1.08.0x/db1p"`.
