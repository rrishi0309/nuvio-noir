# Nuvio Noir: UI spec

Status: the spec the UI is built from. It replaces `proposal-gemini.md`, `proposal-opus.md` and the two reviews,
which stay as history. Nothing here is built yet. Every code fact was checked against `src/` on 2026-12-11
(commit `0595619`). Section 9 lists those facts, and section 10 lists where the earlier documents were wrong.

Target: LG OLED65C6PUA (2026, webOS 26), UI plane 1920x1080 over the 4K video plane. Sound: LG wireless speakers over
Dolby Atmos FlexConnect, so the TV decodes and Atmos means DD+ Atmos (E-AC-3 JOC). An eARC receiver is the second
setup. Default preference: Dolby Vision + Atmos.

All numbers are layout units on the 1920x1080 plane (`SB_W` x `SB_H`, `src/ui/gfx.h`). The wireframes use one
character = 16 px and one line = 40 px, so they are approximate. The coordinates in the text are exact. `#`/`=` mark
the focused element, `[x]` a filled chip or button, `(x)` an outline chip, and `.`/`:` backdrop art (`.` is where it
fades to black).

## 0. Decisions

Where the two reviews agreed, this spec adopts the shared position without comment. Where they conflicted, or where the
code says otherwise, this table records the decision and its reason.

