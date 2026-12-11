# Roadmap

Target TV: **LG C6 (2026), webOS 26, α11 Gen 3**. Older webOS sets should keep working
the way Stremio Origin does, but the C6 is what we tune for and test on.

Default picture and sound preference: **Dolby Vision + Dolby Atmos**.

## M0: Fork and build

- [x] Fork Stremio Origin 1.2.1 with full history, `upstream` remote kept for merges
- [x] Own app ID (`io.github.rrishi0309.nuvionoir`), title, and updater pointed at this repo
- [x] Toolchain in `~/origin-build` (Zig, webOS buildroot SDK, Mac SDL2): Mac preview + webOS `.ipk`
- [x] GitHub Actions: build the `.ipk` on every tag and attach it to a release, plus a Homebrew Channel repo file

## M1: Atmos and Dolby Vision first

The primary setup is **LG Sound Suite M5 speakers over Dolby Atmos FlexConnect**: the TV
decodes the sound, so Atmos means **DD+ Atmos (E-AC-3 JOC)**. TrueHD can't play on this
path at all; it only matters with an eARC receiver.

### Where Atmos gets lost

Two places in Origin's code:

1. **TrueHD** (`src/core/best.c` `c.truehd = 0`, `aud_bad()` in `src/screens/player.c`):
   it's converted to Dolby Digital 5.1 or swapped for a lossy companion track. This only
   costs Atmos with an eARC receiver. (Fixed in v1 below.)
