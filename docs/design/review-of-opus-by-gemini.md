# Critical Review of Opus's "Nuvio Noir" UI Proposal

**Reviewer:** Gemini (author of `docs/design/proposal-gemini.md`)  
**Reviewed:** `docs/design/proposal-opus.md`  
**Updated hardware context (post-proposals):**
- **TV:** LG OLED65C6PUA, webOS 11.2.0 (webOS 26), firmware 43.22.38, unrooted (`docs/C6-CAPABILITIES.md`, `src/core/tvprobe.c`). 4K 120 Hz native (VRR to 165 Hz over HDMI), Dolby Vision, HDR10, HLG, eARC; **no HDR10+**, **no DTS passthrough**.
- **Audio:** Two LG Sound Suite M5 wireless speakers over **Dolby Atmos FlexConnect**. The TV decodes audio internally: **DD+ Atmos (E-AC-3 JOC)** is the true Atmos path, while **TrueHD cannot play** (no TV decoder, no eARC AVR). eARC passthrough stays supported as a secondary setup.
- **Unmeasured on the TV:** GPU/GLES3, UI plane size/refresh cadence, Luna FlexConnect readback, and MR26 remote scancodes.

---

## 1. Codebase & Platform Fact-Check

Every factual claim Opus makes about Stremio Origin, Nuvio TV, and LG hardware, checked against this repo.

### 1.1 Verified Claims