| Topic | Decision | Why |
|---|---|---|
| Base | Hybrid: a fourth Home layout `LY_NOIR = 4` on Origin's engine; Classic, Cinema and Unfold stay | Origin already has the row engine, trailer-in-poster, glass bake, Taste and `best.c`; Noir changes layout constants and adds a few behaviours |
| Where Noir's Home code lives | `src/screens/board_noir.inc`, `#include`d once by `board.c` | It needs `board.c`'s statics. It can't be a `.c`: `tools/build.sh` compiles every `src/screens/*.c` on its own, so an included `.c` would be built twice |
| Hero | Nuvio Modern's box: 1382x640 at the top right, rows on true black | About 0.43 of a screen of backdrop fill against 1.0 for full-bleed; less lit area on the OLED |
| Hero line | A reason kicker ("BECAUSE YOU WATCHED ..."), never "% Match" | A percentile shown as a probability is false precision |
| Format chips on Home/Detail | Only when known (warm sources, section 4.6), faded in at the end of the line | Nothing knows a title's formats before its sources are fetched |
| Poster | 224x336 r24 on Home, Library, Search and "More like this" | 7 x 224 + 6 x 24 = 1712 fills the 104 px gutters exactly; one decoded size serves every screen |
| Focus | 4 px white ring outside the shape, lift 1.03, one glare, no dimming of neighbours | A 3.5 px ring straddles pixels; dimming neighbours flickers on fast moves |
| Surfaces and text | Neutral `#0B0B0D/#16161A/#222228`; body `#EBEBEB`; `#FFFFFF` only for focus | The art brings the colour; tinted surfaces shift the posters' tones; peak white marks focus |
| Hero swap | 300 ms after focus rests (Origin's Home uses 220 ms) | At 3-4 presses a second, 220 ms decodes a backdrop on most presses |
| Card preview | Lookup 0.6 s, grow to 16:9 at 1.2 s, load at 2.0 s, show once steady (Origin's 1.0 s guard), muted; it stays in the card | One hardware decoder. The C6's `video_plane_caps` is unmeasured, and moving the plane needs `btrailer.c`'s 0.32 s cover |
| Nav | Collapsed pill top-left that opens a glass drawer; the pill hides past row 1 and after 8 s idle; no clock on Home | No static bright chrome on the OLED |
| Detail actions | Play pill + labelled "Sources (N)" pill + round buttons, "Will play:" line under them | Debrid users open Sources often; the line shows what Play starts |
| Detail backdrop | The same 1382x640 box as Home | The picture doesn't move or re-bake between Home and Detail, and the text column stays on black |
| Episodes | One focused-episode banner (no buttons) above clean 448x252 cards | One synopsis, large. OK plays and Hold OK opens the menu, so focus never needs a third level |
| Sources rows | Fixed columns; DV violet, Atmos cyan, everything else in Nuvio's families; "Needs download (N)" folded at the end | The eye runs down a column; the default preference's two formats stand out |
| Warm sources | Fetched when Detail opens, never while browsing Home | Addon and debrid rate limits. Home chips show only for titles already warmed |
| Play the best stream automatically | On by default in Noir (only when the person never set it) | The ranking and the "Will play" line are the product; Sources stays one press away |
| Player format strip | Top-left under the title | The bottom holds the seek preview, bar, controls and Skip intro |
| Panels over video | Dark translucent (`C_PANEL_VID`), never baked glass | The UI plane can't read the video plane; glass would blur black |
| Pause | Origin's OSD on pause, the pause screen after 8 s without a key (2 px drift a minute), then Origin's screensaver (default 5 min) | Low-APL state quickly, Origin's saver unchanged |
| Search | Origin's left keyboard kept, results to its right, restyled | A re-skin of `search.c`; results never re-flow while typing |
| Settings | Flat `C_SURF1` workspace, no glass; Origin's categories and order kept | Settings > Audio belongs to Atmos v2 now; no bake on category switches |
| Sound system | v1's three choices stay: Auto / TV speakers or LG wireless speakers / eARC receiver | That is what `soundpath.c` has, and Auto already treats an unrecognised output as "the TV decodes" |
| HDR10+ | Ranked and labelled as HDR10 | The C6 has no HDR10+ (`docs/C6-CAPABILITIES.md`) |
| Rows | `rowplan.c`: Continue Watching then For you locked at the top (movable by the person), the rest by row score, duplicates removed from the first 10 places | Full-row dedupe starves rows; a fixed top gives a stable anchor |
| Cold start | An inline "Pick a few you love" row, no timer, dismissible | Less new code than a picker screen |
| "OLED Reference" row | Not built | A row named for Dolby Vision + Atmos must hold only confirmed titles |
| Remote | D-pad, OK, Hold OK, Back, wheel and pointer reach everything; the rest are shortcuts | The US C6's remote codes are unmeasured |

## 1. Principles and hard limits

1. **Frame budget.** The UI holds the cadence `pace.c` measures (48, 50 or 60 Hz; 60 is expected on the C6 and must be
   confirmed). A TV GPU runs out of fill rate and texture uploads before it runs out of draw calls, so:
   - No blur and no offscreen render in a normal frame. Glass is baked once when a sheet opens (`sglass_bake`), and its
     target is created when Home loads, not on the first open.
   - Gradients and scrims are baked: the hero's shading goes into the backdrop bake (`bg_bake`), not drawn as quads
     every frame.
   - The backdrop draws only inside the hero box. Apart from that box, Home blends at most about one screen of fill
     (cards, chips, text).
   - Text: `text_line()` returns NULL once a frame's raster budget is spent, so new strings arrive staggered
     (`M_STAGGER`) and the hero and episode banner are debounced. Chip words repeat and stay cached.
   - Images are decoded at the size drawn (posters 224x336, about 0.3 MB each).
   - Acceptance is measured on the C6 and never estimated: Stats for nerds, `SB_SLOWLOG` (every late frame logged) and
     `SB_STRESS` runs. Home and Sources must hold the cadence with a card preview playing.
   - Not planned (ROADMAP): a 4K UI plane or 120 Hz UI.
2. **One video decoder.** The film comes first; a card preview gives way. `bgt_release_now()` runs before the player
   loads anything (Origin's rule). Previews stop when frames run late (`bgtrailer`'s `shedding`). Seek previews decode
   keyframes in software on a low-priority worker (`seekprev.c`) and don't use the hardware decoder. Warm sources
   use only the network.
3. **OLED care.**
   - Page `#000000`.
   - `#FFFFFF` only on the focused element, which is the only large white area.
   - Static chrome hides: the pill after 8 s and past row 1; the OSD after 4 s.
   - The pause screen drifts 2 px a minute.
   - Origin's screensaver (`saver.c`, `ssDelay`, default 5 min) runs anywhere, including over a paused film.
4. **No glass over live video.** The video plane is under the UI plane, so `sglass_bake` can't see it. Over video the
   UI uses `C_PANEL_VID` panels and black scrims only.
5. **Reduce Motion** (new setting, Appearance / Home Studio).
   - Every move becomes a 120 ms fade.
   - Focus shows the ring only: no lift, no glare.
   - No dwell growth and no card previews.
   - The hero cuts instead of crossfading.
   - The pause drift stays, because it protects the panel.
6. **Honesty.** A chip or strip never claims more than the TV reported or the app decided (section 5).
7. **Mergeability.**
   - New UI goes in new files with thin hooks. Upstream Origin's engine fixes must still merge.
   - Hot files have one owner at a time. Atmos v2 owns `src/screens/player.c`, `src/core/hproxy.c`,
     `src/platform/webos/video_webos.c` and the Audio section of `src/screens/settings.c` now.
   - `board.c` has one owner at a time, so the Home slices run in series.
8. **Privacy.** No keys, tokens, account data, personal names or the TV's address in the repo or in logs. Logs carry
   counts, never titles (Origin's rule).

## 2. Design tokens (`src/ui/tokens.h`)

This is the header as it should land in slice A1. Colours use `gfx.h`'s `RGB`/`RGBA` (0xAARRGGBB). Durations are in
seconds before `ANIM_SPEED` (0.83): `tween_to` and `timer_start` multiply by it. The dwell and idle waits are
wall-clock and aren't scaled. The names were checked against `src/` for collisions: `CARD_*`, `HERO_*`, `ROWS_*`,
`R_*`, `W_*` and `Type` are already taken.

```c
/* Nuvio Noir's design tokens (docs/design/SPEC.md section 2). Layout units on the 1920x1080 plane. */
#ifndef SB_TOKENS_H
#define SB_TOKENS_H
#include "ui/gfx.h"
#include "core/anim.h"

/* ---- colour ---- */
#define C_PAGE       RGB(0, 0, 0)          /* every page: OLED pixels off */
#define C_SURF1      RGB(11, 11, 13)       /* sheets' base, the Settings workspace, the drawer under its glass */
#define C_SURF2      RGB(22, 22, 26)       /* chips, placeholders, keyboard keys, the Your setup card */
#define C_SURF3      RGB(34, 34, 40)       /* a focused list row (Sources, Settings) */
#define C_LINE       WHITE_A(31)           /* hairlines, outline chips (12%) */
#define C_TEXT1      RGB(235, 235, 235)    /* body and titles */
#define C_TEXT2      RGB(179, 179, 179)    /* meta lines */
#define C_TEXT3      RGB(128, 128, 128)    /* release names, hints (5.3:1 on black) */
#define C_FOCUS      RGB(255, 255, 255)    /* the ring and focused fills only */
#define C_ON_FOCUS   RGB(17, 17, 17)       /* text on a white fill */
#define C_PANEL_VID  RGBA(10, 10, 12, 224) /* panels over live video (88%): never glass */
/* the accent is white by default; Origin's 18 accents and the per-title accent stay as options in Appearance */

/* format chips: text, fill, outline (section 5 says which state draws which) */
typedef struct { uint32_t text, fill, line; } NxInk;
#define INK_NEUTRAL ((NxInk){ C_TEXT1, C_SURF2, WHITE_A(61) })                                          /* resolution, size, Mb/s */
#define INK_DV      ((NxInk){ RGB(196, 181, 253), RGBA(139, 92, 246, 46), RGBA(167, 139, 250, 128) })  /* Dolby Vision */
#define INK_HDR     ((NxInk){ RGB(250, 204, 21), RGBA(250, 204, 21, 33), RGBA(250, 204, 21, 102) })    /* HDR10, HLG */
#define INK_ATMOS   ((NxInk){ RGB(34, 211, 238), RGBA(6, 182, 212, 41), RGBA(34, 211, 238, 122) })      /* any Atmos */
#define INK_AUDIO   ((NxInk){ RGB(244, 114, 182), RGBA(236, 72, 153, 26), RGBA(236, 72, 153, 87) })     /* other sound */
#define INK_INSTANT ((NxInk){ RGB(74, 222, 128), RGBA(0, 183, 79, 36), RGBA(0, 183, 79, 107) })         /* cached, healthy swarm */
#define INK_LANG    ((NxInk){ RGB(94, 234, 212), RGBA(20, 184, 166, 26), RGBA(20, 184, 166, 87) })      /* languages */
#define INK_WARN    ((NxInk){ RGB(252, 165, 165), RGBA(239, 68, 68, 41), RGBA(248, 113, 113, 115) })    /* won't play here, only */
#define CHIP_DIM    0.70f /* fallback and unknown chips: text at 70% */

/* ---- type: InterVariable (bundled); nothing under 18 px, 20+ for anything read at a glance ---- */
typedef struct { int px; float lh; int weight; float track; } NxType;
#define T_DISPLAY ((NxType){ 72, 80, 700, 0 })     /* Detail title with no logo */
#define T_HERO    ((NxType){ 52, 64, 700, 0 })     /* hero title with no logo */
#define T_H1      ((NxType){ 40, 48, 700, 0 })     /* screen titles */
#define T_ROW     ((NxType){ 28, 34, 600, 0.2f })  /* row titles */
#define T_BODY_L  ((NxType){ 26, 38, 400, 0.3f })  /* Detail synopsis */
#define T_BODY    ((NxType){ 25, 36, 400, 0.5f })  /* hero description */
#define T_META    ((NxType){ 24, 30, 500, 0 })     /* meta lines, list primary text */
#define T_LABEL   ((NxType){ 22, 28, 600, 0 })     /* buttons, chips; the kicker in capitals at +1.2 */
#define T_CAPTION ((NxType){ 20, 26, 500, 0 })     /* sub-labels, secondary list text */
#define T_TAG     ((NxType){ 18, 22, 600, 0.4f })  /* tags inside cards ("S2 E4") only */
/* numbers that change in place (times, sizes, Mb/s) use tabular figures: text.c gains tnum (slice A2) */

/* ---- spacing (4 px grid) and geometry ---- */
#define SP_4 4.0f
#define SP_8 8.0f
#define SP_12 12.0f
#define SP_16 16.0f
#define SP_24 24.0f
#define SP_32 32.0f
#define SP_48 48.0f
#define SP_64 64.0f
#define NX_GUTTER    104.0f   /* left and right on every page (Nuvio Modern's content start) */
#define NX_SAFE_TOP  32.0f
#define NX_SAFE_BOT  40.0f
#define NX_POSTER_W  224.0f   /* everywhere a poster appears */
#define NX_POSTER_H  336.0f
#define NX_WIDE_W    420.0f   /* Continue Watching, landscape catalogs */
#define NX_WIDE_H    236.0f
#define NX_DWELL_W   597.0f   /* a poster grown to 16:9 at its own height */
#define NX_STILL_W   448.0f   /* episode stills */
#define NX_STILL_H   252.0f
#define NX_GAP       24.0f    /* between cards, across and down */
#define NX_ROW_GAP   48.0f    /* a row's cards to the next row's title */
#define NX_HERO_X    538.0f   /* the hero box: 1382x640 at the top right */
#define NX_HERO_W    1382.0f
#define NX_HERO_H    640.0f
#define NX_ROWS_Y    518.0f   /* the focused row's title */

/* ---- radii ---- */
#define RAD_CARD  24.0f   /* posters, 16:9 cards */
#define RAD_STILL 20.0f   /* episode stills, list rows */
#define RAD_CHIP  12.0f
#define RAD_SHEET 32.0f   /* drawer, sheets, Settings workspace */
/* pills and buttons: height / 2; faces: circles */

/* ---- focus ---- */
#define NX_RING_W   4.0f   /* outside the shape, radius + 4 (gfx_ring_out) */
#define NX_LIFT     0.03f  /* lift_begin_z zoom (Origin's default is 0.06) */
#define NX_GLARE_A  26     /* one glare sweep at 10% */

/* ---- motion (seconds before ANIM_SPEED; curves from anim.h) ---- */
#define M_FOCUS      0.14f  /* EASE_SNAP: ring and lift landing */
#define M_GLIDE      0.28f  /* EASE_ROW: row scroll, ring glide (= GLIDE_DUR) */
#define M_GLIDE_HELD 0.13f  /* EASE_OUT: each step while a key is held */
#define M_EXPAND     0.22f  /* EASE_EMPH: poster to 16:9, neighbours making room */
#define M_TEXT       0.24f  /* EASE_CSS_EASEOUT: hero copy out and in */
#define M_SHEET_IN   0.32f  /* EASE_STD */
#define M_SHEET_OUT  0.22f  /* EASE_STD */
#define M_PAGE       0.36f  /* EASE_EMPH: shared-element page change (sx_begin) */
#define M_PLAY       0.22f  /* EASE_OUT: into and out of the player (sx_begin_quick) */
#define M_STAGGER    0.024f /* a list row rising in after the one before, 6 rows at most */
#define M_FADE_RM    0.12f  /* Reduce Motion: every move becomes this fade */
/* the backdrop crossfade stays Origin's (app.c: 0.3 s) */

/* ---- waits (wall clock, not scaled) ---- */
#define DWELL_HERO      0.30  /* focus rests: the hero follows (none while a key is held) */
#define DWELL_LOOKUP    0.60  /* the card's trailer looked up (no decoder) */
#define DWELL_EXPAND    1.20  /* a poster grows to 16:9 */
#define DWELL_LOAD      2.00  /* its trailer loads; shown once steady (btrailer's 1.0 s) */
#define DWELL_SOUND     4.00  /* "Preview sound: after a moment" fades in this long after it shows */
#define DWELL_BANNER    0.30  /* the episode banner follows focus */
#define IDLE_PILL       8.0   /* the nav pill hides */
#define IDLE_OSD        4.0   /* the player's OSD hides */
#define IDLE_PAUSE      8.0   /* paused, no key: the pause screen */
#define PAUSE_DRIFT_S   60.0  /* the pause screen moves 2 px this often */

int ui_reduce_motion(void); /* src/ui/motion.c: the "reduceMotion" setting */
#endif
```

## 3. Screens, in build order

Build order: Home, Detail (with Episodes), Sources, Search, Library, Profiles, then Settings and the Player overlay.
The last two wait for Atmos v2 to release their hot files. Discover keeps Origin's layout with the new tokens, and a
Noir version of it is out of scope.

### 3.1 Home (Noir layout)

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
  40 |  ( o Home > )                    ......................................::: hero art 1382x640 ::::::::::::::::::::::::::|
  80 |                                  ......................................::: x 538-1920, y 0-640 ::::::::::::::::::::::::|
 120 |      +--------------------------------+................................::::::::::::::::::::::::::::::::::::::::::::::::|
 160 |      | title logo, max 544x160        |................................::: '.' = feather to #000 ::::::::::::::::::::::|
 200 |      | bottom-left aligned            |................................::::::::::::::::::::::::::::::::::::::::::::::::|
 240 |      +--------------------------------+................................::::::::::::::::::::::::::::::::::::::::::::::::|
 280 |      BECAUSE YOU WATCHED <TITLE> ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 320 |      IMDb 7.9 . 2016 . 1h 56m . Sci-Fi  [4K][DV][ATMOS]................::::::::::::::::::::::::::::::::::::::::::::::::|
 360 |      Description, 25/36, 3 lines max, 806 wide ........................::::::::::::::::::::::::::::::::::::::::::::::::|
 400 |      ..................................................................::::::::::::::::::::::::::::::::::::::::::::::::|
 440 |      ......                      ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 480 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 520 |      Continue Watching           ......................................................................................|
 560 |      +=========================+ +------------------------+..+------------------------+..+------------------------+....|
 600 |      # 16:9  420x236  r24      # |                        |..|                        |..|                        |....|
 640 |      # <Title>                 # |                        |  |                        |  |                        |    |
 680 |      # S2 E4 . 23m left        # |                        |  |                        |  |                        |    |
 720 |      # =======-------          # |                        |  |                        |  |                        |    |
 760 |      +=========================+ +------------------------+  +------------------------+  +------------------------+    |
 800 |                                                                                                                        |
 840 |      Because you watched <Title>                                                                                       |
 880 |      +------------+  +------------+  +------------+ +------------+ +------------+  +------------+  +------------+ +----|
 920 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
 960 |      |  224x336   |  |            |  |            | |            | |            |  |            |  |            | |    |
1000 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
1040 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
     +------------------------------------------------------------------------------------------------------------------------+
```

**Hero box** (x 538-1920, y 0-640), drawn by the backdrop system rather than by `board.c`:
- A third shading mode for `bg_set_mode` places the picture, cover-cropped, inside the box. The bake also takes:
  - Nuvio's stops: a left feather over the box's first 45% (x 538-1160) at alpha 1 / .86 / .56 / .16 / 0 for
    0/22/46/76/100%, and a bottom feather over its last 18% (y 525-640) at 0 / .25 / .67 / 1 for 0/45/78/100%.
  - The existing 128x128 grain (`glass.c`), added inside `bg_bake` so the dark steps don't band.
- The bake runs once per picture, and a frame draws one quad of the box. Outside the box the page is the cleared
  black.

**Nav pill** at (28, 32), 64 high, r32: the profile's face (48), the page's name and a chevron.
- It shows on row 1 and hides (fade `M_SHEET_OUT`) past row 1 and after `IDLE_PILL` without a key. Any key brings
  it back on row 1.
- OK on it, or Left on a row's first card, opens the **drawer**: 416x1016 at (28, 32), r32, baked glass with a
  neutral tint. Its items are Origin's `NAV_*` set: the face (switch profile), Search, Home, Discover, Library,
  Settings.
  - Items are 88 high and r44: a 36 icon and `T_META` 600.
  - The focused item is white-filled with `C_ON_FOCUS` text. The current page gets a 1 px `C_LINE` ring.
  - The rows dim to 50% behind the drawer. Right or Back closes it.
- No clock on Home.

**Hero copy** at x 104, max 806 wide, bottom-anchored at y 480. It always describes the focused card:
- The logo box, max 544x160, bottom-left aligned with its foot at y 264. Without a logo, the title in `T_HERO`.
- The **kicker** at y 288 (`T_LABEL`, capitals): the reason (section 4.5).
- The meta line at y 326 (`T_META`, `C_TEXT2`): IMDb, year, runtime or seasons, genres, certification. Format chips
  are appended only when warm sources know them, and fade in without moving the line.
- The description at y 372 (`T_BODY`, 86% white), 3 lines.

**Rows:**
- The focused row's title sits at y 518 and its cards start at y 564.
- Rows above it slide up and fade over the 40 px above y 518.
- Under a poster row, the next row's title shows at y 948. Under a 16:9 row, the next row's title is at y 848 and
  its cards peek from y 894.
- Horizontal scroll is **left-anchored**: once a row has moved, the focused card stays at x 104, so the copy, the row
  title and the focused card share one edge and a growing card always grows right.

| Row kind | Card | Notes |
|---|---|---|
| Continue Watching | 420x236 r24 | Still or backdrop. Title and "S2 E4 · 23m left" in a gradient inside the card, a 4 px progress bar inset 12. Never grows, never previews (its trailer adds nothing and could spoil) |
| Top 10 Films / Series Today | numeral + poster, 352 a step | A 300-tall numeral, black with a 3 px `C_TEXT3` outline, under the poster's left 40 px. Each numeral is baked once into a small `GfxTarget` (one quad per card per frame). Titles also in Continue Watching get a small "Resume" tag. Never deduplicated |
| Poster rows | 224x336 r24 | For you, Because you watched, Hidden gems, New for you, Trakt, addon catalogs |
| Landscape catalogs | 420x236 | Addons with `posterShape: landscape` (Origin's `lcat`) |
| Live TV | Origin's 178 round badges | Unchanged |

**Dwell on a poster:**
1. 0 s: the ring and lift land.
2. `DWELL_HERO`: the hero swaps (Origin's gather still waits up to 0.45 s so the copy changes once).
3. `DWELL_LOOKUP`: the trailer is looked up.
4. `DWELL_EXPAND`: the poster grows to 597x336 (`M_EXPAND`), showing the backdrop, the logo (max 360x110, inset 24)
   and one line of facts. The cards to its right slide 373 px.
5. `DWELL_LOAD`: the trailer loads with the plane placed once at the card's final rect (Origin's `place()`). The card
   uncovers it through `gfx_hole` r24 once it has been steady for 1.0 s.
6. Any key collapses the card in `M_EXPAND` and stops the trailer.

The preview is muted. The setting **Preview sound** is Off (default) or After a moment (`DWELL_SOUND`). Reduce Motion
turns dwell growth and previews off. While Noir is the layout, the in-card trailer timing replaces Origin's
5-second, sound-on background trailer.

**Remote:**
- Up from row 1 goes to the pill. Left on a first card opens the drawer.
- OK opens Detail (Continue Watching keeps Origin's resume rule). Hold OK (550 ms) opens Origin's card menu.
- Back from deep in the rows goes first to row 1, card 1, then to Origin's exit prompt.
- A held arrow steps with `M_GLIDE_HELD`, with no pops and no hero swaps until key-up.
- The pointer focuses on hover, and the wheel moves one row a notch (Origin's `app.c` pointer rules).

### 3.2 Detail and Episodes

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
  40 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
  80 |      +--------------------------------------+..........................::: same hero box as Home ::::::::::::::::::::::|
 120 |      | title logo, max 640x200              |..........................::::::::::::::::::::::::::::::::::::::::::::::::|
 160 |      |                                      |..........................::::::::::::::::::::::::::::::::::::::::::::::::|
 200 |      |                                      |..........................::::::::::::::::::::::::::::::::::::::::::::::::|
 240 |      |                                      |..........................::::::::::::::::::::::::::::::::::::::::::::::::|
 280 |      +--------------------------------------+..........................::::::::::::::::::::::::::::::::::::::::::::::::|
 320 |      TOP 10 . #4 IN SERIES TODAY ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 360 |      2024 . 3 Seasons . Drama . TV-MA     IMDb 8.4  Trakt 86%..........::::::::::::::::::::::::::::::::::::::::::::::::|
 400 |      [4K] [DV 8.1] [DD+ Atmos 5.1] [Instant]   or: Checking sources....::::::::::::::::::::::::::::::::::::::::::::::::|
 440 |      Synopsis, 26/38, 3 lines, 840 wide ...............................::::::::::::::::::::::::::::::::::::::::::::::::|
 480 |      ..................................................................::::::::::::::::::::::::::::::::::::::::::::::::|
 520 |      ........                    ......................................................................................|
 560 |                                  ......................................................................................|
 600 |      Starring A, B . Created by C......................................................................................|
 640 |      [#  > Resume S2 E4#]  [ = Sources (42) ]  [ >]  [ + ] [ *  ] [ ~ ]                                                |
 680 |                                                                                                                        |
 720 |                                                                                                                        |
 760 |      Will play: 4K . DV 8.1 . DD+ Atmos 5.1 . 18.4 GB . RD instant                                                     |
 800 |      Episodes . More like this . Cast & crew . Collection . Reviews . Details                                          |
 840 |      +--------------------------+  +--------------------------+  +--------------------------+ +------------------------|
 880 |      |                          |  |                          |  |                          | |                        |
 920 |      |                          |  |                          |  |                          | |                        |
 960 |      |                          |  |                          |  |                          | |                        |
1000 |      |                          |  |                          |  |                          | |                        |
1040 |      |                          |  |                          |  |                          | |                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

- The backdrop is the one Home showed, in the same box, so nothing re-bakes. The logo flies from the hero box to the
  Detail box (`sx_image`).
- The header sits at x 104, 840 wide:
  - Logo max 640x200 with its foot at y 300, or the title in `T_DISPLAY`.
  - Kicker at y 324.
  - Meta at y 362, with IMDb / Trakt / RT scores from `reviews.c`. `rating.c` is the age certificate, which goes in the
    meta line.
  - **Availability chips** at y 406, from warm sources. While they're fetched, the line reads "Checking sources..."
    with placeholder chips.
  - Synopsis at y 450 (`T_BODY_L`, 3 lines). Credits at y 584 (`T_CAPTION`, `C_TEXT3`).
- Actions at y 640, 80 high:
  - **Play** pill: at least 320 wide, white-filled, with a 4 px resume bar in its foot. It reads "Resume S2 E4", "Play"
    or "Play S1 E1".
  - **Sources (N)** pill, labelled, with the count once known.
  - Round 80 buttons: Trailer (`>`), My List (`+`), Rate (`*`: Love / Like / Not for me, Origin's cycle) and More like
    this (`~`). A round button's name shows under it only while focused.
- **Will play:** at y 744 (`T_CAPTION`): the warm pick's facts, using the honest chip words from section 5.
  Hidden until known.
- **Play** starts the best source when "Play the best stream automatically" is on (Noir's default). Hold OK on Play
  opens Sources (Origin's `detail.c` behaviour). With the setting off, Play opens Sources.
- Down slides the actions up into Episodes (series), More like this, Cast & crew, Collection, Reviews and Details
  (languages, release, the chosen file's full name).

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |      [logo 360x100]  <Series> . 3 Seasons . Up next S2 E5                                                              |
  80 |                                                                                                                        |
 120 |                                                                                                                        |
 160 |      ( Season 1 )  [# Season 2 #]  ( Season 3 )  ( Specials )                                                          |
 200 |                                                                                                                        |
 240 |      +-----------------------+  S2 . E5  <Episode title>                       26 w600                                 |
 280 |      | still 392x220         |  54m . aired 14 Feb 2025 . Will play: 4K DV . DD+ Atmos                                 |
 320 |      |                       |  Synopsis, 22/32, 3 lines, debounced 300 ms like the hero                               |
 360 |      |                       |  ......................................                                                 |
 400 |      |                       |  ........                                                                               |
 440 |      +-----------------------+                                                                                         |
 480 |                                                                                                                        |
 520 |      +==========================+  +--------------------------+  +--------------------------+ +------------------------|
 560 |      #  448x252 r20             #  |                          |  |                          | |                        |
 600 |      #                          #  |                          |  |                          | |                        |
 640 |      #                          #  |                          |  |                          | |                        |
 680 |      #  =====---  31m left      #  |       watched (v)        |  |      blurred: unwatched  | |                        |
 720 |      +==========================+  +--------------------------+  +--------------------------+ +------------------------|
 760 |                                                                                                                        |
 800 |      5 . <Episode title>      6 . <Episode title>      7 . <Episode title>                                             |
 840 |      54m . 14 Feb             49m . 21 Feb             50m . 28 Feb                                                    |
 880 |      More like this                                                                                                    |
 920 |      +------------+  +------------+  +------------+ +------------+ +------------+  +------------+  +------------+ +----|
 960 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
1000 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
1040 |      |            |  |            |  |            | |            | |            |  |            |  |            | |    |
     +------------------------------------------------------------------------------------------------------------------------+
```

- The header collapses to the logo (max 360x100) at (104, 36) and one line: series, seasons, up next.
- Season pills at y 160: 64 high, r32, `T_LABEL`. The selected season is white-filled and the focused one ringed. A
  long list scrolls as a strip (`strip.h`).
- **Focused-episode banner**, y 248-468: the still (392x220, r20), then "S2 · E5 <title>" (`T_META` 600), runtime ·
  air date · Will play (`T_CAPTION`) and a 3-line synopsis. It follows focus after `DWELL_BANNER` and has no buttons.
- Cards from y 516: stills 448x252 r20, with number + title, runtime and date under them.
  - Progress bar 4 px, inset 12. Watched: a check, top right.
  - Unwatched stills and the banner's text blur when spoiler protection is on (Origin's `spoil.c`, the blurred
    variant made once at decode).
- Focus lands on the next episode to watch. OK plays it with the best source. Hold OK opens its menu: Sources, Play
  from start, Mark watched.

### 3.3 Sources

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |                                                                                                                        |
  80 |      +----------------------------+        Sources         38 found . 2 add-ons still looking                          |
 120 |      | logo 480x140               |        [#All 38#] (4K 24) (DV 11) (Atmos 9) (Instant 30) (<=25 GB) (Addon A) >     |
 160 |      +----------------------------+                                                                                    |
 200 |                                           += BEST FOR THIS TV ===================================================+     |
 240 |      S2 E4 . <Episode title>              #[4K]   [DV 5]           [DD+ Atmos 5.1]         18.4 GB 24 Mb/s [RD+] #     |
 280 |      +- YOUR SETUP ---------------------+ #Why: Dolby Vision + Atmos here . plays direct . instant . fits line   #     |
 320 |      | Picture  DV . HDR10 . 4K         | +======================================================================+     |
 360 |      | Sound    TV decodes              |                                                                              |
 400 |      |          DD+ Atmos plays         |  [4K]   (DV 7 > 8.1)     (DD+ Atmos ?)           71.0 GB 76 Mb/s [AD+]       |
 440 |      | Line     312 Mb/s, measured      |  Release.Name.2160p.BluRay.REMUX.DV.DDP.Atmos-GRP            Addon A         |
 480 |      | Change: Settings > Audio         |                                                                              |
 520 |      +----------------------------------+  [4K]   (HDR10+ > HDR10) [DD+ Atmos 5.1]         22.9 GB 30 Mb/s [TB+]       |
 560 |                                            Release.Name.2160p.WEB-DL.HDR10P.DDP5.1.Atmos-GRP           Addon B         |
 600 |      * Addon A      22                                                                                                 |
 640 |      * Addon B      14                     [4K]   [HDR10]          (DTS-HD MA > DD 5.1)    54.1 GB 58 Mb/s [RD+]       |
 680 |      o Addon C   looking                   Release.Name.2160p.BluRay.REMUX.HDR.DTS-HD.MA.7.1-GRP       Addon A         |
 720 |      x Addon D   no answer                                                                                             |
 760 |                                            [4K]   [DV 8.1]         (TrueHD Atmos > DD 5.1) 58.2 GB 62 Mb/s [RD+]       |
 800 |                                            Release.Name.2160p.BluRay.REMUX.DV.TrueHD.Atmos.7.1-GRP     Addon A         |
 840 |                                                                                                                        |
 880 |                                            [1080] [SDR]            [DD+ 5.1]                6.2 GB  8 Mb/s [412]       |
 920 |                                            Release.Name.1080p.WEB-DL.DDP5.1.H.264-GRP                  Addon C         |
 960 |                                                                                                                        |
1000 |                                            Needs download (12)  >                                                      |
1040 |                                                                                                                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

The screen is full-screen on opaque black, with the backdrop at 12% behind the left column only. It opens from
Detail's Sources pill, Hold OK on Play or an episode, and the player. `streams.c` keeps its data (addon groups, the 600 s
reuse, `R_RESUME`, `R_BEST`, the details panel); Noir replaces its 960 px side sheet with this layout.

**Left column**, x 104-664:
- Logo 480x140 and the episode line at y 228.
- The **Your setup** card at y 290 (560x260, r24, `C_SURF2`). It says why the list is ordered as it is:
  - Picture, from `best_caps`: DV, HDR10, max resolution.
  - Sound, in the path's words from section 5: "TV decodes · DD+ Atmos plays" or "eARC receiver · TrueHD Atmos
    passes".
  - Line: the `best_net_mbps` measurement, or "not measured" with a Measure button (`best_speed_run`).
  - "Change: Settings > Audio".
- Addon status from y 600: one line per addon. `*` answered with a count, `o` still looking, `x` no answer.

**Right column**, x 704-1824:
- `T_H1` "Sources" and "38 found · 2 add-ons still looking".
- Filter chips at y 136 with counts: All · 4K · DV · Atmos · Instant · ≤ 25 GB · one per addon. The selected chip is
  white-filled.
- **Best for this TV** card at y 208 (1120x160, r24): the facts in the row columns, then a **why line** (`T_CAPTION`,
  `C_TEXT2`) built from the pick's top reasons (section 5.4). Focus lands here and OK plays.
- **Rows** 1120x96, r20, 12 apart, transparent until focused (`C_SURF3` and the ring).
  - Line one is in **fixed columns**: resolution (88), range (240), audio (300), size (112, right), Mb/s (112, right),
    service chip (`[RD+]` instant, `[412]` seeds).
  - Line two: the release name (`T_CAPTION`, `C_TEXT3`, ellipsised) and the addon, right-aligned.
  - Rows rise in with `M_STAGGER`.
- A "Resume last stream" row comes first when resuming (Origin's `R_RESUME`).
- Debrid files not cached yet and swarms under 8 seeds go under a folded **Needs download (N)** at the end, never
  mixed in. `best.c` already leaves them out of the pick. Cams are dropped, as Origin does today.
- Hold OK on a row opens Origin's details panel (`info_open`).
- Shortcuts (section 6): Yellow cycles sort (best / size / resolution), Blue toggles Instant only. Their hints show
  only after this remote has sent that key once.

### 3.4 Search

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |      [#  arri|                          #]    Top results                                                              |
  80 |                                               +------------+ +------------+  +------------+  +------------+            |
 120 |        a   b   c   d   e   f                  |            | |            |  |            |  |            |            |
 160 |                                               |  224x336   | |            |  |            |  |            |            |
 200 |        g   h   i   j   k   l                  |            | |            |  |            |  |            |            |
 240 |                                               |            | |            |  |            |  |            |            |
 280 |        m   n   o   p   q   r                  |            | |            |  |            |  |            |            |
 320 |                                               |            | |            |  |            |  |            |            |
 360 |        s   t   u   v   w   x                  |            | |            |  |            |  |            |            |
 400 |                                               +------------+ +------------+  +------------+  +------------+            |
 440 |        y   z   1   2   3   4                  +------------+ +------------+  +------------+  +------------+            |
 480 |                                               |            | |            |  |            |  |            |            |
 520 |        5   6   7   8   9   0                  |            | |            |  |            |  |            |            |
 560 |                                               |            | |            |  |            |  |            |            |
 600 |        [space] [delete] [clear]               |            | |            |  |            |  |            |            |
 640 |                                               |            | |            |  |            |  |            |            |
 680 |      arrival                                  |            | |            |  |            |  |            |            |
 720 |      arrival 2016                             |            | |            |  |            |  |            |            |
 760 |      <person name>                            +------------+ +------------+  +------------+  +------------+            |
 800 |                                                                                                                        |
 840 |                                               People                                                                   |
 880 |                                               +------+ +------+  +------+  +------+ +------+ +------+  +------+        |
 920 |                                               |      | |      |  |      |  |      | |      | |      |  |      |        |
 960 |                                               +------+ +------+  +------+  +------+ +------+ +------+  +------+        |
1000 |      Type on your phone: [QR]                                                                                          |
1040 |                                                                                                                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

- Left column, x 104-692:
  - Query field 588x72 at y 40.
  - Origin's 6-column keyboard (36 keys) from y 136, keys 88x64 r16, 12 apart, then space / delete / clear.
  - Suggestions under it.
  - "Type on your phone" with its QR (Origin's `httpd.c` page).
- Right column, x 752-1824: "Top results" in 4 x 2 posters (224x336), then People (128 circles, TMDB person search),
  then one row per catalog that searches. With an empty query: recent searches as chips and a Trending row.
- Right from the keyboard's last column moves into the results; Left from the first result column moves back. The
  grid never re-flows while typing.
- Voice isn't in v1. The mic key's code is unknown (`keys.h` has none), so it waits for section 6's log.

### 3.5 Library

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
  40 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
  80 |      +------------------------+  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 120 |      | logo 400x120           |  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 160 |      +------------------------+  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 200 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 240 |      2016 . 1h 56m . Sci-Fi . IMDb 7.9 . watched twice.................::::::::::::::::::::::::::::::::::::::::::::::::|
 280 |      Two lines about the focused title ................................::::::::::::::::::::::::::::::::::::::::::::::::|
 320 |      ........                    ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 360 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 400 |      [#All 148#] (Movies) (Series) (Collections) (In progress) (Watched) (Not watched) (Sort >)::::::::::::::::::::::::|
 440 |                                  ......................................::::::::::::::::::::::::::::::::::::::::::::::::|
 480 |      +------------+  +------------+..+============+.+------------+.+------------+::+------------+::+------------+::::::|
 520 |      |            |  |            |..#            #.|            |.|            |..|            |..|            |......|
 560 |      |  224x336   |  |            |..#            #.|            |.|            |..|            |..|            |......|
 600 |      |            |  |            |..#            #.|            |.|            |..|            |..|            |......|
 640 |      |            |  |            |  #            # |            | |            |  |            |  |            |      |
 680 |      |            |  |            |  #            # |            | |            |  |            |  |            |      |
 720 |      |            |  |            |  #            # |            | |            |  |            |  |            |      |
 760 |      +------------+  +------------+  +============+ +------------+ +------------+  +------------+  +------------+      |
 800 |                                                                                                                        |
 840 |      +------------+  +------------+  +------------+ +------------+ +------------+  +------------+  +------------+      |
 880 |      |            |  |            |  |            | |            | |            |  |            |  |            |      |
 920 |      |            |  |            |  |            | |            | |            |  |            |  |            |      |
 960 |      |            |  |            |  |            | |            | |            |  |            |  |            |      |
1000 |      |            |  |            |  |            | |            | |            |  |            |  |            |      |
1040 |      |            |  |            |  |            | |            | |            |  |            |  |            |      |
     +------------------------------------------------------------------------------------------------------------------------+
```

- Origin's Library concept (`lib.c`: the focused title on top, the categories, a grid), restyled:
  - The backdrop sits in the hero box.
  - Logo 400x120 at (104, 72), meta at y 240, two lines from y 285.
- Category chips at y 384, 56 high, are Origin's categories: All, Movies, Series, Collections, In progress, Watched,
  Not watched, then Sort. A focused chip shows its count.
- The grid from y 472: 7 columns of 224x336 (Origin's is 5 of 300x450), 24 apart. Titles under posters are off,
  because the top shows the focused one.

### 3.6 Profiles

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |                                                                                                                        |
  80 |                                                                                                                        |
 120 |                                                                                                                        |
 160 |                                                                                                                        |
 200 |                                                                                                                        |
 240 |                                                                                                                        |
 280 |                                                                                                                        |
 320 |                                                  Who's watching?                                                       |
 360 |                                                                                                                        |
 400 |                 +=============+                                                                                        |
 440 |                 # 242 lit     #   +------------+    +------------+    +------------+    +-----------+                  |
 480 |                 #             #   | 220        |    | 220        |    | 220        |    | 220       |                  |
 520 |                 #             #   |            |    |            |    |            |    |           |                  |
 560 |                 #             #   |            |    |            |    |            |    |           |                  |
 600 |                 #             #   +------------+    +------------+    +------------+    +-----------+                  |
 640 |                 +=============+                                                                                        |
 680 |                    Sam           Alex          Kids          Guest         + Add                                       |
 720 |                                                                                                                        |
 760 |                                                                                                                        |
 800 |                                                                                                                        |
 840 |                                                   ( Manage profiles )                                                  |
 880 |                                                                                                                        |
 920 |                                                                                                                        |
 960 |                                                                                                                        |
1000 |                                                                                                                        |
1040 |                                                                                                                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

- Shown at launch when the TV has more than one profile, and from the pill's face.
- "Who's watching?" in `T_H1`, centred at y 320.
- Faces are Origin's 220 (`whos.c` `FD`, 64 apart, centre line y 540). The focused face grows to 242 (`M_FOCUS`) with
  the 4 px ring. Names are in `T_META`: `C_TEXT2`, focused `C_TEXT1`.
- Kids and locked profiles keep Origin's badge and PIN pad.
- The background is black with Origin's orbs (`orbs.c`) at 6%, drifting.
- Choosing a profile loads its Taste, row plan and accent before Home fades in, so Home never repaints.

### 3.7 Settings (after Atmos v2 releases `settings.c`)

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |                                                                                                                        |
  80 |      Settings                                                                                                          |
 120 |                                                                                                                        |
 160 |      GENERAL                        +---------------------------------------------------------------------------+      |
 200 |      [# Playback          #]        |  PLAYBACK                                                                 |      |
 240 |        Home Studio                  |                                                                           |      |
 280 |        Player Studio                |  [#Play the best stream automatically          On                      #] |      |
 320 |        Audio and subtitles          |                                                                           |      |
 360 |        Appearance                   |                                                                           |      |
 400 |      ACCOUNT AND SYSTEM             |    Seek step                                   10 s                       |      |
 440 |        Language                     |                                                                           |      |
 480 |        Profiles                     |                                                                           |      |
 520 |        Addons                       |    Auto-play next episode                      On                         |      |
 560 |        Trakt                        |                                                                           |      |
 600 |        Keys                         |                                                                           |      |
 640 |        About                        |    Skip intro and recap                        Auto                       |      |
 680 |        Log out                      |                                                                           |      |
 720 |                                     |                                                                           |      |
 760 |                                     |    Chapters                                    On                         |      |
 800 |                                     |                                                                           |      |
 840 |                                     |                                                                           |      |
 880 |                                     |    Previews on the seek bar                    On                         |      |
 920 |                                     |                                                                           |      |
 960 |                                     |                                                                           |      |
1000 |                                     +---------------------------------------------------------------------------+      |
1040 |                                                                                                                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

- Origin's two panes and categories stay, in Origin's order: Playback, Home Studio, Player Studio, Audio and
  subtitles, Appearance, Language, Profiles, Addons, Trakt, Keys, About, Log out.
- Categories at x 104 (`T_META` 600). The focused one is white-filled; the open one has a 1 px ring.
- The page sits on a flat `C_SURF1` workspace at x 592-1824 (r32), with no glass.
  - Rows 1152x80, 120 apart, values right-aligned in `C_TEXT2`, switches as Origin's `lglass_switch`.
  - Focused row: white fill and `C_ON_FOCUS` text.
- The slice changes the drawing only. The Audio page's rows (Sound system, DTS sound, and v2's new "When Dolby Vision
  and Atmos can't both play") belong to Atmos v2.
- Noir's new switches live in Home Studio and Appearance: Layout (Noir), Smart row order, Show why, Top 10 rows,
  Preview sound, Reduce Motion.

### 3.8 Player overlay (last: after Atmos v2 releases `player.c`, `video_webos.c` and `hproxy.c`)

```text
     0         160       320       480       640       800       960       1120      1280      1440      1600      1760
     +------------------------------------------------------------------------------------------------------------------------+
   0 |                                                                                                                        |
  40 |      [ logo 320x90      ]                                                                                 21:52        |
  80 |                                                                                                    Ends at 23:14       |
 120 |                                                                                                                        |
 160 |      S2 E4 . <Episode title>                                                                                           |
 200 |      [DOLBY VISION] [DD+ ATMOS . TV decodes] [4K . 23.976] 24 Mb/s                                                     |
 240 |                                                                                                                        |
 280 |                                                                                                                        |
 320 |                                                                                                                        |
 360 |                                                                                                                        |
 400 |                                      video plane (4K) shows through: UI alpha 0                                        |
 440 |                                                                                                                        |
 480 |                                                                                                                        |
 520 |                                                                                                                        |
 560 |                                                +----------------------+                                                |
 600 |                                                | seek preview 384x216 |                                                |
 640 |                                                |                      |                                                |
 680 |                                                |                      |                                                |
 720 |                                                +----------------------+                        ( Skip intro )          |
 760 |                                                                                                                        |
 800 |                                                                                                                        |
 840 |                                                                                                                        |
 880 |      ==================================================------------------------------------                            |
 920 |      1:12:04                                                                                             -38:16        |
 960 |                                                                                                                        |
1000 |      Back: stop                              [<10] [# || #] [10>]   Audio & subs . Sources . Episodes . Next . Info    |
1040 |                                                                                                                        |
     +------------------------------------------------------------------------------------------------------------------------+
```

- Scrims: top y 0-220 (black .70 to 0) and bottom y 700-1080 (0 to .85). Everything else is the video plane.
- Top left: logo 320x90 (or the title, 36/700) and "S2 E4 · <title>" (`T_META`, `C_TEXT2`).
- The **format strip** sits at y 200 under the title: chips 40 high, in the three states of section 5.
- Top right: Origin's clock and "Ends at" line, which already exist.
- Progress bar at y 900: track 1712x6 r3 at 25% white, buffered 45%, played white. It grows to 10 high when focused,
  with a 20 thumb while scrubbing. Elapsed and remaining times use tabular figures.
- The seek preview is 384x216 r16 above the thumb (Origin's `seekprev`/`prevsrc`).
- Controls at y 1000: back 10, play/pause (focused by default), forward 10, then Audio & subtitles, Sources,
  Episodes, Next, Info.
- Origin's Skip intro / Skip recap pill sits at the bottom right, and its next-episode card stays.
- Trays (audio, subtitles, sources) and the Info sheet slide in from the right: 656 wide, r28, `C_PANEL_VID`, never
  glass.
  - The audio tray lists tracks with the honest words.
  - **Audio delay** sits at the foot of the audio tray, in ±10 ms steps. No delay control exists in `src/` today, and
    whether webOS can shift the audio of a direct-play stream is unknown, so slice F4 starts with a spike. Without a
    working mechanism the row reads "Adjust lip sync in the TV's own sound settings" and offers no control.
- The OSD hides after `IDLE_OSD`. Paused, Origin shows the OSD after 0.35 s, and after `IDLE_PAUSE` without a key the
  **pause screen** replaces it:
  - A left scrim. The logo at the bottom left (max 480x140), the episode line and a 2-line synopsis.
  - The clock and "Ends at" at the top right.
  - The whole group moves 2 px every `PAUSE_DRIFT_S`.
  - Any key brings the OSD back. Origin's screensaver takes over at its own delay.

## 4. Recommendations

Origin's Taste already does the hard part on the TV:
- Love / Like / Not for me marks and quiet signals.
- A TMDB graph walked at most once a day on a worker that waits while a film plays.
- A naive-Bayes moment model (`tastectx.c`).
- The outputs For you (`TgOut.p[120]`), Because 1 and 2, Hidden gems and New for you (`TgOut.lst[4][40]`, with seeds
  in `TgOut.because[2]`).

What is missing is the page. A new module, `src/core/rowplan.c`, decides which rows appear, in what order, with
what in them and why. It is pure scoring over cached data, so it makes no network calls.

### 4.1 The Home rows

| Row | Source | Count |
|---|---|---|
| Continue Watching | Origin's Continue Watching items and next-up episodes | locked first |
| For you | Taste's `TgOut.p`, with Origin's mood pills (`taste_moment()`) shown above it only while it is focused | locked second |
| Top 10 Films Today / Top 10 Series Today | New TMDB `trending/movie/day` and `trending/tv/day` calls in `tmdb.c` (the graph only uses `trending/all/week`). Fixed order. A Not-for-me title is left out and the others keep their true rank numbers | 1 each |
| Because you watched X | `TgOut.lst[0..1]`, X = `TgOut.because[]` | 2 (a third later) |
| Hidden gems | `TgOut.lst[2]` (films 150-5,000 votes, series 75-2,000, rated 7.2+) | 1 |
| New for you | `TgOut.lst[3]` | 1 |
| More with <person> | After slice C4 adds people to the graph | 1 |
| Trakt lists | `traktrows.c`, as today | as today |
| Addon catalogs | The profile's installed catalogs | all |

Origin hides For you until the person places it in Home Studio (`homeslots.c`). In Noir it is placed by default.
Rows the person moved or hid in Arrange rows keep their place. Only rows they never touched are "smart".

### 4.2 Ranking the rows

For every smart row:

`rowScore = R × P × (0.6 + 0.8·E) × (0.7 + 0.3·F)`

- **R**, relevance: the mean of its first 8 items' scores. An item's score is its Taste score normalised to 0..1 for
  the profile when Taste ranked it, otherwise 0.3, so addon catalogs aren't starved.
- **P**, type prior: Top 10 1.0, Because 0.95, Hidden gems 0.6, New for you 0.7, addon catalog 0.8, Trakt 0.8.
  A later slice may tilt P by the moment model (short episodes late on weeknights, films on Friday evenings).
- **E**, engagement: (opens + 1) / (impressions + 5) for this row type and profile, divided by the profile's mean. It
  is 1 until slice C5 keeps the counts.
- **F**, freshness: the share of its items not shown in the last 3 Home sessions.

**Assembly:**
1. Place the locked and placed rows.
2. Take the best smart row, then remove its items from the **first 10 places** of every later row.
3. Multiply the other rows of the same type by 0.8, and repeat.
4. Stop at 18 rows. Drop any row left with under 6 items.

Continue Watching and Top 10 keep their items. Each title the person marked Not for me is gone everywhere.

### 4.3 Stability

- **Never reorder what's on screen.** A new plan takes effect on the next Home entry, or when Back takes focus to the
  top. Items may be appended at the end of a visible row (a catalog's next page), but never inserted or shuffled.
- Home paints the last saved plan at once (`rowplan.<profile>.json`: rows, item ids, reasons, time), then applies a
  newer one by the rule above.
- The plan is recomputed on Home entry when it's over 30 min old, after a title finishes, and after a mark. Both are
  pure work on a worker.
- The first two rows' images are prefetched at high priority (`img_prefetch_pri`).

### 4.4 Request caps

- The Taste graph build keeps its cadence and its tier limits: seeds 10/20/20, facts 500/1000/1500 and
  `atOnce` 1/2/2, all set in `taste.c`. Its request count (`TgOut.requests`) is logged per day.
- Noir's new fetches count against **40 TMDB requests a day per TV**, persisted with the date:
  - Top 10: 2 requests every 6 h.
  - After a finished title: at most 2 (its own recommendations, so its Because row exists that evening).
  - Cold start: none (it reuses the graph's trending list).

  At the cap, rows use cached data until the next day.
- Warm sources:
  - Only when Detail opens.
  - One title in flight, cached 30 min.
  - Never during playback, and cancelled when Detail is left.
  - Never for addons that would need a download to answer.
- Addon catalogs refresh as Origin does today.
- Logs carry counts, never titles.

### 4.5 The why line (kicker)

The kicker states why the focused title is there. It never shows a score.

| Where the title is | Kicker |
|---|---|
| Continue Watching | "S2 E4 · 23 MIN LEFT", "NEW EPISODE · FRIDAY" |
| Top 10 | "TOP 10 · #2 IN FILMS TODAY" |
| Because you watched X | "BECAUSE YOU WATCHED X" |
| For you | "FOR YOU", or "FOR YOU · THRILLING" when a mood is picked |
| Hidden gems | "HIDDEN GEM · 7.8 ON TMDB" |
| New for you | "NEW · <month year>" |
| An addon catalog | the catalog's name |

The Home setting **Show why** can turn kickers off, leaving the meta line alone.

### 4.6 Cold start

Until a profile has 2 finished titles or 3 Love marks, the second row is **Pick a few you love**: 12 posters across
genres from the graph's trending list. OK marks Love, and three picks seed the next build. Back, or a "Not now" card at
its end, dismisses it for good. It has no timer. With Trakt linked, Trakt history seeds the graph instead and the row
doesn't appear.

## 5. Format honesty

### 5.1 The path

The audio path comes from v1's sound-path code (`best_audio_passthrough()` over `soundpath.c`):
- **TV decodes**: Auto with the TV's own output, an output Auto doesn't recognise, or "TV speakers or LG wireless
  speakers". This covers the speakers, FlexConnect and ARC without passthrough. The owner's setup is this path.
- **eARC passthrough**: the sound path reports TrueHD passthrough (`SOUND_PASS_TRUEHD`), detected by Auto or chosen
  as "eARC receiver".

Until This TV has read FlexConnect's `soundOutput` value, nothing names "FlexConnect": the words are "TV decodes".

### 5.2 Chip states

- **Exact**: filled. The format reaches this TV as labelled, as far as the app knows: the TV's caps, what playback
  taught (`best_learned`), and the path.
- **Fallback**: outline only, text at `CHIP_DIM`, naming what will play after an arrow ("TrueHD Atmos > DD 5.1"). The
  word after the arrow comes from where the app makes that decision (the converter's output, `P.dts.outDesc`, today
  "AC3" = "DD 5.1"; or the Dolby companion track `best.c` finds), never a UI constant.
- **Unknown**: outline only with a "?", for when the app can't tell yet. Home never shows unknown chips; Detail and
  Sources do.
- `INK_WARN` (red) is only for "won't play here" (`BestFacts.out`: a cam, AV1 without a decoder, 10-bit H.264).

A fallback never names a setting to change unless that setting exists and helps on this path. Today `best.c` says
"Atmos needs eARC" on the TV-decode path, which sends a FlexConnect owner looking for a setting that can't help;
slice D5 changes it.

### 5.3 What a chip may claim

| Source label | TV decodes (FlexConnect, speakers) | eARC passthrough |
|---|---|---|
| DD+ Atmos (E-AC-3 JOC), played direct | `[DD+ Atmos 5.1]` exact (the TV renders JOC; `sound_atmos_priority` ranks it first) | `[DD+ Atmos 5.1]` exact |
| DD+ Atmos with a Dolby Vision MKV picture (goes through the local re-stream) | `(DD+ Atmos ?)` until Atmos v2's runtime check has learned the answer, then exact or `(DD+ Atmos > DD+ 5.1)` | same |
| TrueHD Atmos | `(TrueHD Atmos > <companion>)` when the file names a Dolby track, else `(TrueHD Atmos > DD 5.1)` | `[TrueHD Atmos]` exact |
| DTS, DTS-HD MA, DTS:X | `(DTS-HD MA > DD 5.1)` (no DTS decoder on 2025+ sets, `best_tv_lacks_dts`), exact only once playback taught `dts` = yes | exact only when the receiver lists DTS (`SOUND_PASS_DTS*`); the C6's HDMI testing reports none |
| DD+ 5.1, AC-3, AAC | exact | exact |
| FLAC, Opus, LPCM | `(FLAC ?)` until playback teaches it | same |
| Dolby Vision 5 / 8.1, direct | `[DV 8.1]` exact when the TV has DV | same |
| Dolby Vision in MKV, re-streamed | exact once `dv81Hls` / `dv5Hls` are learned yes, `(DV ?)` while unknown, `(DV > HDR10)` when learned no | same |
| Dolby Vision 7 | `(DV 7 > 8.1)` once `dv81Hls` is yes (converted, its FEL data dropped), `(DV 7 ?)` while unknown, `(DV 7 > HDR10)` when no | same |
| HDR10+ | `(HDR10+ > HDR10)`: `TvCaps` has no HDR10+ and the C6 has none; ranked as HDR10 | same |
| HDR10, HLG | exact when the TV has HDR | same |
| AV1, 10-bit H.264 | exact when decodable; otherwise `INK_WARN` "won't play here" | same |

### 5.4 Ranking and the why line

v1 is in code. With "prefer Dolby Vision and Atmos" on (`preferDolby`, default true), `best_rate` gives:
- DV +92 when the TV has it.
- DD+ Atmos +34.
- TrueHD Atmos +52 with TrueHD passthrough, or +26 when the TV decodes TrueHD.
- −45 for a TrueHD or DTS track the path can't play, and −18 more when its Atmos is lost.

The hard limits come first: cams out, torrents under 8 seeds out, uncached debrid out, the line's headroom 1.15x
direct and 1.6x torrent. So on the owner's path DV + DD+ Atmos already ranks first.

Two changes remain:
- HDR10+'s +3 over HDR10 goes (slice D5).
- The why line is built in the new `fmtfacts.c` from the pick's exact chips. It takes the top three of: Dolby Vision
  here, Atmos here, plays direct (no re-stream), instant, fits the measured line, preferred audio language. It
  doesn't change `best.c`'s score.

### 5.5 The player strip and Info sheet

Sources of truth, in order:
1. What the TV reports: `video_hdr()`, which gives the HDR type but no Dolby Vision profile, and `VidTrack.atmos` for
   the playing track.
2. What the app decided: the profile 7 conversion, the re-stream, the converter's output.
3. The file's label, which shows as unknown.

- "DOLBY VISION" is exact only when the TV reports it. A file labelled DV that the TV shows as HDR10 reads
  `(DV > HDR10)`. The profile number appears only in the Info sheet, as the app's own decision ("profile 8.1,
  converted from 7").
- "Passthrough" appears only on the eARC route, and means "sent untouched". The app never says what the receiver got,
  because the TV can't report it.
- Never shown: "RPU active", "zero transcode", frame-rate match ticks, or anything else no API reports.

## 6. Remote

**Baseline** (works with the US Magic Remote MR26GA alone):

| Input | Does |
|---|---|
| D-pad | Moves focus. Held, it repeats with a glide (no pops, no hero swaps until key-up) |
| OK | Activates |
| Hold OK (550 ms, Origin's trace from 220 ms) | The card menu; on Play or an episode, Sources; on a source, its details |
| Back | One step back. On Home, first to row 1, card 1, then the exit prompt |
| Pointer | Focus follows after 150 ms still, and a click is OK. The pointer hides on an arrow key (Origin's `app.c` rules) |
| Wheel | Up/Down, one step a notch. In the player, ±10 s on the bar. It never changes the volume |

**Shortcuts** (optional; each also has an on-screen path, and its hint appears only after this remote has sent that
key once):

| Key | Does |
|---|---|
| Red / Green | Settings / Search, everywhere (Origin) |
| Yellow | Edit Home on Home (Origin); cycles sort in Sources |
| Blue | Instant only in Sources; keeps Origin's meanings elsewhere (Detail's episodes) |
| Info | Stats for nerds (Origin); the Info sheet in the player |
| Play/Pause, Stop, FF/RW, CH+/− | Origin's player bindings, unchanged. CH+/− switch season in Episodes |
| 0-9, Mic | Nothing until This TV logs their codes: `keys.h` has no digit or mic code, and `main.c` turns digits into typed text |

Each colour key keeps one meaning per screen. Nothing on screen depends on a key the baseline lacks.

## 7. Build slices

Each slice builds for Mac and webOS, passes the tests, and merges on its own. Noir stays opt-in (Home Studio > Layout)
until slice B6. "Files" lists every file a slice touches; files marked **new** don't exist yet.

### A. Foundations (no visible change unless noted)

| # | Slice | Files | Done when |
|---|---|---|---|
| A1 | Tokens and the Reduce Motion accessor | **new** `src/ui/tokens.h`, **new** `src/ui/motion.c/.h` | It builds; nothing uses them yet |
| A2 | Tabular figures | `src/ui/text.c`, `src/ui/text.h` (opt-in `tnum` per call, part of the line cache key) | A times/sizes column doesn't jitter in a Mac shot |
| A3 | Noir widgets | **new** `src/ui/noirkit.c/.h`: ring+lift, chip in three states, pill and round buttons, kicker, progress bar, key hint that appears once a key was seen | Drawn on a Mac test page via `tools/shot.sh` |
| A4 | True black and neutral glass (visible everywhere) | `src/core/app.h` (`PAGE`), `src/core/app.c` (`bg_shading()`'s `RGBA(12,11,17)` → page colour), `src/ui/glass.c` (`SHEET`, tint), `pkg/appinfo.json` (`bgColor`) | Every screen sits on #000; sheets are neutral |
| A5 | Hero-box backdrop mode | `src/core/app.c`, `src/core/app.h`: a third `bg_set_mode`, Nuvio's stops with grain baked in, only the box drawn | A Mac still matches 3.1; no banding on the C6 |
| A6 | Format facts | **new** `src/core/fmtfacts.c/.h`, **new** `tests/fmtfacts`: pure mapping from a stream, `TvCaps`, the sound path and `best_learned` to columns, chip states and the why line | The section 5.3 table passes as tests |

### B. Home (`board.c` has one owner; these run in order)

| # | Slice | Files | Done when |
|---|---|---|---|
| B1 | Noir layout, static | **new** `src/screens/board_noir.inc`; `src/screens/board.c` (`LY_NOIR = 4` in the enum and in `home_style()`'s list, layout hooks in the geometry functions, one `#include`, Layout choice in Home Studio); `tests/strip` (left-anchored scroll) | Home matches 3.1 and holds the cadence on the C6 (`SB_SLOWLOG`, Stats for nerds) |
| B2 | Nav pill and drawer | **new** `src/ui/navpill.c/.h`; `src/core/app.c` (`topnav_draw` hands over to it under Noir, drawer bake target made when Home loads); `src/core/hit.c` | The top bar is gone in Noir; the drawer opens with no first-bake hitch |
| B3 | Dwell growth and in-card preview | `src/screens/board_noir.inc`, `src/screens/board.c` (hook), `src/screens/btrailer.c` (the grown rect, muted, `BgtView.wait` = `DWELL_LOAD`) | The preview shows in the card with no re-buffer and stops on any key |
| B4 | Top 10 rows | `src/core/tmdb.c/.h` (`trending/{movie,tv}/day`, 6 h cache, counted), `src/core/homeslots.c` (two row kinds), `src/screens/board_noir.inc` (numerals baked once) | Two Top 10 rows with true ranks |
| B5 | Noir's Home and Appearance switches, Reduce Motion | `src/screens/board.c` (Home Studio categories), `src/screens/settings.c` (Appearance page only), `src/ui/motion.c` | Each switch works; Reduce Motion matches section 1.5 |
| B6 | Noir becomes the default | `src/screens/board.c` (`homeStyle` default when unset) | Only after B1-B4 hold the cadence on the C6 with a preview playing |

### C. Recommendations

| # | Slice | Files | Done when |
|---|---|---|---|
| C1 | Row planner v1 | **new** `src/core/rowplan.c/.h`, **new** `tests/rowplan`; `src/core/taste.c/.h` (read accessors for `TgOut` lists and seeds, no algorithm change); `src/core/homeslots.c` (smart vs placed rows, For you placed by default in Noir); `src/screens/board_noir.inc` (plan applied by the section 4.3 rules, kickers) | Section 4.1-4.3 behaviour in tests; rows never move on screen |
| C2 | Request budget | `src/core/rowplan.c`, `src/core/tmdb.c`, `src/core/taste.c` (per-day counts logged) | The 40-a-day cap holds in a test; logs carry counts only |
| C3 | Cold-start row | `src/screens/board_noir.inc`, `src/core/rowplan.c`, `src/core/taste.c` (Love through the existing marks) | A new profile sees the row; three picks seed the next build |
| C4 | People in the graph | `src/core/tastegraph.c/.h` (top 5 cast and the director/creator from `credits` in the same `append_to_response`; graph file version bump), `src/core/taste.c`, `src/core/rowplan.c` ("More with <person>"), `tests/taste` | The existing taste tests pass; the person row appears with 3+ titles |
| C5 | Row engagement | `src/core/rowplan.c` (`rowstats.<profile>.json`: impressions, opens), `src/screens/board_noir.inc` (counts) | E moves row order across sessions in a test |

### D. Detail and Sources

| # | Slice | Files | Done when |
|---|---|---|---|
| D1 | Warm sources | **new** `src/core/warm.c/.h` (on top of `best_choose`; 1 in flight, 30 min, never while playing); `src/screens/streams.c` (reads it first) | Detail's chips and the Will play line fill; Sources opens with no addon wait |
| D2 | Detail header and actions | **new** `src/screens/detail_noir.inc`, `src/screens/detail.c` (hooks); `src/core/best.c` and `src/screens/settings.c` Playback row (`autoBest` default on when unset; not the Audio section) | Section 3.2 at the cadence; Play starts the warm pick |
| D3 | Episodes | `src/screens/detail_noir.inc`, `src/screens/detail.c` | The banner follows focus; 24-episode seasons scroll smoothly |
| D4 | Sources screen | **new** `src/screens/streams_noir.inc`, `src/screens/streams.c` (hook) | Section 3.3; columns align; Needs download folded |
| D5 | `best.c` honesty fixes (with the Atmos v2 owner's OK: it touches the ranking) | `src/core/best.c` (drop HDR10+ +3; fallback text names what plays instead of "Atmos needs eARC" on the TV-decode path), `tests/best` | Tests updated and passing |

### E. Other screens

| # | Slice | Files | Done when |
|---|---|---|---|
| E1 | Search | `src/screens/search.c` (layout and tokens; People row) | Section 3.4 |
| E2 | Library | `src/screens/lib.c` (7 x 224x336, chips, hero box) | Section 3.5; posters share Home's decoded size |
| E3 | Profiles | `src/screens/whos.c` (focused 242, 4 px ring, tokens) | Section 3.6 |
| E4 | Settings (after Atmos v2 releases `settings.c`) | `src/screens/settings.c` (drawing only) | Section 3.7; the Audio rows unchanged |

### F. Player overlay (after Atmos v2 merges `player.c`, `video_webos.c` and `hproxy.c`)

| # | Slice | Files | Done when |
|---|---|---|---|
| F1 | Format strip | **new** `src/ui/signalhud.c/.h` (draws; the mapping lives in `fmtfacts.c`), `src/screens/player.c` (one hook) | Shows only section 5.5 facts, checked on the C6 with DV 8.1, DV 7 and DD+ Atmos clips |
| F2 | Trays and the Info sheet | `src/screens/player.c`, `src/ui/nerds.c` (shared key/value rows) | `C_PANEL_VID`, no `sglass_bake` over video |
| F3 | Pause screen | **new** `src/screens/pausescr.c/.h`, `src/screens/player.c` (hook) | Shows after 8 s, drifts, gives way to the saver |
| F4 | Audio delay | Spike first; then `src/screens/player.c`, and `src/platform/webos/video_webos.c` or `src/core/hproxy.c` per the spike | Works on the C6, or the tray points to the TV's own setting |

### G. Remote shortcuts (after This TV logs the codes)

| # | Slice | Files | Done when |
|---|---|---|---|
| G1 | Key codes | `src/core/keys.h` (`K_0..K_9`, `K_MIC`), `src/main.c` (digits to screens when no text field), `src/platform/webos/plat_webos.c` | The codes logged on the C6 map; typing still works |
| G2 | Hints and screen shortcuts | `src/ui/noirkit.c` (seen-key store), per-screen key handlers | Hints appear only for keys this remote sent |

## 8. Open questions settled on the TV

- FlexConnect's `soundOutput` value (This TV), so Auto can name the path.
- `video_plane_caps()` on the C6 (`perFrame`, `stepMs`, `cut`). Until it's known, previews stay in the card.
- Whether DD+ JOC survives the local re-stream with a Dolby Vision picture: Atmos v2's runtime check, which feeds the
  `(DD+ Atmos ?)` chip.
- The MR26GA's SDL codes for the colour, number, mic and transport keys.
- The UI cadence and GPU on the C6, measured with `SB_SLOWLOG`.

## 9. Code facts this spec relies on (checked 2026-12-11)

| Fact | Where |
|---|---|
| Home layouts `enum { LY_CLASSIC, LY_CINEMA, LY_UNFOLD = 3 }`; `home_style()` reads any other stored value as Classic, so `LY_NOIR = 4` must be added to it | `src/screens/board.c:115, 207` |
| Classic: posters 300x450 (`RC_W/RC_H`), wide 500x281, `RGAP 28`, `ROWS_TOP 478`, hero at y 100 and 52% wide | `src/screens/board.c:38-47` |
| The hero follows focus after 220 ms on Home (`hs_ms`), and its gather waits up to 0.45 s | `src/screens/board.c:78, 212` |
| `SH_TOP` numerals exist only in Cinema, for catalogs named top / trending / popular / most watched | `src/screens/board.c:144, 1532-1540` |
| The build compiles every `src/core/*.c`, `src/ui/*.c` and `src/screens/*.c` | `tools/build.sh:135` |
| The backdrop is baked with its shading into a 1280x720 target (`bg_bake`) and crossfades in 0.3 s. Shading is a 640x360 alpha texture made once per mode (`vig_tex`), in two modes; its colour is hard-coded `RGBA(12,11,17)` in `bg_shading()` | `src/core/app.c:660-801` |
| `PAGE RGB(12,11,17)`; `SHEET RGB(0x16,0x14,0x1d)`, glass tint `RGBA(18,16,24,112)`, rim `WHITE_A(38)`, grain 128x128 | `src/core/app.h:158`, `src/ui/glass.c` |
| `sglass_bake` draws the region at a quarter, keeps a half-size target, logs its time under `SB_SLOWLOG` | `src/ui/glass.c:23-66` |
| `CARD_R 14`; `lift_begin_z` zoom 0.06 by default; Home's ring is `gfx_ring_out(..., 5, white)` | `src/ui/widgets.h:25, 72`, `src/screens/board.c:629` |
| `ANIM_SPEED 0.83` scales every tween and timer; `GLIDE_DUR 0.28`; `EASE_ROW/SNAP/STD/EMPH/CSS_*` | `src/core/anim.h` |
| Gradients are two-stop (`gfx_rrect_v/h`); `gfx_hole`, `gfx_ring_out`, `gfx_live_shapes`, `GfxTarget` | `src/ui/gfx.h` |
| HarfBuzz features are `cv11` and `ss01` only (no `tnum`); `text_line()` returns NULL once the frame's budget is spent | `src/ui/text.c:359, 664-665`, `src/ui/text.h:47` |
| `HOLD_MS 550` with a 220 ms dead zone; Info toggles Stats for nerds; Red → Settings, Green → Search, Yellow on Home → Edit Home | `src/core/app.c:952-957, 1042, 1102-1115` |
| Pointer: settles 150 ms; wheel = Up/Down, one step a notch | `src/core/app.c:970-980` |
| `keys.h` has no digit or mic key; `main.c` turns digit keys into typed text | `src/core/keys.h`, `src/main.c:341-346` |
| Sources sheet: `SW 960`, result reused for 600 s, `R_RESUME`/`R_BEST` rows, `info_open()` on hold | `src/screens/streams.c:30, 37, 114, 152` |
| `best_rate` with `preferDolby` (default true): DV +92, EAC3 Atmos +34, TrueHD Atmos +52/+26, −45 for an unplayable TrueHD/DTS track, −18 for lost Atmos, HDR10+ +3; cams, torrents under 8 seeds and uncached debrid out; headroom 1.15x / 1.6x | `src/core/best.c:248-288, 355, 380, 409` (DV 265, TrueHD 275, lost Atmos 278) |
| `autoBest` defaults to false; Hold on Play opens Sources only when it's on | `src/core/best.c:408`, `src/screens/detail.c:519` |
| Sound system: Auto / speakers / receiver; Auto treats any unrecognised `soundOutput` as the TV's own output | `src/core/soundpath.c`, `src/core/best.c:428-433` |
| `video_hdr()` gives the TV's HDR type (no DV profile); `VidTrack.atmos` per track as the platform reports it; `VidPlaneCaps {perFrame, leadMs, stepMs, cut}` | `src/core/video.h:8, 36, 48` |
| In-poster trailer shown after 1.0 s steady (0.6 s in the studio, 0.5 s behind the page); a 0.32 s cover when it moves; `trailerPlace=card` | `src/screens/btrailer.c:28, 115-140` |
| The background trailer starts after 5 s without a key (`BgtView.wait` overrides), sound on, never while `shedding` | `src/core/bgtrailer.h`, `src/core/bgtrailer.c:64, 77` |
| Seek previews decode keyframes on a low-priority software worker | `src/core/seekprev.h` |
| The player shows the OSD 0.35 s after a pause and already draws a clock and "Ends at"; the converter's output is named in `P.dts.outDesc` (default "AC3"); `dv7_wanted()` is static in `player.c` | `src/screens/player.c:1049, 2656, 2925, 3355` |
| The screensaver: `ssDelay` default 5 min, runs over a paused film | `src/screens/saver.c:141-150` |
| Taste tiers: seeds {10,20,20}, facts {500,1000,1500}, `atOnce` {1,2,2}; the build runs at background priority 15 and waits during playback; `lib_signal` has four levels (rewatch 4, finished 1, in progress 0.5, abandoned −1) | `src/core/taste.c:135-140, 172, 182, 227` |
| `TgOut`: `p[120]`, `lst[4][40]` (Because 1, Because 2, Hidden gems, New for you), `because[2]`, `requests`. `TgNode` has 6 genres, 12 keywords, 20 recommendations, no people. Hidden gems: films 150-5,000 votes, series 75-2,000, rated 7.2+. The graph uses `/trending/all/week` | `src/core/tastegraph.h:13-47`, `src/core/tastegraph.c:289, 307-313` |
| For you stays hidden until placed in Home Studio | `src/core/homeslots.c` (`kind == 4`) |
| Faces 220 (`FD`), 64 apart, centre line y 540 | `src/screens/whos.c:30-32` |
| Library: 5 columns of 300x450; categories All, Movies, Series, Collections, In progress, Watched, Not watched | `src/screens/lib.c:27-40` |
| Search: a 6-column keyboard of 36 keys at x 72, results in 4 columns from x 692 | `src/screens/search.c:29-40` |
| Settings > Audio and subtitles (`audS`) holds Sound system and DTS sound | `src/screens/settings.c:296-310` |
| Image budget 192 MB only with 3,000 MB of RAM or more; pacing at 48/50/60 as measured | `src/main.c:306, 422-447` |
| Review scores live in `reviews.c`; `rating.c` is the age certificate | `src/core/reviews.c`, `src/core/rating.h` |
| No audio delay control exists | (searched `src/`) |

## 10. Corrections to the earlier documents

- Both reviews say `best.c` still sets `truehd = 0`. M1 v1 has since landed: `TvCaps.truehd` and `pass` come from
  the sound path, and Atmos credit depends on the path (section 5.4). What is left is HDR10+'s +3 and the "Atmos
  needs eARC" wording.
- "Included into `board.c`" can't be a `.c` file (section 0). Use `.inc`.
- Seek previews don't use the hardware decoder, so the decoder's priority list is the film, then a card preview.
- Origin's Home hero follows after 220 ms; 300 ms is Noir's choice. Origin's trailers start after 5 s with sound;
  the in-card timings are Noir's.
- The proposals' "≤ 150 TMDB requests a day" had no counter behind it, and a tier-2 graph build alone can make more.
  This spec caps only Noir's new fetches (40 a day) and logs the build's own count.
- The proposals' frame-time tables were estimates. Acceptance is measured on the C6.
- The player already draws a clock and "Ends at"; Noir restyles them.
- Gemini's "Frame-rate matching" switch, Luna voice service and "RPU active" telemetry have no basis in the code or
  the platform reports, and are left out.
