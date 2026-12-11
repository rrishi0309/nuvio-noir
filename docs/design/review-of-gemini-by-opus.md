# Review of the Gemini proposal (by Opus)

Status: review for merging `proposal-gemini.md` and `proposal-opus.md` into one spec. No code changes.
Every claim below was checked against this branch (`src/`), `docs/C6-CAPABILITIES.md`, `docs/ROADMAP.md` and the
Nuvio TV reference clone (`tvsmart/src`). Where my own proposal is wrong, I say so in the same terms.

## 0. Summary

The two proposals agree on more than they differ: the same hybrid base (a new `LY_NOIR` Home in `board.c` on Origin's
engine), true black, Nuvio's Modern composition, a full-screen 40/60 Sources screen with a reasoned best pick, a
signal-chain readout in the player, and a row planner built on Origin's Taste graph. Gemini's code citations are
mostly accurate: nearly every symbol and file it names exists, and about a dozen numbers or details are wrong or
unverifiable (section 1). Its real problems are elsewhere:

1. **It is built around an eARC receiver.** Its default best pick, Sources mock-up, output card, player strip, audio tray,
   Settings and fallback warnings all assume TrueHD passthrough. The owner's TV decodes the sound itself and sends it
   to two LG Sound Suite M5 speakers over Dolby Atmos FlexConnect. On that path TrueHD can't play and the only Atmos is DD+ Atmos
   (E-AC-3 JOC). My proposal made the same mistake in its examples (section 4 lists both).
2. **It depends on remote keys we can't count on yet.** Colour, number, CH, FF/RW, Stop and Info carry many functions,
   and each colour key means something different on each screen.
3. **Its performance numbers are guesses presented as measurements.** The frame table counts quads, but a TV GPU is
   limited by fill and texture uploads. Several timings (180 ms hero swap, trailer at 1.6 s) would add decoder and
   decode churn.
4. **It ranks HDR10+ above HDR10.** The C6 has no HDR10+ (`C6-CAPABILITIES.md`). My proposal did the same.

Gemini has several things mine lacks and should adopt (section 3). The biggest is Nuvio's real Modern hero (72% wide,
not full-bleed), which is cheaper and keeps more of the screen black.

## 1. Fact check of Gemini's codebase claims

Verified = present as described. Wrong = the truth is given. Unverifiable = needs the TV or isn't in the repo.

### 1.1 Engine, layouts, glass, trailers