| Area | Claim in `proposal-opus.md` | Evidence in Repo |
|---|---|---|
| Layout space & `gfx.h` | `SB_W`/`SB_H` = `1920x1080`; `gfx_rrect_v/h`, `gfx_hole`, `gfx_ring_out`, `gfx_offset_push`, `gfx_scale_push`, `gfx_opacity_push`; one-off `GfxTarget` bakes | `src/ui/gfx.h:11-12,41-45,79-85,96-101` |
| Glass & grain | `sglass_bake()` bakes once with anti-banding grain (`grain_tex()`); `SHEET` is dark violet (`RGB(0x16,0x14,0x1d)`); `lglass_shell()` adds violet rim | `src/ui/glass.c:6,14,61-62,94` |
| Fonts & text budget | `InterVariable.ttf` bundled in `assets/fonts/`; FreeType + HarfBuzz + FriBidi cached lines; `text_line()` returns `NULL` when per-frame raster budget is spent | `assets/fonts/InterVariable.ttf`, `src/ui/text.h:1-8,46-50` |
| Animation curves | `ANIM_SPEED 0.83f`, `GLIDE_DUR 0.28f`, `EASE_SNAP`, `EASE_ROW`, `EASE_EMPH`, `EASE_STD`, `EASE_CSS_EASE`, `EASE_CSS_EASEOUT`, `EASE_OUT` | `src/core/anim.h:8-10,40,72-73` |
| Widgets & focus | `CardPrep`, `lift_begin_z` (default zoom `0.06`), `Ring`, `Pill`, `focus_pops`, `hold_trace_draw`, `HOLD_MS 550` | `src/ui/widgets.h:32,62,72,78-91`, `src/core/app.c:952` |
| Shared transitions | `sx_begin`, `sx_begin_quick` (`0.22s`), `sx_image`, `Screen.out` reverse exit hook | `src/ui/shared.h:7-8,15`, `src/core/app.h:20` |
| `board.c` layouts | 2,924 lines; `LY_CLASSIC`/`LY_CINEMA`/`LY_UNFOLD`; Classic `HERO_Y 100`, `HERO_W 52%`, `ROWS_TOP 478`, posters `300x450` r14, wide `500x281`, gap 28; Unfold `1180x360`; live `RD_D 178`; `lcat`; `board_trailer_rect`; 0.45 s hero gather; `SH_TOP` in Cinema | `src/screens/board.c:38-47,78,105,115,136,144,245,1529,2147` |
| App chrome & palette | `PAGE RGB(12,11,17)`, `ACCENT_KEYS[18]` + dynamic per-title accent, `topNav` (`NAV_SET..NAV_FACE`), `app_key_held()`, `hit.c` | `src/core/app.h:91,106-111,136,158`, `src/core/app.c:154-175` |
| Streams sheet | `SW 960` side sheet, addon chips, `R_RESUME`, `R_BEST` ("Best fit for this TV"), `info_open` details panel, `row_in` stagger | `src/screens/streams.c:30,37,74-79,142,152,284` |
| Stream scorer & tests | `TvCaps`, `best_caps`, `best_learned("dv81Hls")`, `best_tv_lacks_dts`, `best_net_mbps`, `best_rate`, `best_pick`; rejects cams, uncached debrid, `< 8`-seed torrents, Hi10P, above-panel; computes `size / runtime` bitrate; `tests/{best,dovi,dts,strip}` exist | `src/core/best.h`, `src/core/best.c:218-243`, `tests/` |
| Taste engine | Love/Like/Not for me, `TQ_*` quiet signals, daily worker walk, Naive Bayes `tastectx.c`, `TgOut` (`p[120]`, `lst[4][40]` = Because ×2, Hidden gems, New for you), `TgInput.appetite`, `assets/awards.json`, 5-of-14 -> 90-day rest, `taste_row`, `TMD_*`, `tg_recent`, `traktrows.c`, `tasteoffer.c`, `img_prefetch_pri`, counts-only logs | `src/core/taste.h`, `src/core/tastegraph.h`, `src/core/tastectx.h`, `src/core/taste.c:193,283` |
| Other existing modules | `whos.c` PIN pad + `orbs.c`; `spoil.c` + `img_get_shaped` fit 10+; `strip.h`; `seekprev`/`prevsrc`; `player.c` skips (chapters, IntroDB, TheIntroDB, AniSkip) & `dts_convert`; `saver.c`; `httpd.c` phone typing; `lglass_switch`; `bgt_release_now` & `pace_period() > 21.5` shedding | `src/screens/whos.c:18,356`, `src/ui/img.h:16`, `src/screens/player.c:1272-1273,2173`, `src/screens/btrailer.c:104` |
| Keys & video plane | `keys.h` lacks `K_0..K_9` and `K_MIC`; `main.c:343-346` sends digits only to `app_text()`; global Red=Settings / Green=Search / Yellow(Home)=Edit Home / Info=Stats for nerds; Detail episodes bind Blue & Yellow to watched; `video_set_window`/`crop` resize without reload | `src/core/keys.h`, `src/main.c:343-346`, `src/core/app.c:1042,1110-1115`, `src/screens/detail.c:543`, `src/platform/webos/video_webos.c:507-529` |
| Nuvio TV reference | `--home-content-start: 104px`, `212x318`, `419x236`, `* 2.66` expand, hero rotate `20s`/`10s`, `HOME_CATALOG_REFRESH_TTL_MS = 15 min` | `tvsmart/src/css/components-16.css:30,62-71`, `homeConstants.js:3-4,60` |

### 1.2 Wrong Claims (with the Truth)