2. **Dolby Vision in MKV** (the main one for FlexConnect): `dv7_wanted()` in
   `src/screens/player.c` sends profile 7, and profile 8/5 without EL, through the local
   re-streamer (`src/core/hproxy.c`), because the TV showed DV-in-MKV as HDR10. The
   re-stream is MPEG-TS HLS with no `CODECS` or `CHANNELS="16/JOC"` signalling, and on
   2025+ sets the stream is named HLS (`hls_address()` in `video_webos.c`). An E-AC-3 JOC
   track copied into that is likely to play as plain 5.1. To be confirmed on the C6 (the
   player reports the TV's `immersive` flag per track).

### v1: done in code and tests, not yet verified on the C6

- [x] Detect the sound path: `com.webos.settingsservice` `soundOutput` /
      `digitalSoundOutput` (plus the eARC setting). With ARC/eARC + passthrough, TrueHD is
      playable: no conversion, no ranking penalty
- [x] Settings › Audio › **Sound system**: Auto / TV speakers or LG wireless speakers (FlexConnect) / eARC receiver (TrueHD + Atmos)
- [x] DD+ Atmos (E-AC-3 JOC) stays bit-for-bit intact when copied for re-streaming
- [x] Source ranking: **Dolby Vision + Atmos** preferred by default (DV > HDR10+ > HDR10 >
      SDR; TrueHD Atmos when eARC passthrough is on, otherwise DD+ Atmos), always within
      measured bandwidth
- [x] Player info shows what actually goes out: DV profile, audio codec, Atmos, passthrough
- [x] Within the chosen language, the DD+ Atmos track is picked over a plain one

### v2: Dolby Vision and Atmos together (in code, awaiting C6 verification)

- [x] Re-stream indexed Dolby Vision MKV as fMP4 HLS. The video initialization carries
      `dvhe` and `dvcC` or `dvvC`. The separate audio rendition carries `ec-3` and `dec3`.
      The master declares the Dolby Vision profile and level, the HDR range, and the source
      JOC complexity in `CHANNELS` (for example, `16/JOC`). Audio samples are copied.
- [x] Retry MPEG-TS after an fMP4 packaging or playback failure. An unusable copied TS
      track falls back to the original file.
- [x] Read the TV's `immersive` flag for the selected track. When the TV explicitly reports
      something other than Atmos on a copied DD+ Atmos track, ask once which format to keep.
      The answer is saved under **Settings › Audio › When Dolby Vision and Atmos can’t both play**.
      With no answer, Auto keeps trying the usual fMP4, TS, then original-file order as allowed
      by the TV's playback history. An empty flag appears as `Immersive unreported`.
- [x] The developer route setting includes three extra fMP4 choices for the C6 test. The player
      strip and `[dv]` log show the actual route, Dolby Vision profile, audio codec and immersive flag.

#### One session on the C6 with FlexConnect

Start with a Dolby Vision 8.1 MKV with a DD+ Atmos track. Use that same file and track each time.
Go to **Settings › About › Dolby Vision route**, below **Stats for nerds**. Reopen the file after
each change. If the choice screen appears, Back dismisses it and leaves the preference as it was.

1. Try **Re-stream (fMP4)**. Record whether it starts and what route the strip shows. If it falls
   back, save the `[dv] … failed (…)` log line.
2. Use the TV's own Dolby Vision badge to confirm the picture mode. The profile in the strip
   describes the file. Check for `Immersive ATMOS` in the strip and Atmos on the Sound Suite.
   Record both even if the strip says `unreported`.
3. Try **Direct file** with the same track as a sound check. Then try **Re-stream (TS)** as the baseline.
4. If the first fMP4 run misses Dolby Vision or Atmos, try these in order and record the same details.
   1. **Re-stream (fMP4, dvh1)**
   2. **Re-stream (fMP4, muxed audio)**
   3. **Re-stream (fMP4, 8.1 signalling)** for a Dolby Vision 8.1 picture
5. On the best route, seek forward and back. Check lip sync, subtitle timing against Direct file,
   and resume position. Repeat with Dolby Vision 7 and 5 MKVs. Use a Dolby Vision 5 MP4 as a direct-play
   picture check. The 8.1 signalling option also works with profile 7 when converted to 8.1.

### Every format, handled

What the TV can't play natively gets converted on the TV, keeping the picture on the
hardware pipeline. Rows marked "verify" are settled by the This TV report on the C6.
Conversions run through `libsbdts` (FFmpeg) into the local HLS stream upstream already
uses. FFmpeg's E-AC-3 encoder tops out at 5.1, so 7.1 sources come out as 5.1 when converted.

The primary setup is **Dolby Atmos FlexConnect** (LG Sound Suite M5 wireless speakers):
the TV decodes the sound itself, so it follows the "TV speakers / FlexConnect" column, and
Atmos means DD+ Atmos (E-AC-3 JOC). The default ranking puts Dolby Vision + DD+ Atmos
sources first there, above TrueHD-Atmos remuxes that would only play their DD 5.1
companion track. The eARC receiver path stays supported for other setups.

| Source | Receiver (eARC) supports it | TV speakers / FlexConnect / plain ARC |
|---|---|---|
| DD+ Atmos (E-AC-3 JOC) | Passed through untouched | TV decodes Atmos itself |
| TrueHD Atmos | Passed through (Atmos intact) | Prefer a DD+ Atmos source or the file's DD+/DD track; else convert to E-AC-3 5.1 (Atmos can't survive re-encoding) |
| DTS, DTS-HD MA, DTS:X | Passed through when the receiver lists DTS | Convert to **E-AC-3 5.1 at a high bitrate** (upstream: AC-3 5.1 at 640 kb/s) |
| FLAC, Opus, Vorbis, LPCM | Native if the TV accepts it (verify) | Convert to E-AC-3 (multichannel) or AAC (stereo) when refused, learned per TV |
| AAC, AC-3, MP3 | Native | Native |