| Claim | Verdict |
|---|---|
| `board.c` has `LY_CLASSIC / LY_CINEMA / LY_UNFOLD` behind `homeStyle` | Verified (`board.c:115`, store key `homeStyle`). Note `LY_UNFOLD = 3` and value 2 is a retired Billboard layout, so `LY_NOIR` must be 4, never 2 |
| Inline 16:9 poster growth with the trailer in the card (`btrailer.c`, `board_trailer_rect`, `video_set_crop`) | Verified. It's the "Trailers on Home › In the poster" setting (`trailerPlace=card`, `btrailer.c:28`) |
| `img_prefetch`, `TmdbWait`, `bg_current`, `app_occluder`, `Screen.out(k)`, `nudge_k`, `app_key_held`, `pace_period`, `img_pump` | Verified (all exist; `nudge_k` is static in `app.c`) |
| `gfx_rrect_h/v` are two-stop gradients drawn with `P_PLAIN` | Verified at radius 0 (`gfx.c:376-381`); with a radius they use `P_SHAPE` |
| Shader programs `P_PLAIN, P_PLAINIMG, P_IMAGE, P_SHAPE, P_GLARE, P_ALPHA` | Verified (`gfx.c:131`) |
| `gfx_live_shapes(1)` for size-changing shapes; poster corners pre-baked in `img.c` | Verified (`gfx.h:53`, `img_get_shaped` in `img.h:16`) |
| `sglass_bake` downsamples to 1/4, four widening separable 9-tap passes (`FS_BLUR`), grain | Mostly right. It draws the page at 1/4, then blurs at **1/8**, with four widening H+V pass pairs; `FS_BLUR` is a 5-fetch linear-sampled 9-tap (`glass.c:23-60`, `gfx.c:71`). Grain verified |
| Glass tint `RGBA(18,16,24,112)`, rim `WHITE_A(38)` | Verified (`glass.c`) |
| Bake `< 4 ms` once, `0.08 ms/frame` | Unverifiable. The bake redraws the whole page region under the sheet (`app_draw_under`), and Origin's own comment says creating its framebuffers "cost a quarter of a second on the TV". It keeps the blur targets static, but each `SGlass` target is created on its first bake |
| Hardware plane stabilisation guard of 250 ms at `btrailer.c:118` | Line right, value wrong: **1.0 s** in the poster (0.6 s in the studio), 0.5 s behind the page |
| `video_plane_caps().stepped` | Wrong field name. `VidPlaneCaps` is `{perFrame, leadMs, stepMs, cut}` (`video.h:48`) |
| Risk 1 mitigation: place the plane once at the final card size, then grow the card | Already how Origin works: `place()` crops to the card "as it will be grown" and the card only grows once the picture is steady (`btrailer.c:31-38, 118-123`). Keep it; it isn't new work |
| Pace shedding suppresses trailers when frames run late | Already exists (`bgtrailer.c:64`, `v->shedding`). Gemini's 21.5 ms threshold is new and unmeasured |
| Hold-OK trace: 150 ms deadzone + 500 ms = 650 ms | Wrong. `HOLD_MS 550` with a 220 ms deadzone (`app.c:952-957`) |
| `ANIM_SPEED 0.83f`, `EASE_ROW (.25,1,.5,1)`, `EASE_SNAP`, `EASE_STD`, `EASE_EMPH (.2,0,0,1)` | Verified (`anim.h`) |
| `board.c` 2,924 lines, `detail.c` 908 lines, `player.c` 476 KB | Verified (476,260 bytes, 4,036 long lines) |
| `PAGE #0C0B11`, `appinfo.json` `bgColor` | Verified (`app.h:158`, `pkg/appinfo.json`) |
| `SB_W 1920`, InterVariable / Cairo / NotoSansArabic bundled | Verified |
| `RGAP` | Exists, but Origin's is **28** (`board.c:47`). Gemini's 24 is a new value |
| `whos.c` faces 220 px, PIN lock, the face flying into the top bar | Verified (`whos.c:30`, `:52`, `:171-175`) |
| `detail.c` `PP_STEP 154` | Verified |
| Detail: a hold on Play opens the streams when auto-best is on | Verified (`detail.c:519`). `autoBest` defaults to **false** in Origin |
| `SH_TOP` exists for Top 10 numerals | Verified, and already drawn: Cinema gives ranked catalogs numerals (`board.c:144, 1529-1540`). My proposal invented `SH_TOP10`; reuse `SH_TOP` |
| `spoil.c` "Blur pictures and text", `pstudio.c`, `homeedit.h`, `cwmenu.c`, `away.c`, `nerds.c`, `seekprev.c`, `asssubs.c` | Verified (`spoil.c`, `nerds.c`, `asssubs.c` live in `src/ui`; `seekprev.c` in `src/core`) |
| `search.c`: `S.q`, `live()`, `S.phone`, `play_link()` | Verified |
| `info_open()` glass modal on Hold OK in Sources | Verified (`streams.c:152, 240`) |
| `streams.c` is a 960 px sheet that reuses a result for 600 s | Verified (`streams.c:30, 114`) |
| `best_res_of / hdr_of / audio_of / facts / pick / choose / rate / speed_run` | Verified (`best.h`) |
| Voice through `com.webos.service.ai.voice` | Unverifiable; nothing in the repo uses it. `SDL_StartTextInput` is used (system keyboard, `whos.c:80`) |
| Sound reads via `com.webos.settingsservice` `soundOutput`, `digitalSoundOutput`, `eArcSupport` | Verified as reads (`tvprobe.c:277`, `crashrep.c:355`). Ranking doesn't use them yet; `best.c:452` still sets `truehd = 0` |
| `video_hdr()` reports the active HDR state | Verified as an API; what the C6 returns for each Dolby Vision profile is unmeasured |
| C6 has 4 GB or more RAM, so the image budget is 192 MB | Unverifiable. The budget is 192 MB only when the TV reports 3,000 MB or more (`main.c:306`); RAM isn't measured yet |
| 4K UI and 120 Hz need "no layout rework" | Overstated. `C6-CAPABILITIES.md` keeps 1080p/60 as the baseline until the This TV report and a timing run. 4K quadruples fill, text atlas and glass cost; 120 Hz halves the budget to 8.33 ms |
| Frame table, ~2.3 ms a busy Home frame | Unverifiable, and counted the wrong way (quads and calls, not pixels filled or bytes uploaded) |