1. **"`board.c` is where everything meets. Home, Discover and Library share one 2,924-line engine"** (§10): **Wrong.** `board.c` drives **Home (`boards[0]`) and Discover (`boards[1]`) only** (`src/screens/board.c:71,89-90`). Library is an independent 397-line screen in `src/screens/lib.c`. `app_is_board()` returns true for `SCR_LIB` solely for top-bar and background-trailer eligibility.
2. **"IMDb / Trakt / RT scores (`rating.c`)"** (§3.3): **Wrong file.** `src/core/rating.c` fetches official *age/parental certifications* (MPA/FSK/CNC for the viewer notice; `src/core/rating.h:1-8`). Review scores (Trakt ratings, Rotten Tomatoes via Wikidata, Metacritic, TMDB votes) live in **`src/core/reviews.c`**.
3. **"Scrims as Home with the left one 10% stronger (`bg_set_mode(1)`)"** (§3.3): **Inverted.** `bg_set_mode(1)` selects `detail = 1` (`src/core/app.c:730-740`), which makes shading **weaker** (`dH` 0.78 -> 0.42 -> 0.06 vs Home `mH` 0.84 -> 0.50 -> 0.12, and drops the oval vignette) to show *more* of the cover art.
4. **"A 1-LSB dither in the gradient shader" / "Eight extra quads a frame"** (§1.2, §3.2, Step 2): **Wrong renderer architecture.** `src/ui/gfx.c` has **no gradient shader** — `gfx_rrect_v/h` emit vertex-colored quads on `P_PLAIN`/`P_ALPHA`/`P_SHAPE` (`gfx.c:354-381`). More importantly, Origin already avoids per-frame scrim quads by baking multi-stop shading once into a `640x360` alpha texture (`vig_tex`, `app.c:742`) and compositing it into `bg_bake` (`app.c:774`). Baking 1-LSB dither into `vig_tex` on CPU achieves band-free scrims with zero new shaders and zero per-frame overdraw.
5. **"Numbers that change in place ... use Inter's tabular figures (`tnum`)"** (§2.2): **Missing from code and plan.** `src/ui/text.c:359` hardcodes only `{ cv11, ss01 }` in `hb_shape()`, exposes no `tnum` switch, and Opus's 15-step plan never touches `text.c`.
6. **"Origin already has ... a poster that grows into a 16:9 card with its trailer inside"** (§0, §1.1, §1.2): **Overstated.** `board.c` + `btrailer.c` expand a poster **only after** the trailer stream is already playing steadily for `1.0s` (`src/screens/btrailer.c:118-122`: *"never before its first frames"*). Origin has no pre-trailer 1.2 s backdrop-only 16:9 dwell expansion (`597x336` with logo + facts); that state machine and expanded card layout are net-new work in `board.c`.
7. **"Estimated bitrate within 80% of the measured line"** (§3.5): **Regresses `best.c`.** `best_pick()` (`src/core/best.c:311-312,335`) intentionally uses `1.15x` headroom for direct/debrid (~87% of line, specifically relaxed from 30% so an 80 GB remux fits a 90 Mbps TV Ethernet port) and `1.6x` for P2P (~62.5%). Tightening direct to 80% reintroduces the bug Origin fixed.
8. **"`rowplan.c` budget: <= 150 TMDB requests/day, graph facts <= 4 MB, working set <= 8 MB"** (§5.6): **Contradicted by `tastegraph.c` and unenforced.** At tier 2 (`src/core/taste.c:172`: `seedsMax=20`, `rerank=100`, `factsMax=1500`), a single `tg_build()` runs `resolve` (up to 120) + `expand(seeds)` + `expand(trakt)` + `expand(frontier, 100)` + `tg_recent` (up to 8 discover pages + up to 80 expands) with **no daily request cap**. Adding incremental per-finish fetches, 6-hourly Top 10 calls (8/day), and cast/crew expands will breach 150/day unless an explicit daily counter is added. Neither the 4 MB disk cap nor the 8 MB heap cap is enforced by `tg_save()`.
9. **"LG's recent Magic Remotes (2023–2025 OLEDs) have no hardware number pad or colour keys"** (§6.1): **Wrong on model years, right on the US C6 rule.** 2023–2024 `MR23GA`/`MR24GA` remotes **still had physical 0–9 number pads** (US units lacked physical colour keys). LG dropped the physical number pad starting in **2025 (`MR25GA`)** and **2026 (`MR26GA`)**, while non-US `MR26GB` retains colour keys (`docs/C6-CAPABILITIES.md`). Opus's defensive rule (never require number/colour keys) is right for the user's US `OLED65C6PUA`, though Opus's own Sources wireframe wastes 6 prime left-column lines listing Red/Green/Yellow/Blue/1–9.
10. **Minor symbol/capability mismatches:** `app_ambient` (§3.9) is actually `app_ambient_guide/draw/glass_tex` (`app.h:127-129`); `TvCaps` (`best.h:10`) has no `hdr10plus` field (§3.5) and C6 has no HDR10+.

