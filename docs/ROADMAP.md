# Roadmap

Target TV: **LG C6 (2026), webOS 26, α11 Gen 3**. Older webOS sets should keep working
the way Stremio Origin does, but the C6 is what we tune for and test on.

Default picture and sound preference: **Dolby Vision + Dolby Atmos**.

## M0: Fork and build

- [x] Fork Stremio Origin 1.2.1 with full history, `upstream` remote kept for merges
- [x] Own app ID (`io.github.rrishi0309.nuvionoir`), title, and updater pointed at this repo
- [ ] Toolchain in `~/origin-build` (Zig, webOS buildroot SDK, Mac SDL2): Mac preview + webOS `.ipk`
- [ ] GitHub Actions: build the `.ipk` on every tag and attach it to a release, plus a Homebrew Channel repo file

## M1: Atmos and Dolby Vision first

Root cause (from Origin's source): `src/core/best.c` sets `c.truehd = 0` on every LG set,
and `aud_bad()` in `src/screens/player.c` treats TrueHD as unplayable. So the player either
switches to a lossy companion track or converts TrueHD to Dolby Digital 5.1
(`dts_convert` → `hls_conv_start`), and Atmos is lost either way. Legacy just hands
TrueHD to the TV, which passes it to an eARC receiver.

- [ ] Detect the sound path: `com.webos.settingsservice` `soundOutput` /
      `digitalSoundOutput` (plus the eARC setting). With ARC/eARC + passthrough, TrueHD is
      playable: no conversion, no ranking penalty
- [ ] Settings › Audio › **Sound system**: Auto / TV speakers / eARC receiver (TrueHD + Atmos)
- [ ] DD+ Atmos (E-AC-3 JOC) never converted or remuxed
- [ ] Source ranking: **Dolby Vision + Atmos** preferred by default (DV > HDR10+ > HDR10 >
      SDR; TrueHD Atmos when eARC passthrough is on, otherwise DD+ Atmos), always within
      measured bandwidth
- [ ] Player info shows what actually goes out: DV profile, audio codec, Atmos, passthrough

## M2: The look (Nuvio + Netflix-style browsing)

Design is discussed first (Opus and Gemini proposals → one spec in `docs/design/`), then built.

- Nuvio TV's visual language: typography, spacing, colour, cards, hero, detail and
  sources screens, as a starting point
- Netflix-style browsing: full-bleed hero, rows that reorder by what you watch,
  "Because you watched…", Top 10, a focused card that grows and plays a muted preview,
  Continue Watching with progress
- Recommendations built on Origin's Taste (Love / Like / Not for me) plus watch history
  and Trakt, computed on the TV
- OLED-aware: true black backgrounds, no static bright UI left on screen, smooth motion

## M3: LG C6 hardware and remote

Use the C6's full potential instead of upstream's webOS 3 baseline (ARMv7 cortex-a9, GLES2,
blur baked once). Research and an on-TV capability report come first
(`docs/C6-CAPABILITIES.md`, Settings › This TV); the tuning follows what the report shows.

- C6-tuned build: newer CPU target within the TV's ABI (or aarch64 if the userspace is 64-bit)
- GLES3 path where available: live blur, richer motion, bigger texture budget, sharper artwork
- 4K and/or 120 Hz UI if the graphics plane offers it
- Media: every Dolby Vision profile the C6 decodes, AV1, and Atmos/TrueHD/DTS as the
  receiver's EDID allows
- Magic Remote: pointer, scroll wheel, OK-on-hover, gestures
- Colour buttons and number keys as shortcuts; Back and Home behaving like LG's own apps
- Voice: the remote's mic for search
- Picture: let the TV's pipeline do frame-rate matching and Dolby Vision mode switching;
  never fight the TV's own picture modes
- eARC / HDMI-CEC awareness for the receiver
- Investigate a 4K UI plane and 120 Hz menus on the C6

## M4: Nuvio account and everything debrid

- Nuvio account sign-in (QR), with profiles, addons, library and Continue Watching synced
  with the phone app
- Debrid: Real-Debrid, AllDebrid, Premiumize, TorBox, Debrid-Link through addons, plus
  each service's own cloud library
- Trakt, Simkl, MDBList
- Stretch: Nuvio plugins (JavaScript scrapers) through an embedded JS engine

## Rules

- Keys, tokens, account data and the TV's address stay out of the repo
  (`~/origin-build/keys.env`, environment variables)
- Upstream fixes from Stremio Origin are merged, not rewritten
- Everything copied from other GPL projects keeps its credit