### 1.2 Taste and recommendations

| Claim | Verdict |
|---|---|
| `tastegraph.c` is a personalised PageRank walk | Verified ("personalised PageRank with a signed restart", `tastegraph.c:131`) |
| `tastectx.c` is a naive Bayes moment model | Verified (`tastectx.h:2`) |
| `TgOut.p[120]`, `TgOut.lst[4][40]` = Because 1, Because 2, Hidden gems, New for you | Verified (`tastegraph.h:43-44`) |
| `homeslots.c:27` hides "For you" by default | Verified: hidden until the person places it in Home Studio. `SB_TASTE_ROW` is 1 (`taste.h:23`) |
| Because / Hidden gems / New for you aren't Home rows | Verified: they're computed and merged into the pick pool (`taste.c:232`), not shown as rows |
| Hidden gems = vote ≥ 7.3, 120–2,500 votes | Wrong. Films 150–5,000 votes, series 75–2,000, ≥ 7.2; New for you = the last nine months (`tastegraph.c:307`) |
| `lib_signal` is a coarse binary threshold | Wrong. It has four levels: rewatched 4, finished 1, in progress 0.5, abandoned −1 (`taste.c:135-140`) |
| No cast/crew in `TgNode` | Verified (genres, 12 keywords, 20 recs only) |
| Tiers `{500, 1000, 2000}`, `atOnce = 3` on the top tier | Wrong. `factsMax {500, 1000, 1500}`, `atOnce {1, 2, 2}`, seeds `{10, 20, 20}` (`taste.c:172`) |
| The build runs at `plat_thread_background(10)` and waits during playback (`running == 2`) | Half right. The build uses **15** (`taste.c:227`); 10 is the similar-titles job. The pause during playback is verified (`taste.c:182, 280`) |
| `TcRest` at `tastectx.h:47`: 5 days shown then 90 days asleep | Verified |
| `taste_moment()` mood pills | Verified (`taste.c:317`: For you, Funny, Thrilling, Feel-good, Dark, Mind-bending, Romantic, Scary, True story, Epic...) |
| `tasteMarks`, `tasteQuiet`, `tasteStarts`, `tg_similar`, `tg_recent`, `taste_hidden`, `tc_predict`, `lib_cw_items`, `sb_home_defs`, `profsync.c`, `traktrows.c`, `awards.json` | Verified |

### 1.3 Nuvio TV references

| Claim | Verdict |
|---|---|
| `components-08.css` says animating `backdrop-filter` stalled compositors | Verified (line 119) |
| Modern hero 72% wide; left 45% gradient stops 1/.86/.56/.16/0; bottom strip from 82% | Verified (`components-16.css:38, 124-145`). Gemini's band values match; its bottom band is 160 px where Nuvio's is 18% of the hero (~115 px) |
| Avatar rings 228 → 244 (`components-03.css`) | Verified; the same file also has 192 → 204 (the source of mine) |
| Sources 40/60 grid (`components-44.css`) | Verified (`0.4fr / 0.6fr`) |
| Settings workspace `r=36`, 440 px nav (`components-18.css`) | Nav verified; the radius is **56** |
| Badge colours "directly evolved" from `components-51.css` | Partly. Nuvio has five families (green instant, yellow range, blue, pink audio, teal) plus a dark size chip. Gemini's violet DV, cyan Atmos and red warning chips are new |
| 12–14 px leftovers in `components-13.css` | Verified |

## 2. Where the proposals disagree, and what should win