### 1.3 Unverifiable Claims (Need Measurement on the User's C6)

- **Live DV profile & Atmos output telemetry:** `src/platform/webos/video_webos.c:242,275` currently reads only `"hdrType"` (e.g. `"DolbyVision"`, no profile 5/7/8.1) and `"immersive":"ATMOS"` from `sourceInfo` (input track, not confirmed speaker output). Whether webOS 26 reports DV profile or FlexConnect output state to an unrooted app is unknown.
- **FlexConnect Luna state:** What `soundOutput` string `com.webos.settingsservice/getSystemSettings` returns for LG Sound Suite M5 speakers on firmware 43.22.38.
- **Voice search (`K_MIC` / Luna):** Whether an unrooted native SDL2 app receives the MR26GA mic key or can invoke `com.webos.service.ai.voice` / dictation IME.
- **Live plane resize stability:** Whether resizing from a 16:9 card to full-bleed (Opus's 12 s graduation) works glitch-free without `btrailer.c`'s `0.32s` black cover.
- **UI surface cadence & MR26GA scancodes:** Pending the `Settings > About > This TV` probe.

---

## 2. Disagreements Between the Proposals

### 2.1 Base Layout & Home Hero
Opus places a full-bleed `1920x1080` backdrop under three scrims (8 quads); Gemini uses Nuvio Modern's `1382x640` (72% W) top-right backdrop feathered left and bottom into `#000000`.  
**Winner: Gemini's `1382x640` top-right hero, rendered through Origin's `vig_tex` + `bg_bake`.** Leaving the left 538 px and bottom 440 px pure `#000000` delivers the exact Nuvio Modern silhouette, lower OLED APL, and zero per-frame scrim overdraw. Pair it with Opus's bottom-anchored left copy (`x=104`, `y=480`) and **reason kicker** instead of `% Match`.

### 2.2 Card Geometry, Radius & Focus Lift
Opus uses `224x336` r24 posters (`420x236` CW), `1.03` lift, no sibling dimming; Gemini uses `216x324` r18 (`424x238` CW), `1.045` lift, dimming siblings to `0.82`.  
**Winner: Hybrid — `216x324` r24 posters, `424x238` r24 CW, `1.03` lift, no sibling dimming.** `216x324` gives 12 px more vertical peek for the second row and tiles cleanly into a 7-column Library and Search grid so `img.c` achieves 100% texture-cache reuse across all three screens. Keeping Opus's `r24` preserves Nuvio Modern's softer card feel, and dropping sibling dimming prevents brightness flicker when stepping quickly across a row.

### 2.3 Navigation Pill, Sidebar & Home Clock
Both replace Origin's persistent top bar with Nuvio's top-left pill (`28,32`) -> `416px` `sglass_bake` drawer. Opus adds a top-right Home clock (both hide after 8 s / scroll); Gemini omits the Home clock entirely (clock only in drawer and Pause) and dims the pill to 36% after 3.5 s, hiding below row 1.  
**Winner: Gemini.** Dropping the Home clock eliminates an unnecessary static OLED hotspot and keeps the top-right hero art uncluttered.

### 2.4 Title Detail & Episodes
Opus puts a single white `Play` pill (`"Will play: ..."` sub-label) next to unlabeled 88×88 round icons (including `Sources`), and puts 2-line synopses under every episode card. Gemini puts side-by-side **`Play`** and **`Sources (42)`** pills on Detail and adds a `230px` **Focused Episode Preview Banner** above clean `448x252` episode cards.  
**Winner: Gemini's layout + Opus's `"Will play: ..."` sub-label.** Debrid users open Sources constantly — burying it behind an unlabeled circle icon adds friction. Separating episode synopses into a single preview banner keeps 24-episode seasons legible at 10 ft and integrates cleanly with `spoil.c`.

### 2.5 Sources Screen
Both adopt Nuvio's 40/60 full-screen split with a left `"Your setup"` card and pinned Best card. Opus uses **fixed-width tabular columns**, **honest 3-state chips** (`exact` / `fallback >` / `unknown`), and a **folded `Needs download (N)`** section, but lumps DV+HDR10 into yellow (`#FACC15`) and all audio into pink (`#F472B6`) while spending 6 left-column lines on colour/number key hints. Gemini splits badge hues (DV violet `#C4B5FD`, HDR10 amber `#FACC15`, Atmos cyan `#22D3EE`, other audio pink `#F472B6`) and shows addon loading status in the left column, but uses jagged variable-width pills and leaves uncached streams in the main list.  
**Winner: Hybrid — Opus's fixed columns, honest 3-state chips, and folded `Needs download (N)` + Gemini's DV-violet / Atmos-cyan color taxonomy and clean addon-status left column.**

### 2.6 Number & Colour Key Reliance
Gemini maps primary workflows to Red/Green/Yellow/Blue and `0–9` on every screen; Opus assumes **D-pad, OK, Hold-OK, Back, wheel, pointer, and mic only** and treats colour/number/transport keys as optional accelerators.  
**Winner: Opus's rule** (mandatory for the US `MR26GA` remote), applied even more strictly than Opus's own Sources wireframe: keep accelerators wired when received, but never print a 6-line colour-key legend on screen unless the remote supports them.

### 2.7 Preview-on-Focus Timings
Opus: hero `300ms`, expand `1.2s`, muted in-card trailer `3.0s`, **12s auto-graduate to full-bleed**. Gemini: hero `180ms`, expand `1.2s`, muted in-card trailer `1.6s`, no auto-graduation.  
**Winner: Third option — hero `220ms` (`board.c`'s `hs_ms`), 16:9 backdrop+logo expand `1.2s`, muted in-card trailer `2.2–2.5s`, NO 12s auto-graduation.** Starting the trailer at `1.6s` races the `280ms` card expansion and `btrailer` stabilization; auto-graduating to full-bleed at `12s` forces `btrailer.c`'s `0.32s` black cover while the user may simply be reading the synopsis. Keep audio muted by default, with Opus's optional "fade in after 4 s" setting opt-in.

### 2.8 Recommendations (`rowplan.c` vs Extended `taste.c`)
Opus introduces `rowplan.c`, rejects `% Match` in favor of reason kickers, locks a "never reorder visible rows" stability rule, and proposes a 30-poster `tastepick.c` screen. Gemini extends `TgNode` (`cast[5]`, `dir[2]`, `altBack[2]` inside existing TMDB `append_to_response`), surfaces Origin's `taste_moment()` mood pills inline above *For You*, uses a lightweight 12-poster cold-start strip, and adds `% Match` + a hardcoded `OLED Reference` row.  
**Winner: Hybrid — Opus's `rowplan.c`, reason kickers (drop `% Match`), and row-stability guarantee + Gemini's inline `taste_moment()` mood pills, bundled `TgNode` extension, and 12-poster cold-start strip (drop hardcoded `OLED Reference`).**

### 2.9 OLED Care & Player Strip
Opus caps text at `#F5F5F5`, dims paused OSD at `30s`, enters screensaver at `5 min`, and places the signal strip at `y=840` with strict 3-tier honesty (green/amber/red dots). Gemini caps bulk text at `#EAECEF` (88%), runs a `±2px` pixel-shifted Pause overlay at `8s`, enters screensaver at `120s`, puts the strip at `y=108`, and explicitly forbids `sglass_bake` on in-player trays.  
**Winner: Hybrid — Gemini's `#EAECEF` text cap, `±2px` pixel shift, 2–3 min screensaver, and no-`sglass_bake`-in-player rule + Opus's `30s` pause-dim delay (8 s is too quick), `y=840` strip placement, and strict 3-tier honesty model.**

### 2.10 Search, Library & Settings
- **Search:** Opus keeps a persistent left OSK (`640x420`) beside a 4×2 `224x336` grid + People row; Gemini uses a top full-width search + Voice + Phone QR strip and auto-hides the compact OSK once focus moves into results (or after Voice/QR input). **Winner: Gemini's auto-hiding OSK + top Voice/QR strip** (recovers 500+ px for results once spoken/typed), using unified `216x324` posters and Opus's People row.
- **Library:** Both retain Origin's focused-title hero + category chip rail + 7-column poster grid (`src/screens/lib.c`). **Winner: Converge on `216x324` r24 posters** with titles hidden by default (hero already names the focused item).
- **Settings:** Opus puts `C_SURF1` + `sglass_bake` on the right pane; Gemini uses Nuvio's crisp `#0E0F12` rounded workspace (`r=36`, 1px hairline) inside `#000000` with zero glass blur. **Winner: Gemini's `#0E0F12` container** (sharper legibility on OLED, zero glass bake cost on category switches), adopting Opus's clean category ordering with **Picture & Sound** promoted to #2.

---

## 3. What Opus Has That Gemini Lacks (Adopt These)

1. **Honest 3-state format chips (`exact` / `fallback >` / `unknown`)** and the **"never claim what the TV did not report"** rule for the player signal strip (Gemini's mockups invent `RPU active` and `Zero transcode` claims webOS does not expose).
2. **Fixed-column alignment on Sources rows** and the **folded `Needs download (N)`** bucket for uncached debrid and `< 8`-seed torrents.
3. **Centralized `src/ui/tokens.h`** header to remove duplicated screen constants.
4. **D-pad / OK / Back / wheel / pointer / mic-only baseline** for the US `MR26GA` remote.
5. **Explicit Home stability guarantee** (*never reorder visible rows; swap only on re-entry or return to row 0*) and **reason kickers** instead of `% Match`.
6. **Explicit single-decoder priority (`film > seek preview > card preview > warm sources`)** and **Reduce Motion** specification (`120ms` fades, no dwell expand, previews off).
7. **1-LSB dithering on dark OLED scrims** (baked once on CPU in `vig_tex`).
8. **Non-goals list (§9):** no hero auto-rotation, no sound-on-arrival previews, no `% Match`, no glass on cards.

---

## 4. FlexConnect Audio & 1080p GLES2 60 fps Conflicts

### 4.1 FlexConnect & LG C6 Hardware Conflicts (Both Proposals)
- **Wrong Atmos default:** Both proposals rank **TrueHD Atmos via eARC** #1 across Sources, Detail, Player, and Settings wireframes. On the user's **OLED65C6PUA + two LG Sound Suite M5 speakers (Dolby Atmos FlexConnect)**, the TV decodes audio itself: **DD+ Atmos (E-AC-3 JOC)** is the real Atmos path and **TrueHD cannot play**.
- **HDR10+ & DTS:** Both proposals rank `HDR10+` above `HDR10` and assume DTS awareness/passthrough. Per `docs/C6-CAPABILITIES.md`, the C6 has **no HDR10+** (base HDR10 only) and **no DTS decoder or passthrough**. Remove the HDR10+ preference bonus on C6 and never mark DTS as exact.
- **Required ranking & chip matrix for `best.c` and Sources:**

| Audio Path (Settings > Picture & Sound) | #1 Picture Target | #1 Audio Target | TrueHD-Only Stream Handling | DTS Stream Handling |
|---|---|---|---|---|
| **TV + FlexConnect (Default)** | DV (P5 / P8.1 / proven P7 -> 8.1) > HDR10 = HDR10+ base > HLG > SDR | **DD+ Atmos (E-AC-3 JOC)** > DD+ 5.1 > AC-3 5.1 > AAC | Penalized (existing `best.c:232-234`); chip shows fallback/unplayable (`TrueHD > No audio` or `TrueHD > DD 5.1` if companion track exists) | Penalized / converted (`dts_convert`); chip shows `DTS > DD 5.1` outline |
| **eARC Receiver (Secondary)** | Same | **TrueHD Atmos** > DD+ Atmos > TrueHD 7.1 > DD+ 5.1 > AC-3 | Allowed & rewarded only when eARC passthrough is confirmed/selected | Still fallback on C6 (no DTS passthrough per `C6-CAPABILITIES.md`) |
| **TV Speakers** | Same | DD+ Atmos (TV virtualized) > DD+ 5.1 > AC-3 > AAC | Penalized; fallback chip | Penalized / converted; fallback chip |

- **Telemetry honesty:** Until `tvprobe.c` and test clips confirm what webOS 26 exposes for FlexConnect `soundOutput`, DV profile numbers, and Atmos output, show unconfirmed attributes in Opus's *unknown* (file-labelled) state.

### 4.2 1920×1080 GLES2 @ 60 fps Performance Conflicts
1. **Opus's 8 live scrim quads + dithered gradient shader:** Adds ~1.2 screens of blended full-screen overdraw per frame on Home. **Fix:** Bake Nuvio's multi-stop feather + 1-LSB CPU dither into `vig_tex` (`app.c:742`) and composite once into `bg_bake` (1 opaque quad/frame, keeps `app_occluder`).
2. **Opus's 8-pass outlined Top 10 numerals (§3.2):** 8 offset draws × 5–6 visible cards = 40–48 large overlapping alpha quads/frame. **Fix:** Pre-rasterize outlined digits `1..10` once into cached alpha textures (1 quad per card).
3. **Opus's 12 s live graduation from card to full-bleed:** `video_set_window` is asynchronous (`stepped`) on webOS; `btrailer.c:133-138` requires a `0.32s` cover to hide resize glitches. **Fix:** Drop auto-graduation; stay in-card on dwell.
4. **Opus's 1.5 s Home dwell warm-sources prefetch (§4.4):** Firing every stream addon while pausing briefly on Home cards competes with `img_pump`/TLS workers and risks addon rate-limiting. **Fix:** Run warm-sources prefetch **on Detail open** (zero Home dwell thrash), or gate Home dwell prefetch behind `>= 2.5s` opt-in.
5. **Gemini's `sglass_bake` on the Player Signal Chain HUD (`proposal-gemini.md:445`):** Contradicts Gemini's own line 463 rule (*never `sglass_bake` over live video* — the video plane sits beneath GLES2, so baking captures black and triggers a mid-frame FBO switch). **Fix:** Use plain translucent dark panels (`rgba(10,11,14,0.88)`) for all in-player HUDs and trays.
6. **Gemini's `256x384` Search posters vs `216x324` Home/Library:** Breaks `img.c` cache reuse and doubles decode churn. **Fix:** Unify on **`216x324`** across Home, Library, and Search.
7. **Opus's in-place edits to `board.c` (2,924 lines) & `player.c` (476 KB):** Creates heavy upstream merge drift against Stremio Origin. **Fix:** Adopt Gemini's modular isolation (`board_noir.c`, `streams_noir.c`, `signalhud.c`, `rowplan.c`) behind minimal dispatch hooks.

---

## 5. Merged Positions (Lock-In Decisions for Final Spec)

1. **Architecture & Upstream Isolation:** Build `LY_NOIR` on Origin's C/GLES2 engine, isolated into `src/ui/tokens.h`, `src/screens/board_noir.c`, `src/screens/streams_noir.c`, `src/ui/signalhud.c`, and `src/core/rowplan.c` behind thin hooks.
2. **OLED Palette & Type:** `#000000` canvas, `#EAECEF` (88%) body text cap, `#FFFFFF` reserved for transient focus/active pills, neutral `#0E0F12`/`#16181D`/`#20232A` surfaces, no violet glass tint; add `tnum` OpenType feature support to `src/ui/text.c` for tabular figures.
3. **Home Stage:** Nuvio Modern `1382x640` (72% W) top-right hero with CPU-dithered `vig_tex` + `bg_bake` feathering; bottom-anchored left copy at `x=104` with Opus's **reason kicker** (no `% Match`); collapsed top-left pill (`28,32`) opening a `416px` `sglass_bake` drawer; **no Home clock**.
4. **Unified Cards:** `216x324` r24 posters across Home, Library, and Search (100% `img.c` cache sharing), `424x238` r24 Continue Watching cards, `1.03` focus lift + `4px` outer white ring (no sibling dimming), left-anchored horizontal scroll, 1-quad pre-rasterized Top 10 numerals.
5. **Dwell & Previews:** `220ms` hero debounce; `1.2s` inline `576x324` 16:9 backdrop+logo expansion (`gfx_live_shapes(1)` during tween only); `2.2–2.5s` muted in-card trailer via `btrailer.c`; **no 12s auto-graduation**; single-decoder priority `film > seek preview > card preview > warm sources`; Reduce Motion disables dwell expand & previews.
6. **Detail & Episodes:** Side-by-side `[▶ Play / Resume]` (with `"Will play: ..."` sub-label) and `[☰ Sources (N)]` pills backed by Detail-open warm sources (30 min cache, 1 in flight); scores from `reviews.c` (not `rating.c`); `230px` Focused Episode Preview Banner above `448x252` spoiler-safe cards.
7. **Sources Screen:** Full-screen 40/60 split; left column = logo + `"Your setup"` card + addon loading status (no colour-key wall); right column = **fixed tabular columns**, **honest 3-state chips** (`exact` / `fallback >` / `unknown`) with **DV-violet / Atmos-cyan badge hues**, and folded **`Needs download (N)`** footer.
8. **FlexConnect-First Audio & C6 Scoring:** Default profile = **TV + FlexConnect** (**DV P5/P8.1/proven P7->8.1 + DD+ Atmos / E-AC-3 JOC** #1; TrueHD-only penalized and shown as fallback/unplayable); **eARC receiver (TrueHD Atmos)** as secondary profile; HDR10+ scored equal to HDR10 on C6; retain `best.c`'s `1.15x` direct bitrate headroom.
9. **Player OSD & Honest Telemetry:** Signal strip at `y=840` with strict 3-tier honesty (`pipeline > app conversion > file-labelled unknown`) and green/amber/red dots; translucent-only (`rgba`, zero `sglass_bake`) Audio/Subtitles/Sources/Info trays; Pause dims with `±2px` pixel shift at `30s` and enters OLED screensaver at `2–3 min`.
10. **Recommendations (`rowplan.c`):** Extend `TgNode` with `cast[5]`/`dir[2]`/`altBack[2]` inside existing TMDB `append_to_response` calls; add a hard `<= 150 req/day` TMDB cap and disk budget; keep Opus's **no-reshuffle-on-screen** stability rule, Gemini's inline `taste_moment()` mood pills on *For You*, and a 12-poster cold-start onboarding strip.
11. **Remote Baseline (US MR26GA-safe):** Every action reachable via **D-pad, OK, Hold-OK, Back, wheel, pointer, and mic** alone; colour, number, and transport keys are silent accelerators when present.
12. **Hardware Verification Gate:** Collect `Settings > About > This TV` (`tvprobe.c`) and test-clip results on the user's OLED65C6PUA + M5 FlexConnect (verifying `soundOutput`, DV profiles, `hdrType`/Atmos events, UI surface cadence, and `MR26GA` scancodes) before locking Sources chips, Player signal strip, accelerators, and Voice search.
