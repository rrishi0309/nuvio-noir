# Nuvio Noir: UI design proposal (Opus)

Status: proposal for comparison with the Gemini proposal; nothing here is built yet.
Target: LG C6 OLED (2026, webOS 26, α11 Gen 3, Magic Remote), UI plane 1920x1080 over a 4K video plane.
Every number is in layout units of the 1920x1080 plane (`SB_W` x `SB_H` in `src/ui/gfx.h`).

## 0. The position in one paragraph

Build **Nuvio's "Modern" home composition and visual tokens on Origin's engine, with Netflix's behaviour on
top**. Nuvio Modern is the look the user likes, and it is a flat design (gradients, 24px radii, a white ring,
one typeface) that this renderer draws at almost no cost. Origin already has nearly every *behaviour* Nuvio and
Netflix need (a row engine, a poster that grows into a 16:9 card with its trailer inside, shared-element page
transitions, baked glass sheets, a background trailer, Taste recommendations, a best-stream scorer). So the work
is a new layout and a re-skin, not a port. The three things I add that neither app has: **honest format chips**
(a chip says whether Dolby Vision / Atmos will reach *this* TV and receiver as labelled, or fall back), a
**"Your setup" panel** on the Sources screen that explains the best pick, and a **row planner** that orders
Home per profile the way Netflix does, computed on the TV from Origin's Taste graph.

## 1. Base choice

### 1.1 What each candidate base really is

| | Nuvio "Modern" (official TV app) | Origin (this repo) |
|---|---|---|
| Home composition | Focus-driven hero: art on the right 72% x ~650px (or full-bleed), copy at x 104 from y 40 to 494, rows in the bottom 52% (y 518-1080), one row in view plus the next row's title (`css/components-16.css`, `-17.css`) | Classic: hero text top-left 52% wide at y 100, rows from y 478; Cinema: full-screen art, one 16:9 shelf at the foot; Unfold: compact rows, the focused card opens into a 1180x360 unit (`board.c` `LY_*`) |
| Cards | Poster 212x318 r24, landscape 318x179, CW 419x236, gap 24; a focused poster expands to 16:9 (`* 2.66` = 564 wide) after 3 s and plays its trailer | Board posters 300x450 r14 (5.5 across), wide 500x281, gap 28; trailer in poster exists (`board_trailer_rect`), lift 1.06 + glare |
| Focus | 4px ring in the accent (white by default), no scale in Modern, 1.01-1.02 in Classic, 120-180 ms ease-out | 5px white ring, lift, glare sweep, `GLIDE_DUR 0.28` on `EASE_ROW`, all times x `ANIM_SPEED 0.83` |
| Navigation | Collapsed pill top-left (88 high at 28,32) that opens a 416-wide sidebar | Top bar with liquid-glass tabs (Settings, Search, Discover, Home, Library, face) |
| Colour | Near-black `#0D0D0D`, elevated `#1A1A1A`, card `#222`, text `#FFF / #B3B3B3 / #808080`, default theme monochrome white; several alternative palettes (`js/ui/theme/themeColors.js`) | `PAGE` `RGB(12,11,17)`, 18 accents + dynamic per-title accent, violet-tinted glass |
| Sources | Full-screen two-column route: logo left, stream cards right (r24, padding 32), coloured badges | 960-wide side sheet from the right, addon chips, "Best fit for this TV" row, details panel |
| Type | Inter (via CSS), title 51.5/66, body 25.2/36, row title 26/600 | InterVariable (bundled), FreeType + HarfBuzz, cached line textures |

### 1.2 Cost in this renderer

Origin draws everything immediate-mode each frame through `gfx.c`: SDF rounded rects and rings (batched, one
shader), two-stop gradients (`gfx_rrect_v/h`), textured quads, cached text lines, an alpha hole for the video
plane (`gfx_hole`), offscreen targets used only for one-off bakes. What is cheap: radii, rings, gradients,
fades, translations and scales of whole groups (`gfx_offset_push`, `gfx_scale_push`, `gfx_opacity_push`). What is
expensive: per-frame blur (forbidden), many distinct text strings appearing in one frame (rasterising is
budgeted per frame, `text_line` returns NULL when spent), decoding big images, and anything needing a second
video decoder.

| Option | Reuses | New work | Relative size | Verdict |
|---|---|---|---|---|
| A. Literal Nuvio port | Images, text, sheets | Re-create a flexbox layout model, sidebar, stream route, detail, player in Nuvio's structure; drop Origin's layouts | L (the whole UI layer) | No. The DOM structure does not map to an immediate-mode renderer; we would rebuild behaviours Origin already has |
| B. Origin layouts + Nuvio colours | Everything | Palette, radii, ring colour | S | No. Keeps the top bar, 300x450 cards and the Classic hero: it is not the look the user asked for |
| **C. Hybrid (chosen)** | Row engine, CardPrep, lift/ring/pill widgets, trailer-in-poster, bg trailer, shared elements, glass bake, streams sheet, best.c, Taste | One new Home layout `LY_NOIR` in `board.c`; tokens; nav pill + sidebar; Sources re-layout; detail header; OSD strip; row planner | M | **Yes** |

Why C is cheap where it matters: Nuvio Modern differs from Origin Classic mainly in *constants* (hero copy
box, row viewport top, card sizes, radii, ring) and *gradient stops*, which are data, plus three behaviours
Origin already has in some form (poster expands to 16:9, trailer in the card, focus-driven hero). Drawing
Nuvio's five-stop scrims costs eight extra quads a frame. Nothing in Nuvio Modern needs per-frame blur.

Costs I accept on purpose: Origin's three layouts and the Appearance studio stay (Noir becomes the fourth layout
and the default), because removing them would touch more of `board.c` than adding one.

## 2. Design tokens

All tokens go into one new header, `src/ui/tokens.h`, so screens stop carrying local constants.
Colours are `0xAARRGGBB` as `gfx.h` writes them.

### 2.1 Colour