| Topic | Gemini | Opus | Should win |
|---|---|---|---|
| Base | Hybrid, `LY_NOIR` | Same | Same. Put Noir code in its own file (Gemini), included into `board.c` so it keeps access to the statics |
| Hero | 1382x640 top-right (Nuvio Modern's 72%), rows on black | Full-bleed 1920x1080 backdrop + 8 scrims | **Gemini.** It's Nuvio's actual default. It fills about 1.5 MP a frame against my ~4.5 MP, and leaves the rows on true black. Keep full-bleed only as Nuvio's optional "full-screen backdrop" |
| Hero facts line | "97% Match" | Kicker with the reason ("Because you watched Arrival") | **Opus.** A percentile shown as a probability is false precision; the reason says more |
| Format chips on the hero | Always shown in the mock-up | Only when known, fading in | **Opus.** On Home nothing knows a title's formats until its sources are warmed |
| Cards | 216x324 r18, 3.5 px ring, lift 1.045, siblings dimmed to .82 | 224x336 r24, 4 px ring, lift 1.03, no dimming | **Opus.** 7 x 224 + 6 x 24 = 1712 fills the 104/104 gutters exactly, and Nuvio's radius is 24. A 3.5 px ring straddles pixels and looks soft at 1080p. Dimming neighbours muddies the art Nuvio leaves alone |
| Same poster size on Home, Library, Search | Yes (texture reuse) | Implicit | **Gemini's rule**, at 224x336. `img_get_shaped` caches by size and radius |
| Nav | Pill fades to 36%, hides past row 1; clock only in the drawer or the player | Pill and clock hide past row 1 and after 8 s | **Merge.** Hide the pill fully (no 36% ghost); no clock on Home (Gemini) |
| Hero swap delay | 180 ms | 300 ms + Origin's ≤ 450 ms gather | **Opus.** People tap at roughly 3–4 presses a second, so 180 ms swaps on nearly every card: a backdrop decode and new text each time |
| Trailer in the card | Expands at 1.2 s, plays at 1.6 s | Expands at 1.2 s, plays at 3.0 s | **Middle.** Expand at 1.2 s, load at 2.0 s, show once steady (Origin's 1.0 s guard makes that about 3 s anyway). A 1.6 s start loads and drops the single decoder during ordinary browsing |
| Trailer later | "Trailer in Hero" setting | Moves full-bleed at 12 s | **Third option.** At 12 s, move into the hero box, and only when `video_plane_caps` reports `perFrame`. With `stepped`, crossfade under a cover. With `cut`, stay in the card. The C6's caps are unmeasured |
| Detail actions | Play + labelled "Sources (42)" pill, then round buttons | Play + round Sources button | **Gemini.** Debrid users open Sources often; a labelled pill with a count earns its place. Keep my "Will play:" line under them |
| Episodes | Focused-episode banner (synopsis, actions) + clean cards | Cards with a 2-line synopsis each | **Gemini's banner, without its action row.** One synopsis, larger, debounced like the hero. OK plays and Hold OK opens the episode menu, so focus never needs a third level |
| Sources rows | Free-flowing colour pills, 10 hue families | Fixed columns (res, range, audio, size, Mb/s, service), Nuvio's 5 families | **Opus columns, with chips inside fixed-width column slots.** The eye runs down a column; ten hues read as noise. Add Gemini's filter counts and addon status |
| Uncached sources | Excluded when cached exist | Folded "Needs download (n)" | **Opus.** Nothing is hidden, and the list stays clean |
| Keys | Colour, number, CH, FF/RW carry core features; Red does five different things | Accelerators only; global defaults kept | **Opus.** Remote key codes are still unmeasured; each colour key should keep one meaning (section 5) |
| Player strip | Top, under the title | Bottom, above the bar | **Gemini's place, my semantics.** It belongs with "what am I watching", and the bottom already holds the scrub preview, bar and controls. Keep the state dots (exact, converted, fallback, unknown) |
| Player sheets | Translucent dark trays; never glass over video | Info sheet (material unstated) | **Gemini.** The UI can't read the video plane, so glass can't blur the film (Origin's own `glass.c` comment says so) |
| Pause | Pause overlay after 8 s, dim at 120 s | OSD 30 s, dim to 40% with drift, saver at 5 min | **Merge.** Nuvio's pause overlay at 8 s with a 2 px drift, then Origin's saver on its own idle timer (it already runs over a paused film) |
| Recommender page | Additive RowScore; slot 1 locked to Top Picks; each title once across 8 rows | Multiplicative score; greedy, dedupe first 10 places; never reorder on screen | **Opus, plus Gemini's slot lock.** Full-row dedupe starves rows. Locking Continue Watching, then For you, gives a stable anchor |
| Cold start | Inline "Pick 3" strip, 15 s | Full-screen picker screen | **Gemini's inline row, no timer.** Less new code; dismissible |
| "OLED Reference" row | Genre and year heuristic | none | **Neither as written.** A row named for Dolby Vision + Atmos must only hold titles whose sources were confirmed. Later: "Ready in Dolby Vision + Atmos" from warm-source results |
| Body text | `#EAECEF`, white only on focus | `#F5F5F5` | **Gemini's principle, neutral value:** body `#EBEBEB`, focus `#FFFFFF`, so focus stands out. Keep neutral greys (Nuvio's), not Gemini's blue-tinted surfaces |
| Profile faces | 220 → 242 | 192 → 208 | **Gemini.** 220 is Origin's existing size (`whos.c:30`) |

## 3. What Gemini has that my proposal lacks (adopt)

1. Nuvio Modern's real 72% hero, with rows on true black (cheaper fill, less lit area).
2. One poster size across Home, Library, Search and "More like this", so one decode serves all.
3. A labelled Sources pill with a count on Detail.
4. The focused-episode banner.
5. Filter chips with counts, and live addon status while sources load.
6. In-player trays, opaque enough over video and never glass; an **audio delay** control in the audio tray, which matters
   for wireless FlexConnect speakers.
7. The cinematic pause overlay (logo, synopsis, "Ends at", clock) after 8 s.
8. Top 10 keeps its true ranks and shows a small "Resume" corner on titles that are also in Continue Watching.
9. Implicit signals clamped to ±1.2 so they never outweigh an explicit Love or Not for me.
10. Noir code in separate files (`board_noir.c`, `streams_noir.c`, `signalhud.c`, `rowplan.c`) behind small hooks, for
    clean upstream merges.
11. Peak white kept for focus only.
12. No standalone clock on Home.
13. The Magic Remote wheel never changes volume.
14. Mood pills shown above For you only while it's focused (Origin's `fy_pill_on` already draws them).

## 4. Conflicts with FlexConnect and the 1080p/60 GLES2 budget

### 4.1 Sound path (both proposals)

The default sound path is now **the TV decodes**: TV speakers, or LG wireless speakers over FlexConnect. eARC passthrough
is the secondary setup. Consequences:

- **Gemini.** Its stated core preference, "TrueHD Atmos via eARC passthrough", is wrong for this TV. Its Sources
  mock-up ("BEST FOR LG C6 · eARC ATMOS" on a TrueHD remux), output card ("eARC Passthrough (ON)"), player strip and
  info card ("Bitstream Passthrough"), audio tray ("Output Mode: eARC Bitstream"), Settings ("eARC Receiver (Auto)",
  "Prefer TrueHD Atmos > DD+ Atmos", a "DD+ Atmos passthrough" switch) and its warning "enable eARC Passthrough" would
  each mislead this owner. The warning would send a FlexConnect user looking for a setting that can't help. Its
  scoring has modes for eARC and TV speakers only, with no FlexConnect mode.
- **Opus (mine).** The honest-chip mechanism is right, but every example is eARC-first: "Your setup: eARC ·
  TrueHD/Atmos on", the best card "DV + TrueHD Atmos via eARC", Detail "Will play: … TrueHD Atmos 7.1", the OSD
  "ATMOS · TrueHD > eARC", and a Settings default of "TrueHD and DTS passthrough: On".
- **Origin today** gives +6 for any "Atmos" label regardless of codec (`best.c:236`). A "TrueHD Atmos / DD 5.1" remux
  isn't penalised, because its companion track plays, and it still collects the Atmos bonus. That is the root cause
  the owner hit.

Merged rules:

- Sound system: **Auto** / TV speakers / LG wireless speakers (FlexConnect) / eARC receiver / optical. Auto maps
  any `soundOutput` value it doesn't recognise to **TV decodes**. That choice is safe both ways: DD+ Atmos is also Atmos
  over eARC, so the only cost on an unconfirmed eARC setup is that TrueHD remuxes aren't preferred. FlexConnect's
  `soundOutput` value must be read on the owner's TV with This TV before Auto can name it.
- Atmos credit goes only to the Atmos track the active path can deliver. On TV-decode that's DD+ JOC; on confirmed
  eARC passthrough it's TrueHD or DD+ JOC. On TV-decode, a TrueHD Atmos release earns no Atmos credit.
- Honest chips for the default path: `DD+ Atmos · TV decodes` (exact); `TrueHD Atmos > DD+ 5.1` and
  `DTS-HD MA > DD+ 5.1` (fallback; ROADMAP converts to E-AC-3 5.1); `HDR10+ > HDR10` (fallback, the C6 has no
  HDR10+). Fallback text must name what plays, never a setting to change, unless that setting exists on this path.
- **HDR10+ scores as HDR10 on the C6**, in both proposals and in the ROADMAP's "DV > HDR10+ > HDR10" line.
- To test on the TV: the Dolby Vision profile 7 → 8.1 conversion goes through the local HLS path. An LG forum thread
  linked from `C6-CAPABILITIES.md` reports stereo-only audio for Dolby Vision HLS with multichannel sound. If DD+ JOC
  doesn't survive that path on the C6, profile 7 sources lose Atmos too. Profile 5 and 8.1 direct-play WEB-DLs with
  DD+ Atmos rank first anyway, so the ranking doesn't change; the chip must say so.
- The player strip and info sheet say "TV decodes · Atmos" on this path. They never say "passthrough" unless the
  configured route is eARC, and they never claim what the receiver got, because the TV can't report it.

### 4.2 Performance (1920x1080 GLES2 UI plane at 60 fps)

- **Fill, not quads.** My full-bleed hero needs about 2 screens of background fill before any card is drawn. Gemini's
  72% hero needs about 0.75. Adopt Gemini's.
- **Decoder churn.** One hardware decoder serves the film, the seek-preview copy (`prevsrc.c`), previews and trailers.
  Gemini's 1.6 s trailer start and 180 ms hero swap both multiply loads and decodes while browsing. Use the section 2
  timings and my priority order (film > seek copy > preview > warm sources).
- **Glass bake on open.** Create the drawer's bake target when Home loads, not on the first Left press, and log
  bakes with `SB_SLOWLOG` on the C6. The "< 4 ms" figure needs measuring.
- **Text raster budget.** `text_line` returns NULL once a frame's raster budget is spent. The Sources screen, the
  episode banner and the hero each add new strings. Chip words repeat ("4K", "DV 8.1"), so they cache well. Release
  names don't, so stagger rows in (`M_STAGGER`) and debounce the banner like the hero.
- **4K UI and 120 Hz:** both deferred until the This TV report has the GL renderer, drawable size and refresh, plus a
  timing run. Gemini's step to switch the window to 2160 lines by RAM size should not ship before that.
- **Warm sources** (mine) cost network and debrid-API calls, not frames. Keep one title in flight, cancel when focus
  moves, cache 30 min, and never during playback. The separate performance audit should check this against addon
  rate limits.
- Neither proposal's timing table is a measurement. Acceptance is Stats for nerds and the `pace` stress tags on the
  C6, Home and Sources held at 60 fps with a preview playing.

## 5. Remote keys

`C6-CAPABILITIES.md` lists colour keys only on the MR26GB variant, and the US C6's remote and its SDL codes are
unmeasured. That corrects my own claim that recent Magic Remotes have no colour keys: some do, but we don't know
whether this one does. Number keys are probably on-screen only. So:

- Everything works with D-pad, OK, Back, wheel, pointer and mic. Colour, number, CH, FF/RW, Stop and Info are
  accelerators, each with an on-screen path, and each shown on screen where it acts.
- Keep Origin's global colour keys (`app.c:1102-1115`): Red opens Settings, Green Search, Yellow Edit Home on Home,
  Info Stats for nerds. Screen overrides only in Sources (filters, sort) and the player (audio, subtitles, Sources),
  each with a legend. Gemini's per-screen remapping (Red = Taste, DV filter, audio track, clear or reset, depending on
  the screen) is not learnable.