| Video | Handling |
|---|---|
| Dolby Vision profile 7 (UHD Blu-ray remux) | Converted to profile 8.1 on the TV (upstream), audio copied, not re-encoded |
| Dolby Vision 5 / 8.1 / 8.4 | Native (verify profile 5 in MKV vs MP4/HLS) |
| HDR10+ | Plays as HDR10 if the C6 lacks HDR10+ (verify) |
| AV1 | Native, hardware (verify the C6's limits) |
| H.264 10-bit (Hi10P, common in anime) | No hardware decoder: ranked last, with a warning |
| VC-1, MPEG-2, VVC/H.266 | Verify; avoided in ranking if refused |

Subtitles: SRT, WebVTT, ASS/SSA (libass), PGS, VobSub, DVB, all drawn by the app
(upstream), with HDR-aware brightness. Plus an **audio delay** setting for receivers
that need lip-sync correction.

## M2: The look (Nuvio + Netflix-style browsing)

Spec: [docs/design/SPEC.md](design/SPEC.md) (merged from the Opus and Gemini proposals and
their reviews). Built on the Mac, opt-in as the **Noir** layout (Settings › Home Studio ›
Layout) until it holds 60 fps on the C6. Not yet verified on the C6.

- [x] Foundations: tokens, Reduce Motion, tabular figures, Noir widgets, true black, hero box
- [x] Home: hero box, nav pill and drawer, dwell growth with a muted in-card preview, Top 10
      rows, Home and Appearance switches (Gemini's review fixed or answered:
      `docs/reviews/noir-home-review-response.md`)
- [x] Recommendations: row planner with "why" kickers, rows never move on screen, 40 TMDB
      requests a day, a cold-start row for new profiles
- [x] Title page, episodes and a full-screen Sources page with honest format chips
- [x] Player: format strip (only what the TV reports), trays and Info sheet, pause screen;
      lip sync points to the TV's own setting (webOS has no audio offset for apps)
- [ ] Noir becomes the default (B6), after frame timing on the C6
- [ ] Search, Library, Profiles and Settings in the Noir style (E1–E4)
- [ ] People in the taste graph and row engagement (C4, C5)
- [ ] Remote shortcuts once the C6 logs its key codes (G1, G2)

## M3: LG C6 hardware and remote

Use the C6's full potential instead of upstream's webOS 3 baseline (ARMv7 cortex-a9, GLES2,
blur baked once). Research and an on-TV capability report come first
(`docs/C6-CAPABILITIES.md`, Settings › This TV); the tuning follows what the report shows.

- C6-tuned build: newer CPU target within the TV's ABI (aarch64 or GLES3 only if the
  This TV report shows the userspace and driver support them)
- Media: every Dolby Vision profile the C6 decodes, AV1, and Atmos/TrueHD/DTS as the
  receiver's EDID allows
- Magic Remote: pointer, scroll wheel, OK-on-hover, gestures
- Colour buttons and number keys as shortcuts; Back and Home behaving like LG's own apps
- Picture: let the TV's pipeline do frame-rate matching and Dolby Vision mode switching;
  never fight the TV's own picture modes
- eARC / HDMI-CEC awareness for the receiver

## M4: Nuvio account and everything debrid

- Nuvio account sign-in (QR), with profiles, addons, library and Continue Watching synced
  with the phone app
- Debrid: Real-Debrid, AllDebrid, Premiumize, TorBox, Debrid-Link through addons, plus
  each service's own cloud library
- Trakt, Simkl, MDBList

## Not planned

Trimmed after review, because they cost a lot for little on this TV:

- 4K or 120 Hz UI: webOS gives apps a 1080p graphics plane; video is 4K underneath anyway
- Voice search through the remote's mic
- Nuvio plugins (JavaScript scrapers): addons cover the same ground
- Converting DTS to E-AC-3 instead of AC-3: with the TV decoding, there's no audible gain

## How the work is split

- The engine follows upstream Stremio Origin: its fixes are merged, not rewritten. The
  interface is a hard fork.
- Hot files (`src/screens/player.c`, `board.c`, `settings.c`) have one owner at a time;
  parallel branches don't edit them together.
- New features go in new modules with thin hooks into existing files.
- Every branch is rebased on `main` before it's merged and must build for Mac and webOS
  and pass the tests.

## Rules

- Keys, tokens, account data and the TV's address stay out of the repo
  (`~/origin-build/keys.env`, environment variables)
- Upstream fixes from Stremio Origin are merged, not rewritten
- Everything copied from other GPL projects keeps its credit