| Token | Value | Use / reasoning |
|---|---|---|
| `C_PAGE` | `#000000` | Every page background. True black: OLED pixels off, no glow at the bezel, and the auto brightness limiter (ABL) keeps the art bright because the UI isn't. Nuvio uses `#0D0D0D`; on an OLED that is a lit, slightly grey frame |
| `C_SURF1` | `#0B0B0D` | Base under sheets and the sidebar before their glass fades in |
| `C_SURF2` | `#16161A` | Chips, placeholders, unfocused list rows, Search keys |
| `C_SURF3` | `#222228` | Focused list row fill (Nuvio's `--card-bg` `#222`, a touch cooler) |
| `C_LINE` | `#FFFFFF` @ 12% | Hairlines, chip outlines (Nuvio uses 12-24% white) |
| `C_TEXT1` | `#F5F5F5` | Primary text. Not pure white: static UI text spends less on the white sub-pixel |
| `C_TEXT2` | `#B3B3B3` | Secondary (Nuvio) |
| `C_TEXT3` | `#808080` | Tertiary (Nuvio). 5.3:1 on black, fine at 20px and up |
| `C_FOCUS` | `#FFFFFF` | Focus ring and the focused button fill (Nuvio's default monochrome theme) |
| `C_ON_FOCUS` | `#111111` | Text on a white fill (Nuvio `--on-secondary`) |
| `C_ACCENT` | `#FFFFFF` by default | Progress bars, selected chips. Origin's 18 accents and the per-title dynamic accent remain options in Appearance; "Noir" (white) is the default |
| `C_SCRIM` | `#000000` with alpha stops | All scrims fade to the page colour, so the art melts into true black |

Format chip colours (Nuvio's stream badge family, `css/components-51.css`, kept so Nuvio users read them the
same way; text / fill / outline):

| Chip | Text | Fill | Outline |
|---|---|---|---|
| Resolution (4K, 1080p) | `#F5F5F5` | `#16161A` | `#FFFFFF` 24% |
| Dynamic range (DV, HDR10+, HDR10) | `#FACC15` | `rgba(251,188,5,.12)` | `rgba(251,188,5,.38)` |
| Audio (Atmos, TrueHD, DD+) | `#F472B6` | `rgba(236,72,153,.10)` | `rgba(236,72,153,.34)` |
| Instant / cached, healthy swarm | `#4ADE80` | `rgba(0,183,79,.14)` | `rgba(0,183,79,.42)` |
| Language | `#5EEAD4` | `rgba(20,184,166,.10)` | `rgba(20,184,166,.34)` |
| Size | `#FFFFFF` | `#0A0C0C` | none |

**Honest chip states** (new): *exact* = filled as above, the format reaches this TV / receiver as labelled;
*fallback* = outline only, text dimmed to 70%, with what actually plays after an arrow ("TrueHD Atmos > DD 5.1",
"DV 7 > 8.1"); *unknown* = outline only, no arrow, used when the label comes only from the file name and the TV
has not confirmed it. The rules come from `best.c` (`TvCaps`, `best_learned`, `best_tv_lacks_dts`) and the M1
sound-path detection.

### 2.2 Type (InterVariable, already bundled in `assets/fonts`)

| Token | px / line | Weight | Tracking | Use |
|---|---|---|---|---|
| `T_DISPLAY` | 72 / 80 | 700 | 0 | Detail title when there is no logo (Nuvio `--detail-title-size`) |
| `T_HERO` | 52 / 66 | 700 | 0 | Home hero title without a logo (Nuvio 51.52 / 66.24) |
| `T_H1` | 40 / 48 | 700 | 0 | Screen titles: Sources, Settings, Search sections (Nuvio section title 40) |
| `T_ROW` | 28 / 34 | 600 | +0.2 | Row titles. Nuvio uses 26; 28 reads better from 2.5 m on 65" and up |
| `T_BODY` | 25 / 36 | 400 | +0.5 | Hero description (Nuvio 25.2 / 36) |
| `T_BODY_L` | 26 / 38 | 400 | +0.3 | Detail synopsis |
| `T_META` | 24 / 30 | 500 | 0 | Meta lines, list primary text |
| `T_LABEL` | 22 / 28 | 600 | 0 | Buttons, chips, kicker (kicker: caps, +1.2) |
| `T_CAPTION` | 20 / 26 | 500 | 0 | Secondary list text, sub-labels, key hints |
| `T_MICRO` | 17 / 22 | 600 | +0.4 | Tags inside cards ("S2 E4") only |

Numbers that change in place (time, sizes, bitrates) use Inter's tabular figures (`tnum`) so columns do not
jitter. Nothing on a 1080p plane goes below 17px.

### 2.3 Spacing, radii, elevation

- Grid unit 4. Scale: 4, 8, 12, 16, 24, 32, 48, 64, 104.
- Gutters: content starts at **x 104** on every page (Nuvio Modern's `--home-content-start` and Android TV's
  52dp); right gutter 104. Top safe 40, bottom safe 40. webOS apps are not overscanned, so no 5% title safe.
- Row gap 48 (title to title spacing is card height + 48 + 58); card gap 24; title to cards 24.
- Radii: poster and 16:9 cards **24** (Nuvio); episode stills 20; list rows 20; chips 12; sheets 32;
  buttons and pills full (height / 2); avatars circles.
- Elevation on OLED: shadows are invisible on black, so depth comes from scale and the ring. Shadows only over
  art: `E1` 0 8 24 black 40% (a card over a bright backdrop), `E2` 0 18 36 black 34% (Nuvio's focused card),
  `E3` 0 0 64 black 60% (sheets over art).

### 2.4 Focus

- Ring: **4px `C_FOCUS`, outside the shape**, inner edge on the art's outline, radius = shape radius + 4
  (`gfx_ring_out`). Same ring on cards, chips, rows, avatars, buttons; on a white-filled button the ring sits
  4px out (a gap of page colour between), so it still reads.
- Lift: posters and 16:9 cards scale **1.03** about their centre (`lift_begin_z` with zoom 0.03; Origin's
  default is 0.06, Nuvio Modern uses none). The glare sweep plays once at 10% alpha. No lift on list rows.
- One ring per screen, gliding between targets (`Ring` / `Pill` in `widgets.h`) rather than popping.
- Pointer hover gives the same focus; there is no separate hover style.

### 2.5 Motion tokens (durations before `ANIM_SPEED`; curves are `anim.h` names)

| Token | Duration | Curve | Use |
|---|---|---|---|
| `M_FOCUS` | 140 ms | `EASE_SNAP` (.23,1,.32,1) | Ring and lift landing |
| `M_GLIDE` | 280 ms | `EASE_ROW` (.25,1,.5,1) | Row scroll, ring glide (Origin's `GLIDE_DUR`) |
| `M_EXPAND` | 220 ms | `EASE_EMPH` (.2,0,0,1) | Poster to 16:9, neighbours making room (Nuvio: 180 ms ease-out) |
| `M_HERO` | 400 ms | `EASE_CSS_EASE` | Hero backdrop crossfade (Nuvio Modern 400 ms) |
| `M_TEXT` | 240 ms | `EASE_CSS_EASEOUT` | Hero copy out and in |
| `M_SHEET_IN` / `OUT` | 320 / 220 ms | `EASE_STD` (.4,0,.2,1) | Sidebar, Sources, panels |
| `M_PAGE` | 360 ms | `EASE_EMPH` | Shared-element page change (`sx_begin`) |
| `M_PLAY` | 220 ms | `EASE_OUT` | Into and out of the player (`sx_begin_quick`) |
| `M_STAGGER` | 24 ms a row, 6 rows max | | List rows rising in |

## 3. Screens

Wireframes: one character is 16 px wide and one line is 30 px tall (120 x 36 characters for 1920 x 1080); the
numbers on the right are y. `#` and `=` mark the focused element.

### 3.1 Profile picker ("Who's watching?")

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|                                                                                                                       | 60
|                                                                                                                       | 90
|                                                                                                                       | 120
|                                                                                                                       | 150
|                                                                                                                       | 180
|                                                                                                                       | 210
|                                                                                                                       | 240
|                                                                                                                       | 270
|                                               Who's watching?   48/56 w700                                            | 300
|                                                                                                                       | 330
|                                                                                                                       | 360
|               +============+     +-----------+      +-----------+      +-----------+      +-----------+               | 390
|               #            #     |           |      |           |      |           |      |           |               | 420
|               #            #     |           |      |           |      |           |      |           |               | 450
|               #            #     |           |      |           |      |           |      |           |               | 480
|               #  208 lit   #     |  192      |      |           |      |           |      |           |               | 510
|               #            #     |           |      |           |      |           |      |           |               | 540
|               #            #     +-----------+      +-----------+      +-----------+      +-----------+               | 570
|               +============+                                                                                          | 600
|                                                                                                                       | 630
|                    Ava                Sam                Kids               Guest              + Add                  | 660
|                                                                                                                       | 690
|                                                                                                                       | 720
|                                                                                                                       | 750
|                                                                                                                       | 780
|                                              ( Manage profiles )    64h pill                                          | 810
|                                                                                                                       | 840
|                                                                                                                       | 870
|                                                                                                                       | 900
|                                                                                                                       | 930
|                                                                                                                       | 960
|                                                                                                                       | 990
|     OK choose . 1-5 pick . Back leave        orbs drift behind at 6%                                                  | 1020
|                                                                                                                       | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

- Shown at launch when the TV has more than one profile (skipped with one), and from the nav pill's face.
- Title 48 / 56 w700 (one step above `T_H1`), centred, y 270. Avatars: 192 circles in 304-wide columns,
  centred as a group (five: x 208-1728), top y 392; the focused one grows to 208 (Nuvio: 192 to 204 at 210 ms `(.22,1,.36,1)`; I use
  `M_FOCUS`) with the 4px ring. Names `T_META` at y 630, `C_TEXT2`, focused `C_TEXT1`.
- Kids profiles carry a small badge; locked profiles a lock glyph and Origin's PIN pad (`whos.c`).
- Background: page black with Origin's two accent glows (`orbs.c`, already used here) at 6% alpha, drifting
  (moving, so no burn-in).
- Choosing a profile loads its Taste, row plan and accent before Home fades in, so Home never repaints.

### 3.2 Home ("Noir" layout)

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
| ( o Ava  Home > )                                                                                          21:40      | 60
|     +----------------------------------+                                                                              | 90
|     |                                  |                                                                              | 120
|     |                                  |                       full-bleed backdrop 1920x1080,                         | 150
|     |    TITLE LOGO  max 544x160       |                       cover-cropped, anchored top-right                      | 180
|     |                                  |                                                                              | 210
|     |                                  |                                                                              | 240
|     +----------------------------------+                                                                              | 270
|      TOP 10 . #2 IN FILMS TODAY        <- kicker 22 caps                                                              | 300
|      IMDb 8.4 . 2024 . 2h 46m . Sci-Fi . 16+  [4K][DV][ATMOS]                                                         | 330
|                                                                                                                       | 360
|      Description 25/36 . 3 lines max . 806 wide ...                                                                   | 390
|      ...                                                                                                              | 420
|      ...                                                                                                              | 450
|                                                                                                                       | 480
|                                                                                                                       | 510
|      Continue Watching     <- row title 28/34 w600, y 518                                                             | 540
|     +==========================++--------------------------++--------------------------++--------------------------+  | 570
|     #                          #|                          ||                          ||                          |  | 600
|     #                          #|                          ||                          ||                          |  | 630
|     # 16:9  420x236  r24       #|                          ||                          ||                          |  | 660
|     #                          #|                          ||                          ||                    ...   |  | 690
|     # title . S2 E4 . 23m left #|                          ||                          ||                          |  | 720
|     #                          #|                          ||                          ||                          |  | 750
|     # ========------  62%      #|                          ||                          ||                          |  | 780
|     +==========================++--------------------------++--------------------------++--------------------------+  | 810
|                                                                                                                       | 840
|      Because you watched Arrival                                                                                      | 870
|     +-------------++-------------++-------------++-------------++-------------++-------------++-------------++--------+ 900
|     |             ||             ||             ||             ||             ||             ||             ||        | 930
|     |             ||             ||             ||             ||             ||             ||             ||        | 960
|     | 224x336     ||             ||             ||             ||             ||             ||             ||        | 990
|     | (peek)      ||             ||             ||             ||             ||             ||             ||        | 1020
|     |             ||             ||             ||             ||             ||             ||             ||        | 1050
+-----+-------------++-------------++-------------++-------------++-------------++-------------++-------------++--------+ 1080
```

Composition (Nuvio Modern, full-bleed variant):

- **Backdrop**: the focused title's backdrop at 1920x1080, cover-cropped, anchored top-right. Over it three
  scrims to `C_SCRIM`: left, x 0-1248 (65%), alpha 1.00 / .90 / .80 / .42 / 0 at 0 / 22 / 46 / 76 / 100%;
  bottom, y 691-1080, alpha 0 / .35 / .75 / 1 at 64 / 74.8 / 85.6 / 100% (both Nuvio's full-screen stops); top,
  y 0-160, alpha .55 to 0 (mine, for the pill and clock). Eight quads. A 1-LSB dither in the gradient shader
  stops banding on the panel (Origin breaks glass banding with grain; the scrims need the same).
- **Nav pill** at 28,32, 64 high, r32: the profile's face, the page name, a chevron. **Clock** at the top right,
  `T_META` at 60% white. Both fade out (200 ms) once focus goes below the first row, and after 8 s on any row.
- **Hero copy**, x 104, max width 806, bottom-anchored at y 480:
  logo box 544x160 (bottom-left aligned, y 104-264; the title in `T_HERO` when there is no logo);
  **kicker** at y 288 (`T_LABEL` caps): why this title is here ("TOP 10 · #2 IN FILMS TODAY",
  "BECAUSE YOU WATCHED ARRIVAL", "NEW EPISODE · FRIDAY", "S2 E4 · 23 MIN LEFT");
  meta at y 326 (`T_META`, `C_TEXT2`): IMDb badge, year, runtime or seasons, genres, certification, then format
  chips **only when known** (fade in at the end of the line, no reflow);
  description at y 372, `T_BODY`, 86% white, 3 lines.
- **Rows viewport** from y 518. The focused row's title sits at y 518; cards start at y 576. Rows scroll
  vertically so the focused row is always at the top of the viewport; rows above slide under the hero copy and
  fade out over the 40px above y 518.
- **Cards**: poster 224x336 r24, 16:9 420x236 r24, gap 24. Seven posters and a peek (104 + 7 x 248 = 1840).
  Under a 336 row the next row's title shows at y 960; under a 236 row its posters peek from y 918.
- **Horizontal scroll is left-anchored** (Netflix and Nuvio Modern): the focused card stays at x 104 once the row
  has scrolled, so the hero copy, the row title and the focused card share one left edge, and an expanding card
  always grows to the right.

Row kinds:

| Kind | Card | Notes |
|---|---|---|
| Continue Watching | 16:9 420x236 | Episode still or backdrop, title + "S2 E4 · 23m left" in a bottom gradient inside the card, 4px progress bar inset 12. Next-up episodes after a finished one (Nuvio's next-up rules) |
| Top 10 Films / Series | numeral + poster | Unit 352 wide: a 300px-tall numeral in `#000` with a 3px `#5A5A5A` outline (eight offset passes of one cached line) under the poster's left 40px. Fixed order 1-10 |
| Poster rows | 224x336 | For you, Because you watched X, genre and mood rows, Trakt, addon catalogs |
| Landscape catalogs | 16:9 420x236 | Addons that declare `posterShape: landscape` (Origin `lcat`) |
| Live TV | 178 round badges | Origin's live row, unchanged |

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|                                                                                                                       | 60
|     +----------------------------------+                                                                              | 90
|     |                                  |                                                                              | 120
|     |                                  |                       backdrop of the focused title                          | 150
|     |    TITLE LOGO                    |                                                                              | 180
|     |                                  |                                                                              | 210
|     |                                  |                                                                              | 240
|     +----------------------------------+                                                                              | 270
|      BECAUSE YOU WATCHED ARRIVAL                                                                                      | 300
|      IMDb 7.9 . 2016 . 1h 56m . Sci-Fi  [4K][DV][ATMOS]                                                               | 330
|                                                                                                                       | 360
|      Description ...                                                                                                  | 390
|                                                                                                                       | 420
|                                                                                                                       | 450
|                                                                                                                       | 480
|                                                                                                                       | 510
|      Because you watched Arrival                                                                                      | 540
|     +=====================================++-------------++-------------++-------------++-------------++-------------+| 570
|     #                                     #|             ||             ||             ||             ||             || 600
|     #                                     #|             ||             ||             ||             ||             || 630
|     # expanded 597x336, 16:9              #|             ||             ||             ||             ||             || 660
|     #                                     #|             ||             ||             ||             ||             || 690
|     # muted trailer plays in the card:    #|             ||             ||             ||             ||             || 720
|     # video plane window = this rect      #| 224x336     ||             ||             ||             ||             || 750
|     #                                     #| +373 px     ||             ||             ||             ||             || 780
|     #                                     #|             ||             ||             ||             ||             || 810
|     #                                     #|             ||             ||             ||             ||             || 840
|     # [logo 360x110]   1h 56m . DV . Atmos#|             ||             ||             ||             ||             || 870
|     +=====================================++-------------++-------------++-------------++-------------++-------------+| 900
|                                                                                                                       | 930
|      Top 10 Series Today                                                                                              | 960
|                                                                                                                       | 990
|       1 [poster]    2 [poster]    3 [poster]    4 [poster]    5 [poster] ...                                          | 1020
|                                                                                                                       | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

**Dwell on a card** (Netflix's tile preview, Nuvio Classic's expanded poster):

1. 0 ms: ring and lift land; the hero swaps (see 4.3 for the debounce).
2. 600 ms: the trailer is looked up and prefetched (no decoder yet).
3. 1.2 s: the poster grows to 16:9 at the same height, 597x336 (`M_EXPAND`), showing the backdrop, the logo
   (max 360x110, inset 24 from the bottom-left) and one line of facts. Cards to the right slide 373px.
4. 3.0 s, once the trailer has buffered: it plays **inside the card, muted**: the video plane's window is set to
   the card (`video_set_window`) and the card's art fades out over a rounded alpha hole (`gfx_hole` r24).
5. 12 s idle: the same stream **graduates to full-bleed** behind the hero (window to full screen, no reload); the
   rows and meta fade out over 600 ms, the logo stays (Nuvio's trailer-active rule). Any key brings it all back
   in 200 ms and the card returns to its poster.

Sound: muted by default; Settings > Home > Preview sound: Off / **After a moment** (fades in at 4 s of playing) /
On. Nothing ever plays with sound before the person has rested on it.

**Nav sidebar**: Left at a row's first card, or OK on the pill, opens a 416-wide sheet at 28,32 (h 1016, r32,
baked glass from `sglass_bake`): face and name, Search, Home, Discover, Library, Settings; items 88 high, r44,
icon 36 + `T_META` 600. Focused item: white fill, `C_ON_FOCUS` text. The current page: a hairline ring. Rows
dim to 50% behind it. Right or Back closes it.

### 3.3 Title detail

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|                                                                                                                       | 60
|                                                                                                                       | 90
|     +---------------------------------------+                                                                         | 120
|     |                                       |                     backdrop: the same picture                          | 150
|     |                                       |                     flies in from Home (shared)                         | 180
|     |                                       |                                                                         | 210
|     |       TITLE LOGO  max 640x200         |                                                                         | 240
|     |                                       |                                                                         | 270
|     |                                       |                                                                         | 300
|     +---------------------------------------+                                                                         | 330
|      #4 IN SERIES TODAY                                                                                               | 360
|      2024 . 3 Seasons . Drama . TV-MA     IMDb 8.4   Trakt 86%                                                        | 390
|      [4K] [DOLBY VISION] [ATMOS] [Instant]   (or: Checking sources ...)                                               | 420
|                                                                                                                       | 450
|      Synopsis 26/38 . 3 lines . 840 wide ...                                                                          | 480
|      ...                                                                                                              | 510
|      ...                                                                                                              | 540
|                                                                                                                       | 570
|      Starring A, B, C . Created by D            22, tertiary                                                          | 600
|                                                                                                                       | 630
|     +=======================+ +-----++-----++-----++-----++-----++-----+                                              | 660
|     #                       # |     ||     ||     ||     ||     ||     |                                              | 690
|     #  >  Resume S2 E4      # |Src  ||Trl  || +   ||Rate ||Eps  ||More |                                              | 720
|     +=======================+ +-----++-----++-----++-----++-----++-----+                                              | 750
|                                                                                                                       | 780
|      Will play: 4K DV . TrueHD Atmos 7.1 . 58 GB . RD instant     20, sub-label                                       | 810
|                                                                                                                       | 840
|      Episodes . More like this . Cast & crew . Collection . Reviews . Details   (Down)                                | 870
|                                                                                                                       | 900
|     +---------------------------+ +---------------------------+ +---------------------------+ +-----------------------+ 930
|     |                           | |                           | |                           | |                       | 960
|     |                           | |                           | |                           | |                       | 990
|     |                           | |                           | |                           | |                       | 1020
|     |                           | |                           | |                           | |                       | 1050
+-----+---------------------------+-+---------------------------+-+---------------------------+-+-----------------------+ 1080
```

- The backdrop is the one Home showed (no crossfade; the shared element keeps it). Scrims as Home with the left
  one 10% stronger (`bg_set_mode(1)`).
- Header at x 104, width 840: logo box 640x200 bottom-aligned at y 320 (title in `T_DISPLAY` otherwise),
  kicker y 344, meta y 382 with IMDb / Trakt / RT scores (`rating.c`), **availability chips** y 426 (warm
  sources, 4.4; "Checking sources..." with placeholder chips while they come), synopsis `T_BODY_L` y 470,
  3 lines, credits line y 600 `T_CAPTION` `C_TEXT3`.
- Actions at y 672, 88 high: **primary Play** pill (min 320 wide, white fill, `C_ON_FOCUS` text, a 4px resume bar
  inside its foot when resuming: "Resume S2 E4" / "Play" / "Play S1 E1"), then round 88 buttons: Sources,
  Trailer, My List (+ / ✓), Rate (Love / Like / Not for me, Origin's cycle), Episodes (series), More like this.
  A round button's name appears under it only while focused (`T_CAPTION`).
- **Sub-label under Play** at y 792, `T_CAPTION`: what Play will start ("Will play: 4K DV · TrueHD Atmos 7.1 ·
  58 GB · RD instant"). This removes the need to open Sources just to check.
- Down: the action block and everything under it slide up (Origin's existing detail motion) into Episodes,
  More like this (Taste graph neighbours), Cast & crew (round faces), Collection, Reviews, Details (languages,
  release, the chosen file's full name).

### 3.4 Episodes

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|     +----------------------+                                                                                          | 30
|     |                      |                                                                                          | 60
|     |  logo 360x100        |  Series name . 3 Seasons . up next S2 E5                                                 | 90
|     |                      |                                                                                          | 120
|     +----------------------+                                                                                          | 150
|     +-----------++===========++-----------++-----------+                                                              | 180
|     | Season 1  |# Season 2  #| Season 3  || Specials  |                                                              | 210
|     +-----------++===========++-----------++-----------+                                                              | 240
|                                                                                                                       | 270
|     +===========================+ +---------------------------+ +---------------------------+ +-----------------------+ 300
|     #                           # |                           | |                           | |                       | 330
|     #                           # |                           | |                           | |                       | 360
|     #                           # |                           | |                           | |                       | 390
|     # still 448x252 r20         # | still 448x252 r20         | | still 448x252 r20         | | still                 | 420
|     #                           # |                           | |                           | |                       | 450
|     #                           # |                           | |                           | |                       | 480
|     # ====----  31m left        # | watched (v)               | | blurred: unwatched        | | blurred               | 510
|     +===========================+ +---------------------------+ +---------------------------+ +-----------------------+ 540
|                                                                                                                       | 570
|     4 . Episode title    24 w600  5 . Episode title    24 w600  6 . Episode title    24 w600                          | 600
|     52m . 12 Mar 2024        20   52m . 12 Mar 2024        20   52m . 12 Mar 2024        20                           | 630
|     Synopsis 20/28, 2 lines       Synopsis 20/28, 2 lines       Synopsis 20/28, 2 lines                               | 660
|     ...                           ...                           ...                                                   | 690
|                                                                                                                       | 720
|                                                                                                                       | 750
|      More like this                                                                                                   | 780
|     +-------------++-------------++-------------++-------------++-------------++-------------++-------------++--------+ 810
|     |             ||             ||             ||             ||             ||             ||             ||        | 840
|     |             ||             ||             ||             ||             ||             ||             ||        | 870
|     |             ||             ||             ||             ||             ||             ||             ||        | 900
|     | 224x336     ||             ||             ||             ||             ||             ||             ||        | 930
|     |             ||             ||             ||             ||             ||             ||             ||        | 960
|     |             ||             ||             ||             ||             ||             ||             ||        | 990
|     |             ||             ||             ||             ||             ||             ||             ||        | 1020
|     |             ||             ||             ||             ||             ||             ||             ||        | 1050
+-----+-------------++-------------++-------------++-------------++-------------++-------------++-------------++--------+ 1080
```

- Header collapses to the logo at 104,36 (max 360x100) and one line: series, seasons, up next.
- Season pills at y 186: 64 high, r32, padding 28, `T_LABEL`; the selected season white-filled, the focused one
  ringed. They scroll as a strip (`strip.h`) when there are many.
- Episode cards from y 300: still 448x252 r20 (3.5 across: x 104 + 3 x 480), then number + title `T_META` 600,
  runtime and air date `T_CAPTION`, synopsis 20/28 two lines. Progress bar on the still (4px, inset 12),
  a 36 watched check top-right, unwatched stills and synopses blurred when spoiler protection is on (`spoil.c`,
  a blurred variant from `img_get_shaped` fit 10+, made once at decode).
- Focus lands on the next episode to watch. OK plays it with the best source; Hold OK opens Sources for it.
- Number keys jump to an episode (two digits inside 1 s).

### 3.5 Sources

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|     +-----------------------------+                                                                                   | 60
|     |                             |        Sources   40 w700      38 found . 2 add-ons still looking (o)              | 90
|     |                             |                                                                                   | 120
|     |   logo 480x140              |        (All 38)(4K)(DV)(Atmos)(Instant)(<=25 GB)(Torrentio)(Comet) >              | 150
|     |                             |                                                                                   | 180
|     +-----------------------------+       +=====================================================================+     | 210
|                                           # BEST FOR THIS TV                                                    #     | 240
|      S2 E4 . The Crossing     26 w600     #                                                                     #     | 270
|     +----------------------------------+  # [ 4K ] [ DV 8.1 . HDR10 ] [ TrueHD Atmos 7.1 ] 58.2 GB  62 Mb/s  RD #     | 300
|     | YOUR SETUP                       |  # DV + TrueHD Atmos via eARC . Remux . instant . fits your line       #     | 330
|     |                                  |  #                                                                     #     | 360
|     | Picture  Dolby Vision . 4K 120   |  +=====================================================================+     | 390
|     | Sound    eARC . TrueHD/Atmos on  |  +---------------------------------------------------------------------+     | 420
|     | Line     312 Mb/s (measured)     |  | [ 4K ] [ DV 5          ] [ DD+ Atmos 5.1    ]  18.4 GB  24 Mb/s  RD |     | 450
|     |                                  |  | Release.Name.2160p.WEB-DL.DV.DDP5.1.Atmos-GRP       Torrentio       |     | 480
|     | Change in Settings               |  +---------------------------------------------------------------------+     | 510
|     +----------------------------------+  +---------------------------------------------------------------------+     | 540
|                                           | [ 4K ] [ DV 7 > 8.1    ] [ TrueHD Atmos 7.1 ]  71.0 GB  76 Mb/s  AD |     | 570
|      Red     Dolby Vision only            | Release.Name.2160p.WEB-DL.DV.DDP5.1.Atmos-GRP       Torrentio       |     | 600
|      Green   Atmos only                   +---------------------------------------------------------------------+     | 630
|      Yellow  sort: best/size/res          +---------------------------------------------------------------------+     | 660
|      Blue    instant only                 | [ 4K ] [ HDR10+        ] [ DD+ Atmos 5.1    ]  22.9 GB  30 Mb/s  RD |     | 690
|      1-9     play row N                   | Release.Name.2160p.WEB-DL.DV.DDP5.1.Atmos-GRP       Torrentio       |     | 720
|      Hold OK details                      +---------------------------------------------------------------------+     | 750
|                                           +---------------------------------------------------------------------+     | 780
|                                           | [ 4K ] [ HDR10         ] (DTS-HD MA > DD 5.1)  54.1 GB  58 Mb/s  TB |     | 810
|                                           | Release.Name.2160p.WEB-DL.DV.DDP5.1.Atmos-GRP       Torrentio       |     | 840
|                                           +---------------------------------------------------------------------+     | 870
|                                           +---------------------------------------------------------------------+     | 900
|                                           | [1080] [ SDR           ] [ DD+ 5.1          ]   6.2 GB   8 Mb/s  RD |     | 930
|                                           | Release.Name.2160p.WEB-DL.DV.DDP5.1.Atmos-GRP       Torrentio       |     | 960
|                                           +---------------------------------------------------------------------+     | 990
|                                                                                                                       | 1020
|                                            Needs download (12)  >                                                     | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

The screen debrid users see most, so it is the one I spend the most design on.

- Full screen, opaque page black; the backdrop at 12% behind the left column only. Opened from Detail
  (Sources button, Hold OK on Play or an episode) and from the player.
- **Left column**, x 104-664: logo 480x140, the episode line, and a **"Your setup"** card (560x240, r24,
  `C_SURF2`): what the TV and line can do as the app knows it: picture (DV, HDR10+, max resolution from
  `best_caps`), sound (TV speakers / eARC receiver, TrueHD and DTS passthrough on or off), the measured line
  (`best_net_mbps`). It says *why* the list is ordered as it is, and links to Settings > Picture & sound.
  Under it, the key hints.
- **Right column**, x 704-1824: heading `T_H1` "Sources" with "38 found · 2 add-ons still looking" and Origin's
  spinner; a filter chip strip at y 150 (All · 4K · DV · Atmos · Instant · ≤ 25 GB · then one chip per addon;
  the selected chip white-filled).
- **Best for this TV** card at y 210, 1120x168: label `T_LABEL` caps, the source's facts, and a **why line**
  (`T_CAPTION`, `C_TEXT2`) made from the score's top reasons: "DV + TrueHD Atmos via eARC · Remux · instant ·
  62 Mb/s fits your line". Focus lands here; OK plays.
- **Rows** 1120x104, r20, 16 apart, transparent until focused (`C_SURF3` + ring). Line one in **fixed columns**
  so the eye can run down them: resolution (76), range (200: "DV 8.1 · HDR10", "DV 7 > 8.1", "HDR10+"), audio
  (230: "TrueHD Atmos 7.1"), then right-aligned tabular size, estimated bitrate (size / runtime, `best.c`
  already computes it), and the service ("RD" filled green when instant; "⏳" grey when it needs downloading;
  "👤 412" teal for a torrent's seeds). Line two: the release name, `T_CAPTION` `C_TEXT3`, ellipsised, and
  the addon right-aligned.
- Chips use the honest states (2.1): a DTS-HD track on the C6 (no DTS decoder, `best_tv_lacks_dts`) shows as
  "DTS-HD MA > DD 5.1" in outline; TrueHD Atmos without eARC passthrough shows "TrueHD Atmos > DD 5.1".
- Debrid files not cached yet and swarms under 8 seeds sit under a folded "Needs download (12)" at the end,
  never mixed into the list (best.c already refuses them for the auto pick).
- A "Resume last stream" row comes first when resuming (Origin's `R_RESUME`).
- Hold OK on a row: Origin's details panel (name, description, file). Right on a row: Copy link to phone (QR).

**The default best pick and why.** It is Origin's `best_rate` score (tested in `tests/best`), re-weighted for
the default preference "Dolby Vision + Atmos", within these hard limits: not a cam, cached if debrid, at least
8 seeds if a torrent, decodable here (no AV1 without the decoder, no 10-bit H.264), not above the panel's
resolution, and an estimated bitrate within 80% of the measured line. Inside that, roughly in order of weight:

1. Picture: DV the TV renders natively (profile 5, 8.1; profile 7 when the 8.1 conversion is known to work,
   `best_learned("dv81Hls")`) > HDR10+ > HDR10 > HLG > SDR; 4K over 1080p.
2. Sound: Atmos that arrives as Atmos (TrueHD Atmos with eARC passthrough on; DD+ Atmos always) > lossless
   multichannel that passes through > DD+ 5.1 > AC3 > AAC; a track that must be converted drops a step.
3. Source: Remux > Blu-ray encode > WEB-DL > WEBRip > HDTV.
4. Reliability: instant debrid > healthy swarm; then the audio language the profile asked for.
5. Ties: higher bitrate within the line, then the addon order.

`best.c` stays an additive score (it works and has tests); the change is new weights for the DV + Atmos
preference, a profile-7 rule, and a `reasons[3]` output that becomes the why line. Settings > Picture & sound >
Prefer offers: Dolby Vision + Atmos (default) · Highest quality · Smallest 4K · Fastest start.

With "Play the best source automatically" on (default on in Noir), Play on Detail skips this screen; Sources
is one press away (the button, Hold OK, or Blue in the player).

### 3.6 Player OSD

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|     +-------------------+                                                                                             | 60
|     |                   |                                                                                 21:52       | 90
|     |  logo 320x90      |                                                                         Ends at 23:14       | 120
|     +-------------------+                                                                                             | 150
|      S2 E4 . The Crossing     24 secondary                                                                            | 180
|                                                                                                                       | 210
|                                                                                                                       | 240
|                                                                                                                       | 270
|                                                                                                                       | 300
|                                                                                                                       | 330
|                                                                                                                       | 360
|                                                                                                                       | 390
|                                       4K video plane, seen through the UI plane (alpha 0)                             | 420
|                                                                                                                       | 450
|                                                                                                                       | 480
|                                                                                                                       | 510
|                                                                                                                       | 540
|                                              +------------------------+                                               | 570
|                                              |                        |                                               | 600
|                                              |                        |                                               | 630
|                                              |                        |                                               | 660
|                                              |  seek preview 384x216  |                                               | 690
|                                              |                        |                                               | 720
|                                              |                        |                       ( Skip intro )          | 750
|                                              +------------------------+                                               | 780
|                                                                                                                       | 810
|      [*DOLBY VISION 8.1] [*ATMOS . TrueHD > eARC] [*4K 23.976] [62 Mb/s]                                              | 840
|                                                                                                                       | 870
|     +-----------------------------------------------------------------------------------------------------------+     | 900
|                                                                                                                       | 930
|      1:12:04                                                                                             -38:16       | 960
|                                               +-----+ +=====+ +-----+                                                 | 990
|      Back: stop                               | <10 | # ||  # | 10> |     Audio/Subs Sources Episodes Next Info       | 1020
|                                               +-----+ +=====+ +-----+                                                 | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

- Scrims: top y 0-220, black .70 to 0; bottom y 700-1080, 0 to .85. Everything else is the video plane.
- Top left: logo 320x90 (or the title, 36 / 700) and "S2 E4 · The Crossing" `T_META` `C_TEXT2`. Top right:
  clock `T_META` 600 and **"Ends at 23:14"** `T_CAPTION` (Infuse, Plex).
- **Signal chain strip** at y 840 (x 104, chips 40 high): what is actually going out, each with a state dot:
  green = as the source, amber = converted, red = fallback. Examples: `● DOLBY VISION 8.1`,
  `● ATMOS · TrueHD > eARC`, `● 4K · 23.976`, `62 Mb/s`; or `● HDR10 (DV base layer)` in red when Dolby Vision
  could not be shown, `● DD 5.1 (from TrueHD)` in amber without passthrough. Sources of truth, in order: what
  the webOS media pipeline reports for the playing video and audio, then the app's own decisions (conversion,
  remux, `dts_convert`, the profile 7 HLS path), then the file's label (shown as *unknown* style). The strip
  never claims what the TV did not report.
- Progress at y 900: track 1712x6 r3, white 25%; buffered 45%; played `C_ACCENT`; grows to 10 when focused;
  a 20 thumb while scrubbing. Elapsed and remaining `T_META` tabular at y 930. Scrub preview 384x216 r16 above
  the thumb (Origin's `seekprev` / `prevsrc`).
- Controls at y 984: back 10, play / pause (96x72, focused by default), forward 10, then text buttons Audio &
  subtitles, Sources, Episodes, Next, Info.
- "Skip intro" / "Skip recap" pill bottom-right at y 720 (64 high), from Origin's existing skips in `player.c`
  (the file's chapters, IntroDB, AniSkip); at the credits, a next-episode card with a 10 s countdown
  (Netflix's post-play).
- **Info** (the Info key or button): a 640-wide right sheet, Infuse-style: Video (codec, profile, 3840x2160,
  frame rate, DV profile and layers, HDR fallback, bitrate), Audio (codec, channels, Atmos, passthrough or
  decoded, the device it goes to), Subtitles, Network (throughput, buffer seconds, service), Source (addon,
  file name, size). `T_CAPTION` key / value rows, tabular.
- Hides after 4 s without a key. Paused: the OSD stays 30 s, then dims to 40% with only title and time, which
  drift 2px a minute; after 5 min paused, the screensaver (`saver.c`).

### 3.7 Search (with voice)

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|     +=======================================+                                                                         | 60
|     #                                       #    Top results                                                          | 90
|     #  arri|                          (mic) #    +-------------+ +-------------++-------------+ +-------------+       | 120
|     +=======================================+    |             | |             ||             | |             |       | 150
|     +---------------------------------------+    |             | |             ||             | |             |       | 180
|     |                                       |    |             | |             ||             | |             |       | 210
|     |  a   b   c   d   e   f                |    |             | |             ||             | |             |       | 240
|     |                                       |    |             | |             ||             | |             |       | 270
|     |  g   h   i   j   k   l                |    | 224x336     | |             ||             | |             |       | 300
|     |                                       |    |             | |             ||             | |             |       | 330
|     |  m   n   o   p   q   r      96x64 keys|    |             | |             ||             | |             |       | 360
|     |                                       |    |             | |             ||             | |             |       | 390
|     |  s   t   u   v   w   x                |    |             | |             ||             | |             |       | 420
|     |                                       |    +-------------+ +-------------++-------------+ +-------------+       | 450
|     |  y   z   1   2   3   4                |    +-------------+ +-------------++-------------+ +-------------+       | 480
|     |                                       |    |             | |             ||             | |             |       | 510
|     |  [space]  [delete]  [clear]  [123]    |    |             | |             ||             | |             |       | 540
|     |                                       |    |             | |             ||             | |             |       | 570
|     +---------------------------------------+    |             | |             ||             | |             |       | 600
|                                                  |             | |             ||             | |             |       | 630
|      arrival                                     |             | |             ||             | |             |       | 660
|      arrival 2016                                |             | |             ||             | |             |       | 690
|                                                  |             | |             ||             | |             |       | 720
|      amy adams                                   |             | |             ||             | |             |       | 750
|                                                  |             | |             ||             | |             |       | 780
|      Mic: speak . Phone: scan the QR             +-------------+ +-------------++-------------+ +-------------+       | 810
|                                                                                                                       | 840
|                                                  People                                                               | 870
|                                                  +-------+ +-------+ +-------+ +-------+ +-------+ +-------+          | 900
|                                                  |       | |       | |       | |       | |       | |       |          | 930
|                                                  |       | |       | |       | |       | |       | |       |          | 960
|                                                  |       | |       | |       | |       | |       | |       |          | 990
|                                                  +-------+ +-------+ +-------+ +-------+ +-------+ +-------+          | 1020
|                                                                                                                       | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

- Left column (Netflix's left keyboard, Origin's own OSK): the query field 640x72 r36 at y 72 with a mic glyph;
  the keyboard 640x420 at y 180 (keys 96x64 r16, gap 12, letters, digits, space, delete, clear, 123);
  suggestions under it (`T_META`, 45 apart); a hint line "Mic: speak · Phone: scan the QR" (Origin's phone
  typing through `httpd.c` stays).
- Right column, x 816-1816: "Top results" 4 x 2 posters (224x336, 4 x 248 = 992 wide), then People (128
  circles), then one row per catalog that searches. Empty query: recent searches as chips and a Trending grid.
- **Voice**: the mic key (or OK on the mic glyph) opens a listening pill at the bottom centre (600x96, r48, a
  level meter, "Listening..."); the recognised words fill the field and results follow as typed text does.
  Holding Green anywhere does the same. Platform route: see risk 3.

### 3.8 Library

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|     +------------------------+                                                                                        | 60
|     |                        |                                                                                        | 90
|     |                        |                                                                                        | 120
|     |  logo 400x120          |                                                                                        | 150
|     +------------------------+                                                                                        | 180
|                                                                                                                       | 210
|      2016 . 1h 56m . Sci-Fi . IMDb 7.9 . watched twice                                                                | 240
|                                                                                                                       | 270
|      Two lines about the focused title ...                                                                            | 300
|      ...                                                                                                              | 330
|                                                                                                                       | 360
|     +===========++-----------++-----------++-----------++-----------++-----------++-----------+                       | 390
|     # My List   #| Continue  || Watched   || Collect.  || Trakt     || Cloud     || Sort >    |                       | 420
|     +===========++-----------++-----------++-----------++-----------++-----------++-----------+                       | 450
|     +-------------+ +-------------++=============+ +-------------++-------------+ +-------------++-------------+      | 480
|     |             | |             |#             # |             ||             | |             ||             |      | 510
|     |             | |             |#             # |             ||             | |             ||             |      | 540
|     |             | |             |#             # |             ||             | |             ||             |      | 570
|     |             | |             |#             # |             ||             | |             ||             |      | 600
|     |             | |             |#             # |             ||             | |             ||             |      | 630
|     | 224x336     | |             |#             # |             ||             | |             ||             |      | 660
|     |             | |             |#             # |             ||             | |             ||             |      | 690
|     |             | |             |#             # |             ||             | |             ||             |      | 720
|     |             | |             |#             # |             ||             | |             ||             |      | 750
|     |             | |             |#             # |             ||             | |             ||             |      | 780
|     +-------------+ +-------------++=============+ +-------------++-------------+ +-------------++-------------+      | 810
|     +-------------+ +-------------++-------------+ +-------------++-------------+ +-------------++-------------+      | 840
|     |             | |             ||             | |             ||             | |             ||             |      | 870
|     |             | |             ||             | |             ||             | |             ||             |      | 900
|     |             | |             ||             | |             ||             | |             ||             |      | 930
|     |             | |             ||             | |             ||             | |             ||             |      | 960
|     |             | |             ||             | |             ||             | |             ||             |      | 990
|     |             | |             ||             | |             ||             | |             ||             |      | 1020
|     |             | |             ||             | |             ||             | |             ||             |      | 1050
+-----+-------------+-+-------------++-------------+-+-------------++-------------+-+-------------++-------------+------+ 1080
```

- Origin's Library concept stays (the focused title on top, categories as one row, a big grid), restyled:
  logo 400x120 at 104,72, meta y 240, two lines y 285.
- Category chips at y 384 (60 high, r30): My List · Continue · Watched · Collections · Trakt lists ·
  Debrid cloud (M4) · Sort. Selected white-filled, focused ringed; each shows its count when focused.
- Grid from y 480: 224x336 posters, 7 columns, gap 24 across and 24 down; the focused line scrolls to y 480.
  Titles under posters off by default (Appearance setting), because the hero shows the focused one.

### 3.9 Settings

```text
0         160       320       480       640       800       960       1120      1280      1440      1600      1760
+-----------------------------------------------------------------------------------------------------------------------+ 0
|                                                                                                                       | 30
|                                                                                                                       | 60
|      Settings   40 w700                                                                                               | 90
|                                                                                                                       | 120
|                                    +----------------------------------------------------------------------------+     | 150
|       Profiles & accounts          |  PICTURE & SOUND                                                           |     | 180
|     +===========================+  | +========================================================================+ |     | 210
|     # Picture & sound           #  | # Sound system                             eARC receiver   >             # |     | 240
|     +===========================+  | +========================================================================+ |     | 270
|       Playback                     | +------------------------------------------------------------------------+ |     | 300
|                                    | | TrueHD and DTS passthrough               On            (o)             | |     | 330
|       Sources & debrid             | +------------------------------------------------------------------------+ |     | 360
|                                    | +------------------------------------------------------------------------+ |     | 390
|       Home & for you               | | Preferred picture                        Dolby Vision    >             | |     | 420
|                                    | +------------------------------------------------------------------------+ |     | 450
|       Appearance                   | +------------------------------------------------------------------------+ |     | 480
|                                    | | Preferred sound                          Atmos           >             | |     | 510
|       Subtitles                    | +------------------------------------------------------------------------+ |     | 540
|                                    | +------------------------------------------------------------------------+ |     | 570
|       Remote & voice               | | Dolby Vision profile 7                   Convert to 8.1  >             | |     | 600
|                                    | +------------------------------------------------------------------------+ |     | 630
|       Parental                     | +------------------------------------------------------------------------+ |     | 660
|                                    | | Largest source                           No limit        >             | |     | 690
|       Trakt & sync                 | +------------------------------------------------------------------------+ |     | 720
|                                    | +------------------------------------------------------------------------+ |     | 750
|       About                        | | Only instant (cached) sources            On            (o)             | |     | 780
|                                    | +------------------------------------------------------------------------+ |     | 810
|                                    | +------------------------------------------------------------------------+ |     | 840
|                                    | | Play the best source automatically       On            (o)             | |     | 870
|                                    | +------------------------------------------------------------------------+ |     | 900
|                                    | +------------------------------------------------------------------------+ |     | 930
|                                    | | Screen care (OLED)                       On            (o)             | |     | 960
|                                    | +------------------------------------------------------------------------+ |     | 990
|                                    |                                                                            |     | 1020
|                                    +----------------------------------------------------------------------------+     | 1050
+-----------------------------------------------------------------------------------------------------------------------+ 1080
```

- Origin's two panes stay: categories at x 104 (448 wide rows, 60 apart, `T_META` 600), the focused category's
  page on a panel at x 592-1824 (r32, `C_SURF1` + baked glass), rows 1168x60 r20, 90 apart, values right-aligned
  `C_TEXT2`, switches as Origin's `lglass_switch`.
- Categories regrouped: Profiles & accounts · **Picture & sound** (new, first after profiles) · Playback ·
  Sources & debrid · Home & for you · Appearance · Subtitles · Remote & voice · Parental · Trakt & sync · About.
- Picture & sound: Sound system (Auto / TV speakers / eARC receiver), TrueHD and DTS passthrough, Prefer
  (2nd list in 3.5), Dolby Vision profile 7 (Convert to 8.1 / Base layer only / Avoid), Largest source,
  Only instant sources, Play the best source automatically, Screen care (OLED).
- Home & for you: Smart row order (on), Show why ("Because you watched..." kickers, on), Top 10 rows (on),
  Previews (Off / Muted / **With sound after a moment**), Preview delay, Reset recommendations for this profile.
- Background: page black with the accent orbs at 6% drifting (Origin's `app_ambient`).

## 4. Focus and motion

### 4.1 Focus behaviour

| Element | At rest | Focused |
|---|---|---|
| Poster / 16:9 card | Art, r24 | Lift 1.03, 4px white ring outside, glare once at 10% |
| Expanded card (dwell) | | 597x336 16:9, logo + facts, then muted trailer |
| List row (Sources, Settings) | Transparent, hairline between | `C_SURF3` fill + ring, no lift |
| Chip / pill | `C_SURF2`, outline | Ring; selected = white fill |
| Primary button | White fill | Lift 1.04 + ring 4px out with a 4px gap |
| Round button | `C_SURF2` @ 80% | White fill, black icon, name under it |
| Avatar | 192 | 208 + ring |

### 4.2 Row scrolling

- Vertical: a new row glides to y 518 in `M_GLIDE`; the rows above fade out above y 478. A held Down steps a
  row per repeat with the glide re-targeted each time (no restart, no pop: Origin's `app_key_held` and
  `focus_pops` rules). The hero does not change while a key is held.
- Horizontal: left-anchored, `M_GLIDE`; held Left / Right moves at the remote's repeat rate (about 10 a second)
  with the ring travelling with the cards, not chasing them.
- Wheel: one notch = one row; pointer at a row's ends shows 64x336 paddles that page by 6 cards.
- An expanded card collapses (`M_EXPAND`) as soon as focus leaves it, at the same time as the scroll.

### 4.3 Preview-on-focus timings

| What | After focus rests | Notes |
|---|---|---|
| Ring, lift | 0 | |
| Hero text and backdrop swap | 300 ms (none while a key is held) | Crossfade `M_HERO`; Origin's gather step waits up to 450 ms for details, translation and logo so the copy changes once |
| Trailer lookup and prefetch | 600 ms | No decoder used |
| Poster grows to 16:9 | 1.2 s | Nuvio's default is 3 s; Netflix is near 1 s |
| Warm sources (4.4) | 1.5 s | At most one title in flight |
| Muted trailer in the card | 3.0 s and buffered | The video window is the card |
| Trailer full-bleed | 12 s idle | Same stream, window resized |
| Preview sound | 4 s after the trailer starts | When the setting allows |

### 4.4 Warm sources

When a title has been focused 1.5 s on Home (or its Detail opens), the app asks the addons for its streams in the
background, scores them with `best_rate`, and keeps the result for 30 minutes. Detail's chips and Play's
sub-label read it, and Play starts without waiting for addons. Limits: one title in flight, never while
playing, cancelled when focus moves on, and never for addons that need a download to answer.

### 4.5 Transitions

| From > to | Motion |
|---|---|
| Home > Detail | Backdrop stays; the logo flies from the hero box to the detail box (`sx_image`); rows slide down 80 and fade (240 ms); the detail header and actions rise 40 and fade in, 60 ms apart (`M_PAGE`) |
| Detail > Sources | Crossfade 200 ms; rows rise in with `M_STAGGER` (Origin's `row_in`) |
| Anything > Player | The art dashes into the frame (`sx_begin_quick`, 220 ms), the page fades to black, then the video. While it buffers: the chosen source's line ("4K DV · TrueHD Atmos · RD") under the spinner |
| Back | The page's entrance played backwards (Origin's `out` hook) |
| Profile chosen > Home | Avatar scales up 1.2 and fades as Home rises in from 40 (360 ms) |

Reduce motion (Appearance): every move becomes a 120 ms fade; no dwell expansion; previews off.

## 5. Recommendations ("Netflix-like", on the TV)

Origin's Taste already has the hard parts: Love / Like / Not for me marks, quiet signals (trailer finished or
quit, page opened repeatedly, film abandoned), a TMDB "recommended with" graph walked on a worker thread at most
once a day, a naive-Bayes "moment" model (`tastectx.c`), and outputs For you, Because you watched (two),
Hidden gems and New for you (`TgOut`). What is missing is Netflix's **page**: which rows, in what order, with
what in them, without repeats. That is a new module, `src/core/rowplan.c`.

### 5.1 Inputs, per profile

| Signal | Weight | Decay |
|---|---|---|
| Film finished (≥ 90% or credits reached) | +3.0 | half-life 45 days, floor 0.15 |
| Series episode finished | +0.6 each, title capped at +4 | same |
| Binge (3+ episodes in one sitting) | +1.0 | same |
| Abandoned (< 15% and < 10 min) | -1.5 | same |
| Love / Like / Not for me | +4 / +2 / -5 and hidden everywhere | none (explicit) |
| Added to My List | +1.5 | 90 days |
| Trailer watched to the end / quit in 5 s | +0.5 / -0.3 | 30 days |
| Detail opened 3+ times without playing | +0.3 | 14 days |
| Trakt history (imported, when linked) | +2.0 finished | as history |
| Trakt rating r (1-10) | (r - 5.5) x 0.8 | none |

Features per title (from the graph's TMDB facts, which already carry genres and keywords): genres, top 12
keywords, **top 5 cast and the director / creator** (new: 6 ints a node), decade, original language, film or
series, runtime bucket. Context from `tastectx.c`: hour, weekday, what came before, sitting length.

### 5.2 Scoring a title

Affinity of a feature f: `A(f) = Σ w(t)·[f ∈ t] / (Σ |w(t)|·[f ∈ t] + 3)`, in -1..1 (the +3 stops one title from
deciding a genre). For a candidate c:

`s(c) = 0.45·G(c) + 0.30·F(c) + 0.10·Q(c) + 0.10·N(c) + 0.05·X(c)`, then
`× (1 + 0.25·fit(moment, c))` and `× 0.85^(days shown on Home in the last 14 without being opened)`.

G is Taste's graph-walk score (normalised), F the weighted mean affinity of c's features (genres .30, keywords
.30, people .25, the rest .15), Q a Bayesian-averaged TMDB vote, N newness scaled by the profile's appetite for
new titles (`TgInput.appetite`), X Trakt-related and award bonuses (`assets/awards.json`). Origin's resting rule
(shown 5 days in 14 and never opened: sleeps 90 days) stays.

### 5.3 Candidate rows

| Row | Source | Max |
|---|---|---|
| Continue Watching | Library progress + next-up episodes | pinned first |
| Top 10 Films Today / Series Today | TMDB `trending/{movie,tv}/day`, fixed order, Not-for-me removed | 1 each |
| For you | `taste_row` for the current moment | 1 |
| Because you watched X | Graph neighbours of X, X = recent finished or Loved titles with the largest w | 3 |
| More with <person> / from <director> | Person affinity ≥ 3 titles | 1 |
| Genre and mood rows | Top affinity genres / Origin's moods (`TMD_*`) | 3 |
| New for you / New episodes | `tg_recent` filtered by taste; Upcoming | 1 each |
| Hidden gems | `TgOut.lst[2]` | 1 |
| Watch again | Finished + Loved, more than a year ago | 1 |
| Trakt watchlist / recommendations | `traktrows.c` | as today |
| Addon catalogs | The profile's installed catalogs | all |

### 5.4 Assembling the page (per profile)

1. Pinned rows first: Continue Watching, then any row the person placed by hand in Arrange rows (their order
   always wins; only rows they never moved are "smart" and float).
2. For every other candidate: relevance R = mean of its top 8 item scores (after removing items already placed
   higher), type prior P (Top 10 1.0, Because 0.95, For you 0.9, addon catalog 0.8, genre 0.75, hidden gems 0.6),
   engagement E = (opens + 1) / (impressions + 5) for this row type and profile, relative to the profile's mean,
   freshness F = share of items not shown in the last 3 sessions.
   `rowScore = R × P × (0.6 + 0.8·E) × (0.7 + 0.3·F)`.
3. Greedy: take the best row; remove its items from the **first 10 places** of every other row; multiply the
   remaining rows of the same type by 0.8; repeat until 18 rows or no row has 8 items left. Ranked rows (Top 10,
   Continue Watching) keep their items. Rows under 6 items are dropped.
4. Each placed row records its **reason** for the kicker ("Because you watched Arrival", "#2 in Films today").

Time of day changes P through the moment model: late weekday nights lift short-episode and "keep watching"
rows, Friday evenings lift film rows, a family profile's afternoons lift family rows.

### 5.5 Cold start

A new profile gets a new "Pick a few you love" grid (new `src/screens/tastepick.c`, styled like Origin's end-of-film
mark offer in `tasteoffer.c`): 30 popular posters across 10 genres; three or more picks become Love marks and seed
the graph. With Trakt linked, its history and ratings seed instead. Until there
are two finished titles, Home is Top 10 Films, Top 10 Series, Trending, popular genre rows and the addon catalogs,
ordered by the moment table's priors.

### 5.6 Refresh, stability, budget

- **Never reorder what is on screen.** A new plan is applied on the next Home entry, or when focus returns to the
  first row (Netflix behaves the same). Items inside a visible row can be appended, never shuffled.
- Plan (pure scoring over cached data): on Home entry if older than 30 min, after a title finishes, after a mark.
- Graph build: as today, at most daily, on a worker, never during playback. A finished title also triggers a
  small incremental fetch (its own recommendations, 1-2 TMDB requests) so its "Because you watched" row exists
  the same evening.
- Top 10: every 6 h. Addon catalogs: 15 min TTL (Nuvio's `HOME_CATALOG_REFRESH_TTL_MS`).
- Cache: `rowplan.<profile>.json` (rows, item ids, reasons, scores, time) and `rowstats.<profile>.json` (per row
  type: impressions, opens, plays). Home paints yesterday's plan instantly and swaps in the new one only per the
  stability rule. Images for the first two rows are prefetched at high priority (`img_prefetch_pri`).
- Budget: planner < 5 ms on a worker; graph facts file ≤ 4 MB; build working set ≤ 8 MB, freed after; per
  profile affinity ≈ 600 floats (2.4 KB) and a plan ≤ 30 KB; ≤ 150 TMDB requests a day; zero main-thread cost
  per frame. Logs carry counts, never titles (Origin's rule).

Artwork personalisation (Netflix's bandits) is deliberately last and small: where TMDB has several backdrops,
pick between a bright and a dark variant by an epsilon-greedy test on this profile's opens, using `palette.c`'s
swatches as the only feature. Cheap, but low value until everything above works.

## 6. Remote and C6 hardware

### 6.1 The remote we can count on

LG's recent Magic Remotes (the generation shipped with 2023-2025 OLEDs) have no hardware number pad or colour
keys; those live on an on-screen "123" pad, and some lack dedicated transport keys. Until the C6's remote is
checked, the design assumes **D-pad, OK, Back, wheel, pointer and mic only**, and treats colour, number,
transport, CH and Info keys as accelerators (they also arrive from older remotes, HDMI-CEC from a receiver, and
Bluetooth keyboards). Nothing is reachable *only* by an accelerator.

### 6.2 Global

| Input | Action |
|---|---|
| D-pad | Move focus; held = repeat with glide (no pops) |
| OK | Activate. On a card: Detail (or resume, per Origin's rule) |
| Hold OK (550 ms, Origin's running line) | Card menu: Play from start, Sources, My List, Mark watched, Rate, More like this |
| Back | One step back; on Home deep in rows: first to row 1 card 1, then the exit prompt |
| Pointer move | Focus follows (Origin `hit.c`); the pointer hides after 3 s still and the D-pad takes over |
| Pointer click / wheel click | OK; held = Hold OK |
| Wheel | Scroll the focused list one item or row per notch |
| Mic | Voice search from anywhere (3.7) |
| Red | Settings (Origin) |
| Green | Search; hold Green: voice search |
| Yellow | Home: Edit Home (Origin); on a card elsewhere: Mark watched |
| Blue | On a card: My List add / remove (in Origin's Detail it also marked episodes watched; Yellow keeps that) |
| Play / Pause | On a card or Detail: play the best source now (resume); in the player: toggle |
| Info | Player: the Info sheet; elsewhere: Stats for nerds (Origin) |

### 6.3 Per screen

| Screen | D-pad / OK / Back | Wheel / pointer | Accelerators |
|---|---|---|---|
| Profiles | Left / Right between faces; OK choose; Back leave the app (confirm) | Hover = focus | 1-5 pick a face; Green add profile |
| Home | Up from row 1: nav pill; Left at card 1: sidebar; OK: Detail | Wheel: rows; edge paddles: page a row | 0: Continue Watching; 1-9: row N; CH + / -: row up / down; FF / RW: 6 cards; Play: play best |
| Detail | Down: sections; OK on Play: best source | Wheel: sections | Play: Play; Blue: My List; Yellow: watched |
| Episodes | Up: seasons; OK: play; Hold OK: Sources for that episode | Wheel: episodes | 1-99: episode N (two digits within 1 s); CH + / -: season |
| Sources | Up / Down rows; Up from the top: filters; OK play; Hold OK: details; Right: send to phone | Wheel: rows | Red: DV only; Green: Atmos only; Yellow: sort; Blue: instant only; 1-9: play row N |
| Player | Any key shows the OSD; Left / Right on the bar: ±10 s (held: 2x, 4x, 8x, 16x scrub with previews); Down from the bar: controls; Back: stop to Detail (resume saved) | Wheel on the bar: ±10 s a notch; else shows the OSD | FF / RW: ±10 s, held scrub; 0-9: jump to 0-90%; CH + / -: next / previous episode; Blue: Sources; Info: Info sheet |
| Search | Keyboard grid; Right from it: results | Wheel: results | Digits type; mic: voice |
| Library | Up: categories; grid moves | Wheel: lines | 1-9: category N |
| Settings | Left: categories; OK: change / drill in | Wheel: rows | |

Code note: today `main.c` turns number keys into typed text only, `keys.h` has no digit or mic codes, and the
colour keys are global in `app.c`. The plan adds `K_0..K_9` and `K_MIC`, routes digits to the screen when no
text field has focus, and keeps colour-key defaults global with screen overrides.

### 6.4 The C6 itself

- **Video and sound path**: the app never changes picture or sound modes. Dolby Vision (IQ), Filmmaker Mode and
  frame-rate matching are the TV's; the app hands over untouched video and, with an eARC receiver and
  passthrough on, untouched TrueHD / DD+ Atmos (M1). The OSD strip reports what the pipeline reports.
- **Planes**: UI at 1920x1080 composited over the 4K video plane through alpha holes (cards, trailers, player).
  A 4K UI plane would make text sharper but quadruples fill; keep 1080p unless M3's investigation shows headroom.
  All motion is time-based, so 120 Hz menus need no design change if the compositor allows them.
- **GPU budget on Home**: one full-screen backdrop quad, eight scrim quads (about 1.2 screens of fill), about
  25 card quads, 30 text quads, under 40 draw calls, no render-to-texture per frame. Glass bakes once per sheet.
- **Memory**: a 224x336 poster is 0.3 MB decoded (Origin's 300x450: 0.54 MB), so the smaller cards free picture
  budget for three cached 1920x1080 backdrops (8.3 MB each) and faster hero swaps.
- **OLED care**: page black; the only static UI on Home (pill, clock) hides after 8 s; OSD hides after 4 s;
  paused OSD dims and drifts; screensaver after 5 min idle anywhere (Origin `saver.c`); no static white block
  bigger than a button stays more than a minute; large white fills only on the focused element.

## 7. Implementation plan

Each step builds, runs on the Mac preview and the TV, and can ship alone. Noir stays behind a layout choice
until step 3 passes the frame budget on the C6; Classic, Cinema and Unfold keep working throughout.

| # | Step | Files | Done when |
|---|---|---|---|
| 1 | Tokens and true black | new `src/ui/tokens.h`; `src/core/app.h` (`PAGE` to black); `src/core/app.c` (default accent "noir" = white); `src/ui/widgets.c` (card radius 24, ring 4px outside); `src/ui/glass.c` (`SHEET` neutral, no violet edge) | Every screen black-based, white focus |
| 2 | Multi-stop scrims and dither | `src/ui/gfx.c/.h` (`gfx_scrim_h/v` with stops, 1-LSB dither in the gradient shader) | Nuvio's stops draw without banding on the C6 |
| 3 | Home "Noir" layout | `src/screens/board.c` (`LY_NOIR`: hero box, kicker line, rows viewport at 518, 224x336 / 420x236 cards, left-anchored scroll); `src/screens/homeedit.h` + studio (Noir in Layout, the default); `tests/strip` (left-anchored math) | Home matches 3.2 at 60 fps |
| 4 | Dwell expand and previews | `board.c` (timings 1.2 / 3.0 / 12 s, 597x336 card, logo in card); `src/screens/btrailer.c`, `src/core/bgtrailer.c` (in-card then full-bleed, one stream); `src/core/video.h` / `src/platform/webos/video_webos.c` (window resize without reload) | Preview grows and graduates without a re-buffer |
| 5 | Nav pill and sidebar | `src/core/app.c` (`topnav_*` drawn as pill + left sheet, same `NAV_*` items); `src/screens/whos.c` (face in the pill) | Top bar gone in Noir; pill hides on scroll |
| 6 | Format facts and honest chips | `src/core/best.c/.h` (structured facts: res, range, DV profile, audio, channels, size, Mb/s, instant, service, seeds, exact / fallback / unknown, `reasons[3]`; DV + Atmos weights; profile 7 rule); `src/ui/widgets.c` (`chip_draw`); `tests/best`, `tests/dovi`, `tests/dts` | Facts and reasons covered by tests |
| 7 | Sources screen | `src/screens/streams.c` (full-screen two columns, Your setup, fixed columns, filters, folded "Needs download", accelerators); `src/screens/sheet.h` | 3.5 on screen; best pick explained |
| 8 | Detail | `src/screens/detail.c` (header, Play sub-label, round actions, chips); warm sources via `src/core/stremio.c` stream fetch + a 30 min cache | Play starts with no addon wait after a dwell |
| 9 | Player OSD | `src/screens/player.c` (signal strip, ends-at, Info sheet, paused dim); `src/ui/nerds.c` (shared key / value rows); `src/platform/webos/luna_webos.c` (sound output, eARC); `video_webos.c` (pipeline format events) | Strip shows only reported facts |
| 10 | Top 10 rows | `src/core/tmdb.c` (trending/day); `src/core/homeslots.c` (kind Top 10); `board.c` (`SH_TOP10`: numerals) | Two Top 10 rows on Home |
| 11 | Row planner | new `src/core/rowplan.c/.h`; `src/core/taste.c` (expose Because x3, person rows, reasons); `src/core/tastegraph.c` (cast / crew per node); `homeslots.c` (smart vs pinned rows); `board.c` (kickers from reasons); new `tests/rowplan` | Page assembled per 5.4, stable while shown |
| 12 | Remote accelerators | `src/core/keys.h` (`K_0..K_9`, `K_MIC`); `src/main.c` (digits to screens when no text field); `src/platform/webos/plat_webos.c` (mic and 123-pad codes); per-screen `key()` handlers | 6.3 works; nothing needs an accelerator |
| 13 | Voice search | `src/screens/search.c` (listening pill); `luna_webos.c` (voice route, after the spike in risk 3) | Mic fills the query |
| 14 | Profiles, Library, Settings, cold start | `src/screens/whos.c`, `src/ui/face.c`, `src/screens/lib.c`, `src/screens/settings.c` (Picture & sound, Home & for you pages); new `src/screens/tastepick.c` (5.5) | 3.1, 3.8, 3.9, 5.5 |
| 15 | Screen care | `src/core/app.c` (pill / clock auto-hide), `src/screens/saver.c`, `player.c` (paused dim and drift) | No static bright UI past its limit |

## 8. Ideas and where they come from

| Idea | Seen in | Here |
|---|---|---|
| Focus-driven hero that describes the focused card | Nuvio Modern, Netflix (TV), Google TV | Home 3.2 |
| Art on the right melting into black under the copy | Nuvio Modern, Apple TV app, Max | Scrims |
| One row in view plus the next row's title | Nuvio Modern | Rows viewport |
| Left-anchored row scroll | Netflix, Nuvio Modern | 4.2 |
| Tile grows and plays a muted preview after a pause | Netflix, Nuvio Classic, Disney+ | Dwell |
| Preview graduates to a full-screen backdrop | Apple TV app, Disney+, Nuvio full-screen backdrop | 12 s rule |
| Top 10 with big numerals | Netflix | Top 10 rows |
| "Because you watched X" | Netflix, Prime Video, YouTube | Row planner |
| Row order personal per profile, de-duplicated | Netflix | 5.4 |
| A reason line on recommendations | YouTube, Google TV, Netflix | Kicker |
| Mood and genre chips for "For you" | Google TV, Origin moods | For you row |
| Continue Watching with progress and next up | Netflix, Nuvio, Plex | Row kind |
| Collapsed nav that opens into a sidebar | Nuvio Modern, Netflix (left rail) | 3.2 |
| Profile gate with large avatars | Netflix, Disney+, Max | 3.1 |
| Love / Like / Not for me | Netflix (two thumbs), Origin Taste | Rate button |
| Format badges on the title page | Apple TV app, Disney+, Prime Video | Detail chips |
| What Play will start, under the button | (new; closest: Plex "Play version") | Detail sub-label |
| Coloured stream badges | Nuvio stream route | Chips |
| Best source with its reasons, "Your setup" | (new; Stremio's auto-play has no explanation) | Sources |
| Version / source picker with sizes and services | Stremio + debrid addons, Infuse versions, Plex | Sources |
| Instant (cached) filter | Debrid addons (Torrentio, Comet) | Blue key, chip |
| "Ends at" time | Infuse, Plex, Apple TV | OSD |
| Technical info panel | Infuse, Plex playback info | Info sheet |
| Signal chain with conversion states | (new) | OSD strip |
| Skip intro / recap, post-play countdown | Netflix, Prime Video, Max | OSD |
| Scrub thumbnails | Netflix, YouTube, Plex | OSD (Origin `seekprev`) |
| 0-9 jump to 0-90% | YouTube | Player accelerator |
| Left keyboard search with results beside | Netflix | Search |
| Voice search from anywhere | Google TV, Apple TV, Prime Video | Mic |
| Type on the phone | YouTube, Stremio, Origin | Search QR |
| Spoiler-safe episode stills | Plex (hide spoilers), Origin | Episodes |
| Moving screensaver from the art | Apple TV, Google TV ambient | Screen care |

## 9. What I would not take

- Hero auto-rotation (Nuvio rotates every 10 s after 20 s): the hero follows focus; a rotating hero under a
  resting remote is motion nobody asked for.
- Previews with sound on arrival (Netflix's most criticised default).
- A "% match" number: false precision; the reason line says more.
- Rows reshuffling while the person is looking at them.
- Liquid glass everywhere: Origin's glass stays on sheets and the nav pill, not on cards; Noir is flat and black.

## 10. The three biggest risks

1. **`board.c` is where everything meets.** Home, Discover and Library share one 2,924-line engine with three
   layouts, the Appearance studio, Arrange rows and the trailer-in-poster logic. Adding a fourth layout with a
   focus-driven hero, left-anchored scroll and dwell expansion touches its most entangled paths, and a
   regression there breaks the screen used most. Mitigation: `LY_NOIR` is a separate draw and layout path over
   the same `Row` data; behaviour flags (anchor mode, dwell) are per layout; `tests/strip` gains the
   left-anchored math; Classic stays the fallback until Noir holds 60 fps on the C6 with Stats for nerds on.
2. **One video decoder and one line, many wants.** In-card previews, the full-bleed trailer, warm sources, the
   seek-preview copy (`prevsrc.c`) and the film itself compete for the TV's single hardware decoder and the
   network, and debrid addons rate-limit. If pressing Play after a preview costs a second of black while the
   decoder is released (`bgt_release_now`), the instant feel is gone. Mitigation: one priority order (film >
   seek copy > preview > warm sources), the preview handed over or dropped before Play's first request, warm
   sources at most one title and cached 30 min, previews off whenever frames run late (`bgtrailer`'s shedding).
3. **The truth the design promises depends on platform facts not yet verified on webOS 26.** Honest chips and
   the signal strip need the eARC / passthrough state, the Dolby Vision profile actually rendered and the audio
   actually sent; voice search needs either the mic key or the recognised text; the accelerators need to know
   what the C6 remote sends. If the pipeline cannot report something, the UI must fall back to "as labelled by
   the file" (the *unknown* style) rather than guess. Mitigation: an M1 spike on the C6 that logs every luna
   answer and key code before steps 9, 12 and 13 are built; the design already works with D-pad, OK, Back,
   wheel and pointer alone.