- Wire nothing until This TV has logged the real key codes, including the mic and the on-screen 123 pad. `keys.h` has
  no digit or mic codes today, and `main.c` turns digits into typed text.
- Voice: try the cheapest route first. The system keyboard (`SDL_StartTextInput`) may carry its own mic. Gemini's
  Luna voice service comes second, after a spike.

## 6. Other nits

- Gemini's mock-ups use the owner's real first name as a profile name. This is a public repo; the merged spec should
  use placeholder names.
- Gemini's Settings "Frame-rate matching" switch: the TV does this itself and the app has no such control today.
  Leave it out unless the probe finds a setting.
- Gemini's scoring weights (cached +50, language +60, DV +45) mix hard rules and soft preferences in one sum. Keep
  `best.c`'s tested additive score, with hard limits applied first (refuse cams, fewer than 8 seeds, bitrate x 1.15
  over the line; `best.c:222, 297`) and new weights for the default path.

## 7. Merged positions to lock in the final spec

1. **Base.** Hybrid. `LY_NOIR = 4` in its own file, included into `board.c`; Classic, Cinema and Unfold stay. Noir is
   the default once it holds 60 fps on the C6.
2. **Tokens.** One `src/ui/tokens.h`. Page `#000000`. Neutral surfaces `#0B0B0D / #16161A / #222228`. Text `#EBEBEB`
   body, `#B3B3B3` secondary, `#808080` tertiary, `#FFFFFF` only for focus and the focused fill. Inter, nothing under
   18 px; 20 px and up for anything read at a glance.
3. **Cards.** Poster 224x336 r24 everywhere, Continue Watching 420x236, dwell card 597x336. Gap 24, gutters 104.
4. **Focus.** 4 px white ring outside, lift 1.03, one glare. No sibling dimming. Buttons, pills and rows invert to a
   white fill.
5. **Home.** Nuvio Modern 72% hero with Nuvio's exact stops plus a 1-LSB dither. Kicker reason line; format chips
   only when known. Rows from y 518, left-anchored scroll. The pill hides past row 1; no clock on Home.
6. **Previews.** Hero swap at 300 ms (none while a key is held). Trailer lookup at 0.6 s, expand at 1.2 s, load at
   2.0 s, shown once steady. Move into the hero box at 12 s only where `video_plane_caps` allows. Sound off by default,
   with an "after a moment" option. Reduce Motion turns previews off.
7. **Detail.** Play pill with its resume bar, a labelled Sources pill with a count, then round buttons. A "Will play:"
   line from warm sources. Honest chips.
8. **Episodes.** Season pills, a debounced focused-episode banner with no actions, clean 448x252 cards. Spoiler blur
   as Origin.
9. **Sources.** Full-screen 40/60. Left: logo, episode, Your setup (written for FlexConnect), addon status. Right:
   filter chips with counts, the Best card with its why line, fixed-column rows, a folded "Needs download".
   Accelerators shown on screen.
10. **Ranking.** Path-aware, with Auto falling back to TV decodes. Dolby Vision (5 and 8.1 direct, 7 where conversion
    is proven) > HDR10 (= HDR10+) > HLG > SDR. Atmos credit only for a track this path delivers, which puts DV +
    DD+ Atmos first on the owner's setup. Hard limits as in `best.c`. `reasons[3]`.
11. **Player.** Signal strip under the title with exact, converted, fallback and unknown states; "TV decodes" wording
    on this path. Info sheet and trays are dark translucent, never glass. Audio delay in the audio tray. "Ends at".
    Pause overlay at 8 s with drift, then Origin's saver.
12. **Recommendations.** `rowplan.c`. Continue Watching, then For you, locked at the top (both user-movable); the rest
    by my row score, deduplicating the first 10 places. Never reorder what's on screen. Reasons, no Match %. Quiet
    signals clamped. Cast and director added to `TgNode`. Top 10 from TMDB `trending/day`, drawn with the existing
    `SH_TOP`. Inline cold-start row. Artwork variants last.
13. **Remote.** D-pad, OK, Back, wheel, pointer and mic are enough; everything else is an accelerator. Origin's global
    colour keys stay. No key wiring before This TV logs the codes.
14. **OLED.** True black, no static bright chrome, peak white only on focus, pause drift, Origin's saver.
15. **Performance.** 1080p/60 is the target. 4K UI and 120 Hz wait for measurements. Pre-create bake targets.
    Acceptance is measured on the C6, not estimated.
