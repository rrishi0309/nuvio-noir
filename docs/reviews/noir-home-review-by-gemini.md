# Nuvio Noir UI Review (Slices A1–A5, B1–B3)

**Reviewer:** Gemini (review sub-agent)  
**Spec:** `docs/design/SPEC.md` (binding)  
**Reviewed commit:** `5b68428` (merging `2d8eb50`, slices A1–A5 and B1–B3)  
**Target:** LG OLED65C6PUA (webOS 26, 1920x1080 UI plane, 60 fps GLES2 budget)  
**Screenshots inspected:** `docs/design/screens/noir-kit.png`, `noir-a4-home.png`, `noir-a4-sheet.png`, `noir-b1-home.png`, `noir-b1-scrolled.png`, `noir-b2-pill.png`, `noir-b2-drawer.png`, `noir-b3-grown.png`, `noir-b3-preview.png`

## Summary

The foundation and first Home slices are disciplined, well-structured, and remarkably faithful to `SPEC.md`:
- `src/ui/tokens.h` matches Section 2 token-for-token.
- Tabular figures (`TEXT_TNUM`, A2) align cleanly with zero column jitter (`noir-kit.png`).
- `noirkit` chips, pills, and round buttons (`noir-kit.png`) look crisp and legible at 10 ft, with a clear exact-vs-fallback visual hierarchy.
- True black (`#000000`) and neutral sheet glass (`A4`), the Home vertical rhythm (`y = 518 / 564 / 848 / 894 / 948`), left-anchored scrolling (`strip.h`), pre-allocated drawer FBOs (`sglass_prepare`), and the dwell-to-preview pipeline (`B3`) are cleanly hooked into Origin's engine with thin touchpoints.

Before flipping Noir on by default (slice B6), **7 must-fix issues** need resolution: one high-impact GLES2/VRAM bug (`row_prefetch` and `first_cards` decode at `r=14` instead of `r=24`), three visible OLED/layout/contrast defects proven directly in the screenshots (post-feather grain seam at `x=538`/`y=640`, bright-backdrop text contrast collapsing to 2.05:1 and bleeding through poster gaps, and the lifted focus ring colliding with row-title descenders), two TV/remote edge-case bugs (pointer dwell growing off-screen and baking `gfx_hole` into the drawer glass), and the missing hero meta fields/styling.

---

## 1. Must fix before release

### M1. `row_prefetch()` and `first_cards()` decode Noir cards at `r=14` instead of `r=24` (2x decode/VRAM, 0% prefetch hit rate)
- **Category:** Performance (60 fps GLES2 / VRAM) & Fidelity (`SPEC 1.1`, `SPEC 2`)
- **Where:** `src/screens/board.c:1389` (`row_prefetch`), `src/screens/board.c:2122` (`first_cards`)
- **Problem:** `img_get_shaped()` encodes the corner radius into its texture cache key (`src/ui/img.c:321-323`: `"{w}x{h}:{fit}:{round(r*10)}|{url}"`). Noir draws cards with `RAD_CARD` (`24`, via `card_noir(1)` in `src/ui/widgets.c:309`), but both `row_prefetch()` and `first_cards()` still hardcode `CARD_R` (`14`).
  - Every prefetched poster and Continue Watching card is decoded, CPU-masked to `r=14`, uploaded to GL, and cached — then **missed** when scrolled onto screen and decoded, masked, and uploaded a **second time** at `r=24`.
  - This halves effective poster cache capacity and causes placeholder pop-in + texture upload stalls during fast D-pad holds.
  - `board_home_ready()` (`board.c:2126`) waits on `first_cards()` at `r=14`, delaying Home reveal and `sglass_prepare()` while warming 12 unused textures.
- **Fix:** Add `static float row_card_r(const Row *r) { return LY(r) == LY_NOIR ? RAD_CARD : CARD_R; }` and pass `row_card_r(r)` / `row_card_r(row)` in `board.c:1389` and `board.c:2122`.

### M2. Post-feather grain in `bg_bake()` paints lit grey noise onto `#000000` hero-box edges (OLED seam)
- **Category:** Visual quality / OLED care (`SPEC 1.3`, `SPEC 3.1`)
- **Where:** `src/core/app.c:812-815` (`bg_bake`)
- **Problem:** `bg_bake()` renders `bg_picture()`, then `hb_shading()` (which reaches `alpha = 1.0` pure black at `x = 538` and `y = 640`), and **then** composites `WHITE_A(5)` grain across the entire `[538..1920, 0..640]` box.
  - Pixel measurements across all Noir screenshots confirm:
    - Outside `x = 538` (`x = 520..534`): max RGB = `0` (`#000000`, OLED pixels off).
    - Immediately inside `x = 538` (`x = 538..544`): max RGB = `5–7` (`#050505–#070707`, OLED pixels lit).
    - In `noir-b2-pill.png` along the bottom seam (`x = 1200..1500`): `y = 636..639` reaches RGB `10`, dropping abruptly to `0` at `y = 642`.
  - On an LG C6 OLED in a dark room, `#000000` next to `#060606–#0A0A0A` draws a visible hard rectangle around the hero box.
- **Fix:** Apply grain **before** the final solid-black feather segments (or attenuate grain alpha to `0` over the outer ~40 px of the left and bottom edges of the box) so pixels at `x = 538` and `y = 640` remain strictly `#000000`.

### M3. Bright backdrops break hero description contrast (2.05:1) and bleed through the focused poster row
- **Category:** Visual quality & Contrast (`SPEC 3.1`)
- **Where:** `src/core/app.c:746-749` (`hbL`, `hbB`, `HB_FL`, `HB_FB`), `src/screens/board.c:162` (`NR_DESC_W`)
- **Problem:** The exact `SPEC 3.1` stops look good on dark art (`noir-b1-home.png`, `noir-b1-scrolled.png`), but fail on bright backdrops like *Clayface* (`noir-b3-grown.png`) and the sunlit shoulder in *Interstellar* (`noir-b2-pill.png`):
  1. **Description legibility:** The description spans `x = 104..910` (`NR_DESC_W = 806`), extending `372 px` into the hero box (`x = 538`). At `x = 800..910`, `hbL` has dropped to `alpha = 0.50..0.38`. Measured background pixels behind the description in `noir-b3-grown.png`:
     - `x = 800`: `RGB(102, 102, 102)` (`#666666`)
     - `x = 860`: `RGB(131, 131, 131)` (`#838383`)
     - `x = 910`: `RGB(158, 158, 158)` (`#9E9E9E`)
     With `WHITE_A(219)` text (`~#E0E0E0` composited), contrast falls to **2.05:1** at `x = 910` (failing WCAG 3:1 large text and 4.5:1 body).
  2. **Bottom bleed behind cards:** The focused row's cards start at `y = 564` (`76 px` inside the `y = 0..640` hero box), where `HB_FB = 0.18` (`y = 525..640`) is only at `alpha = 0.19`. In `noir-b3-grown.png`, the `24 px` gaps between posters glow `RGB(150, 150, 150)` at `x = 962` and **`RGB(203, 203, 203)`** at `x = 1210` (`y = 565`), and the top-right edge of the white 4 px focus ring disappears into the bright backdrop behind it.
- **Fix:** Without redesigning the hero box:
  - Keep the left feather dark further right (e.g. `HB_FL = 0.54f`, or hold `hbL` at `1.0 / 0.94 / 0.78 / 0.36 / 0` for `0 / 22 / 46 / 76 / 100%`) and/or trim `NR_DESC_W` from `806` to `720` so text ends by `x = 824` at ≥ 7:1 contrast even on `#FFFFFF` art.
  - Deepen the bottom feather (`HB_FB = 0.28f`, `y = 461..640`) so it reaches `alpha >= 0.88` by `y = 560` (card top) and `1.0` by `y = 610`. That keeps the artwork open above the row while putting all card tops and the white focus ring cleanly on black.

### M4. Lifted 4 px focus ring overlaps the focused row title's descenders by 2 px
- **Category:** Visual quality & Layout (`SPEC 3.1`)
- **Where:** `src/screens/board.c:154` (`NR_TITLE_DY`), `src/ui/tokens.h:72` (`NX_ROWS_Y`)
- **Problem:** Row titles sit at `y = 518` (`T_ROW.px = 28`); measured ink in `noir-b1-scrolled.png` and `noir-b3-grown.png` spans `y = 524..557` (`'p'` descender at `y = 557`). Unlifted cards sit at `y = 564` (`518 + 46`). Under `1.03x` lift about centre (`-5.04 px` for a 336 px poster) plus the `4.12 px` outer white ring, the ring's top edge reaches **`y = 554.8 px`** — clipping into `'p'`, `'g'`, `'y'`, `'q'` descenders by 2 px (clearly visible on `"Popular · Movies"` in `noir-b1-scrolled.png` and `noir-b3-grown.png`, and grazing `'g'` in `"Continue Watching"`).
- **Fix:** Increase `NR_TITLE_DY` from `46.0f` to `54.0f` (optionally nudging `NX_ROWS_Y` from `518.0f` to `512.0f` so cards sit at `y = 566`, preserving vertical balance and leaving a clean 7–9 px gap below descenders even when lifted).

### M5. Magic Remote pointer dwell grows cards off-screen and passes out-of-bounds rects to `video_set_crop`
- **Category:** TV / Remote behaviour & Hardware video plane (`SPEC 3.1`, `SPEC 6`)
- **Where:** `src/screens/board_noir.inc:19-21` (`nr_grow_ok`), `src/screens/board_noir.inc:51` (`nr_grown`), `src/screens/board_noir.inc:68-72` (`nr_trailer_rect`)
- **Problem:** When the Magic Remote pointer hovers over a card, `card_focus()` (`src/screens/board.c:1306`) sets `b->ptrHold = 1` so nothing scrolls under the cursor. Because `nr_grow_ok()` does not check viewport bounds or `b->ptrHold`:
  1. Hovering on card 5 or 6 (`x = 1344` or `1592`) for 1.2 s grows the poster rightward to `x = 1592 + 597 = 2189` (**269 px off the right edge** of the 1920 px screen).
  2. Hovering on a poster in the peeking second row (`y = 894` or `948`, card bottom at `1230–1330`) grows it **250 px off the bottom** of the 1080 px screen.
  3. At `DWELL_LOAD` (2.0 s), `nr_trailer_rect()` hands that out-of-bounds rect to `video_set_crop()` / `video_set_window()`, which webOS hardware plane placement can clamp, distort, or reject.
- **Fix:** In `nr_grow_ok()`, either require the focused card's grown rect (and lifted rect) to fit within `[NX_GUTTER, SB_W - NX_GUTTER]` horizontally and `[0, SB_H - NX_SAFE_BOT]` vertically (or grow leftward when `x + GW > SB_W - NX_GUTTER`, and block dwell growth on peeking rows where `top + ch > SB_H`).

### M6. Opening the drawer with `Left` while a card preview plays bakes `gfx_hole` into the drawer's glass
- **Category:** TV / Remote behaviour & Visual quality (`SPEC 1.4`, `SPEC 3.1`)
- **Where:** `src/ui/navpill.c:62` (`navpill_open`), `src/screens/board_noir.inc:57` (`nr_grown`), `src/screens/btrailer.c:72-73` (`h_hide`)
- **Problem:** When focus is on Card 0 of a poster row with a preview playing and the user presses `Left`:
  - `key_core()` calls `btr_key()` -> `h_hide(0)`, which starts a 0.45 s tween on `B.card` (`B.card.v` is still `1.0`).
  - In the same key dispatch, **before `nr_tick()` runs**, `board_key()` calls `navpill_open(1)` -> `sglass_bake()` -> `app_draw_under()`.
  - During `app_draw_under()`, `NR.g.to` and `NR.g.v` are still `1.0` and `btr_card_k()` is still `1.0`, so `nr_grown()` calls `gfx_hole()` inside `sglass_bake`'s `s[0]` FBO — punching a transparent/black hole (webOS) or stale video frame (Mac) into the drawer's permanent frosted-glass texture while the grown card behind it folds back.
- **Fix:** When `navpill_open()` is called, force any active Noir dwell/hole hidden before `sglass_bake()` (e.g. skip `gfx_hole` whenever `sglass` is baking, or call a `board_noir_fold_now()` / stop preview hole immediately in `navpill_open` before `sglass_bake`). Also see S4 for stopping Noir previews immediately in `h_hide`.

### M7. Hero meta line omits `genres` and `certification`, and draws IMDb score in pure `#FFFFFF`
- **Category:** Fidelity to `SPEC.md` (`SPEC 0`, `SPEC 1.3`, `SPEC 2`, `SPEC 3.1`)
- **Where:** `src/screens/board.c:978` (`hero_lay`), `src/ui/widgets.c:55-62` (`meta_draw_at`)
- **Problem:** `SPEC 3.1` specifies the hero meta line at `y = 326` in `T_META` (`24/30`, weight `500`, tracking `0`), `C_TEXT2` (`#B3B3B3`): *"IMDb, year, runtime or seasons, genres, certification"*.
  - `board.c:978` passes `genres = NULL` to `meta_prep()`, so genres never appear (`noir-b1-home.png`, `noir-b2-pill.png`, `noir-b3-grown.png`).
  - Certification (age rating from `rating.c`) is not included in `HeroView` / `meta_prep`.
  - `meta_draw_at()` (`widgets.c:58-62`) renders the IMDb number in `WHITE_A(255)` (`#FFFFFF`, weight `700`) — violating `SPEC 0` / `1.3` (*"`#FFFFFF` only for focus"*) — and renders year/runtime at weight `600`, tracking `0.2f` instead of `T_META` (`500`, `0`).
- **Fix:** Pass the title's genres (e.g. first 2 genres) and age certificate (`rating.c`) into Noir's `meta_prep` in `board.c:978`, and use `C_TEXT1`/`C_TEXT2` at `T_META.weight` (`500`) in Noir instead of `#FFFFFF` bold.

---

## 2. Should fix

### S1. In-card preview shows 19–20 px black letterbox bars inside the r24 white focus ring
- **Category:** Visual quality (`SPEC 3.1`)
- **Where:** `src/screens/btrailer.c:45-48` (`place`), `src/platform/mac/video_mac_av.m:228-231` (`video_mac_hole`)
- **Problem:** Measured in `noir-b3-preview.png`: the active video runs `y = 578..886` inside the `y = 558..905` card interior, leaving a **20 px black bar at top** and **19 px black bar at bottom** with hard square corners floating inside the r24 ring.
  - `btrailer.c:45` applies a fixed `bars = 1.34f` crop for `va ∈ (1.70, 1.82)`, which still leaves bars on wider scope trailers (~2.55:1–2.76:1 letterboxed in 16:9).
  - Additionally, on Mac, `nr_grown()` calls `gfx_hole(gx, cy, w, ch, cr, tk)` inside `gfx_scale_push(1.03)` while `nr_trailer_rect()` passes the pre-scaled `(wx, wy, ww, wh)` to `video_set_crop`, so `video_mac_hole()`'s `fu = (x - wx) / ww` computes UVs in mismatched coordinate spaces (~1.5% mismatch).
- **Fix:** On Mac, transform `(x, y, w, h)` with `gfx_xform_point` in `video_mac_hole` (or pass the lifted rect outside scale). For scope trailers, verify on webOS whether `bars = 1.38f–1.42f` (or detecting/trimming dark letterbox rows on Mac) eliminates the residual bars without excessive side crop.

### S2. Drawer visual polish: blotchy glass, missing side border, sliced hero text, 2 px label offset, un-nudged text
- **Category:** Visual quality & TV/Remote (`SPEC 3.1`)
- **Where:** `src/ui/navpill.c:126-138, 152`, `src/ui/glass.c:66, 79`, `src/screens/board.c:1171`
- **Problem:** Visible in `noir-b2-drawer.png`:
  1. **Blotchy glass:** Blurring bright logos/posters under a light tint (`RGBA(17, 17, 20, 112)`) produces bright grey clouds top and bottom-left against a pitch-black middle. Darkening the drawer's tint (e.g. `RGBA(11, 11, 13, 175)`) makes the frosted obsidian uniform and premium.
  2. **No side/bottom hairline:** `sglass_draw_in` (`glass.c:79`) clips its rim to `r + 6` (`38 px`) at the top only, so the 940 px vertical right edge of the drawer disappears into black. Adding a full-perimeter 1 px `C_LINE` (`WHITE_A(26–31)`) ring gives architectural definition matching the nav pill.
  3. **Chopped hero text beside the drawer:** Dimming the hero only to 50% (`board.c:1171`) leaves fragmented words (`"min"`, `"ed with inoperable..."`, `"ethamphetamine..."`) sticking out from behind `x = 444`. Dim the hero copy to `0.15` (or fade it out with `1 - navpill_dim()`) while the drawer is open; keep the hero art on the right.
  4. **2 px label misalignment:** `IT_FACE` starts text at `ix + 20 + 48 + 16 = ix + 84` (`navpill.c:133`), while nav items start at `ix + 26 + 36 + 20 = ix + 82` (`navpill.c:131`). Use `14` instead of `16` on line 133 so `"Sam"` and `"Search"` share an exact vertical axis.
  5. **Profile/Nav divider:** Add a 1 px `C_LINE` divider (inset 24 px) in the 24 px gap between `IT_FACE` and `IT_SEARCH`.
  6. **Nudge splits pill from text:** `navpill.c:126-138` applies `hx` and `nudge_y(&N.dn)` only to the white highlight `gfx_rrect` on line 128, not to the focused item's icon/label — hitting top/bottom/left slides the white pill out from under stationary black text. Apply the nudge offset to the focused item's icon and label too.

### S3. Scrolled rows leave an un-faded 80 px chopped card sliver in the left gutter (`x = 0..80`)
- **Category:** Visual quality (`SPEC 3.1`)
- **Where:** `src/screens/board_noir.inc:90-98` (`nr_row_draw`)
- **Problem:** Once a row scrolls past card 0, card `col - 1` sits at `x = -144..80` (posters) or `-340..80` (CW), leaving an 80 px chopped sliver (`"AN SEE"`, `"ITO L"` in `noir-b1-scrolled.png`, `noir-b2-pill.png`, `noir-b3-grown.png`) hard-clipped at `x = 0` that visually breaks the crisp `x = 104` left spine shared by the hero, row title, and focused card.
- **Fix:** Mirror Origin's Unfold rule (`uf_edge`, `board.c:1722`) by fading cards whose leading edge is past `NX_GUTTER` (e.g. smoothstep down to `0.25` or `0.0` as `x` crosses `NX_GUTTER` leftward). Zero extra draw calls — just `gfx_opacity_push` around cards with `x < NX_GUTTER`.

### S4. Per-frame fill-rate waste: full-screen opaque black quad during previews + `gfx_shadow` instead of `gfx_shadow_under`
- **Category:** Performance (60 fps GLES2 fill rate, `SPEC 1.1`)
- **Where:** `src/core/app.c:865, 885`, `src/screens/btrailer.c:72-73`, `src/ui/navpill.c:151`, `src/ui/noirkit.c:42`
- **Problem:**
  1. While a Noir preview plays (and for **0.46 s after any key press**, because `btrailer.c:72-73` keeps `B.under = 1` and delays `video_pause()` by 0.47 s even though Noir hides the video immediately), `app_bg_video()` (`app.c:885`) forces a transparent `RGBA(0,0,0,0)` clear, and `bg_draw()` (`app.c:865`) paints a **1920x1080 (2.07M px) opaque black quad** every frame underneath the hero box and rows. On webOS, `gfx_hole()` clears destination alpha to `0` directly (`glBlendFuncSeparate(GL_ZERO, GL_ONE_MINUS_SRC_ALPHA, ...)`), so clearing opaque `PAGE` (`app_bg_video()` returning `0` when `bgMode == BG_HERO && !btr_handing()`) eliminates that full-screen overdraw completely. Stopping/pausing immediately in `h_hide()` when `noir()` is true also frees the decoder on frame 1 instead of 470 ms later.
  2. `navpill.c:151` calls `gfx_shadow(x, PY + 16, w, h, RAD_SHEET, 60, ...)` on the opaque `416x1016` drawer (`536x1136` = **609k blended px**, 29% of 1080p) instead of `gfx_shadow_under()` (`gfx.c:392`), which skips the occluded interior.
  3. `noirkit.c:42` similarly calls `gfx_shadow(..., 30, ...)` instead of `gfx_shadow_under()` (up to `657x396` = 260k px when grown) — and on a `#000000` page, a black card drop shadow isn't in `SPEC 0/2` and adds pure fill-rate cost.
- **Fix:** Switch `navpill.c:151` (and `noirkit.c:42`, if keeping a subtle shadow) to `gfx_shadow_under()`; keep opaque clear in Noir preview mode so `app.c:865` can be removed; pause/clear `B.under` immediately in `h_hide()` under `noir()`.

### S5. `pill_draw()` ticks `static Tween fk` inside draw (double-tick on glass bake + white flash on return)
- **Category:** TV / Remote behaviour & Visual quality
- **Where:** `src/ui/navpill.c:112` (`pill_draw`)
- **Problem:** `fk` (the pill's white focus fill tween) is declared `static` and ticked inside `pill_draw()` instead of `navpill_tick()`:
  - When `app_draw_under()` runs during a glass bake (e.g. card menu), `pill_draw()` runs twice in one frame, double-ticking `fk`.
  - When the drawer opens from the pill (`fk == 1.0`) and the user navigates to another screen, `pill_draw()` stops being called while `fk` is frozen at `1.0`. Returning to Home flashes the unfocused pill solid white for a frame before tweening down.
- **Fix:** Move `fk` into `static struct { ... Tween fk; } N;` and update/tick it inside `navpill_tick()`, resetting `tween_set(&N.fk, 0)` when `!navpill_on()`.

### S6. `board.c:1330` delays `enter_home` (`fastBg`) hero reveal by 300 ms, and `Hold OK` collapses a grown card mid-trace
- **Category:** TV / Remote behaviour (`SPEC 3.1`, `SPEC 6`)
- **Where:** `src/screens/board.c:1227, 1330`, `src/core/app.c:889`, `src/screens/board_noir.inc:34, 104`
- **Problem:**
  1. `board_enter_k()` sets `b->fastBg = 1; hero_soon(b, 70);` so returning to Home paints the hero promptly. Because `board.c:1330` checks `app_idle() < DWELL_HERO` without checking `!b->fastBg`, pressing `Back` from Detail or choosing `Home` from the drawer leaves the Noir hero blank for 300 ms + gather time.
  2. Pressing and holding `OK` (550 ms) on a dwell-grown poster resets `lastIn` (`app.c:889`), causing `nr_tick()` (`board_noir.inc:34`) to collapse the card from `597x336` to `224x336` **while** the hold-trace ring (`hold_trace_draw`) is drawing around it (`board_noir.inc:104-107`).
- **Fix:** Add `&& !b->fastBg` to the `DWELL_HERO` guard at `board.c:1330`. In `nr_tick()` (`board_noir.inc:34`), use `app_trailer_idle()` (or keep `want = 1` while `app_ok_down()`) so Hold OK traces steadily on the grown card until the card menu opens.

### S7. `noir_lookup()` fires trailer lookups even when `v.blocked` or `v.shedding`
- **Category:** Performance & Background discipline (`SPEC 1.2`)
- **Where:** `src/screens/btrailer.c:35-38, 118`
- **Problem:** `btr_tick()` calls `noir_lookup(f)` unconditionally when `noir()` is true, without checking `v.blocked` (screensaver, `player_open`, `!app_focused`, `castHold`, `lpk_busy`) or `v.shedding` (`pace_period() > 21.5`). Network meta + trailer resolver lookups still fire while the screensaver is up or the app is backgrounded.
- **Fix:** Guard `if (noir()) { if (!v.blocked && !v.shedding) noir_lookup(f); bgt_now(); }` at `btrailer.c:118`.

### S8. Reduce Motion gaps and hero copy fade duration (`M_TEXT`)
- **Category:** Fidelity to `SPEC.md` (`SPEC 1.5`, `SPEC 2`)
- **Where:** `src/ui/navpill.c:58, 148`, `src/core/app.c:703`, `src/screens/board.c:795-796, 885, 900`
- **Problem:**
  - Under Reduce Motion (`SPEC 1.5`: *"Every move becomes a 120 ms fade... The hero cuts instead of crossfading"*):
    - `navpill.c:148` still morph-scales the drawer from the pill rect to `416x1016` (just faster, in 120 ms) instead of fading it in place at `(dx, PY, DW, DH)`.
    - `navpill.c:58` still slides the drawer highlight vertically instead of snapping/crossfading.
    - `app.c:703` (`bg_show`) still crossfades the backdrop over 0.3 s instead of cutting (`bgFade` instant).
  - Outside Reduce Motion, `SPEC 2` sets `M_TEXT = 0.24f` (`EASE_CSS_EASEOUT`) for hero copy out and in, while `board.c:795-796` still uses Origin's `0.12f` (`EASE_CSS_EASEIN`) out and `0.20f` in.
- **Fix:** In `navpill.c:148`, when `ui_reduce_motion()`, hold `(x, w, h, r) = (dx, DW, DH, RAD_SHEET)` and fade opacity only; snap `N.hy` in `hl_to`. Wire `ui_reduce_motion()` cut into `bg_show()` (`app.c:703`, or track explicitly in slice B5), and return `M_TEXT` for `LY_NOIR` in `fade_out`/`fade_in` (`board.c:795-796`).

### S9. `nk_key_seen` 32-bit bitmask will silently drop Slice G1 keys, and placeholders remain purple-tinted
- **Category:** Fidelity to `SPEC.md` (`SPEC 0`, `SPEC 2`, `SPEC 7 G1`)
- **Where:** `src/ui/noirkit.c:112-118`, `src/ui/widgets.c:99, 172`
- **Problem:**
  1. `src/core/keys.h` already ends at `K_INFO = 23`. Slice G1 adds `K_0..K_9` (10) + `K_MIC` (1) = 34 key codes, overflowing `key_bit()`'s `key < 32` 32-bit `unsigned` mask (`noirkit.c:113`) and silently dropping `K_8`, `K_9`, `K_MIC`.
  2. `PH_SURF` (`RGB(0x1e, 0x1c, 0x27)`) and `PH_TINT` (`RGB(0xdc, 0xd8, 0xf2)`) in `widgets.c:99, 172` are still purple/lavender-tinted instead of `SPEC 2`'s neutral `C_SURF2` (`#16161A`).
- **Fix:** Change `seenMask` / `key_bit` in `noirkit.c:112-118` to `uint64_t` (`1ull << key`, `strtoull`, `%llx`). Update `PH_SURF` to `C_SURF2` and `PH_TINT` to neutral white (`RGB(235, 235, 235)`) in `widgets.c` (at least under `cardNoir`, or everywhere per A4).

### S10. Grown-card bottom scrim shows a harsh horizontal Mach band across bright backdrops
- **Category:** Visual quality (`SPEC 3.1`)
- **Where:** `src/screens/board_noir.inc:60`, `src/ui/widgets.c:318`
- **Problem:** In `noir-b3-grown.png`, the single-stop linear gradient `gfx_rrect_v(gx, cy + ch * 0.38f, w, ch * 0.62f, cr, BLACK_A(0), BLACK_A(204))` creates a visibly hard horizontal transition band across the white *Clayface* backdrop, and passes `r = cr` (`24`) to a rectangle starting mid-card (rounding its top corners too).
- **Fix:** Replace with a two-step ease-in scrim (matching `app.c:870`): e.g. `0 -> 64` over `0.42..0.70` (with `r = 0`, clipped by the existing `gfx_clip_push` or masked cleanly) and `64 -> 225` over `0.70..1.00`, giving a smooth curve and higher contrast behind the card's bottom text.

### S11. Tracked B1 spec deviations that should close before B6
- **Category:** Fidelity to `SPEC.md` (`SPEC 2`, `SPEC 3.1`)
- **Where:** `src/screens/board_noir.inc:61-64, 133`, `src/screens/board.c:819, 954`
- **Problem:**
  1. Hero description draws with `tracking = 0` instead of `T_BODY.track` (`0.5f`) because `desc_fit_w()` hardcodes `0`. Pass `tracking` into `desc_fit_w()`.
  2. `logo_fit()` caps logo width at `520` instead of `SPEC 3.1`'s `544` (`NR_LOGO_W`).
  3. If `homeScale != 100`, `nr_grown()` (`board_noir.inc:61-64`) scales `w`, `ch`, `in`, and `logo_fit` by `RK(r)` but does **not** scale `meta_draw_p` or fallback `text_draw` (`T_ROW.px`), risking text overflow at small scales (or lock Noir to 100% scale per `SPEC 0`: *"7 x 224 + 6 x 24 = 1712 fills the 104 px gutters exactly"*).

---

## 3. Nice to have

### N1. Trim transparent bottom padding on title logos so wide logos sit on `y = 264`
- **Where:** `src/screens/board.c:952-957` (`logo_fit`) / `src/ui/img.c`
- **Observation:** In `noir-b2-pill.png` (*Interstellar*) and `noir-b3-grown.png` (*Clayface*), the visible logo ink bottoms out at `y = 228` and `y = 221` (leaving a 65–72 px empty gap above the kicker, vs 34 px for *Breaking Bad* at `y = 259`), and repeats the same float inside the grown card. Trimming transparent PNG margins once at decode time for logos would lock every logo cleanly to `y = 264` and `fy - 10`.

### N2. Draw `nk_ring` outside `gfx_scale_push(1.03)` so the 4 px ring stays exact 4.00 px
- **Where:** `src/ui/noirkit.c:41, 45, 51-52`
- **Observation:** `nk_ring()` runs inside `gfx_scale_push(1.03)`, producing a `4.12 px` ring with asymmetric AA (`noir-b3-preview.png` top edge: `52, 248, 255, 255, 200` vs symmetric `21, 208, 255, 255, 206` unlifted in `noir-kit.png`). Popping scale first and ringing the lifted rect at exact `NX_RING_W = 4.0f` keeps pixel alignment razor-sharp (`SPEC 0`).

### N3. Lighter visual hierarchy inside the grown card's foot
- **Where:** `src/screens/board_noir.inc:64`
- **Observation:** In `noir-b3-grown.png`, the grown card repeats the exact `T_META` line including the bright yellow `IMDb` rectangle 160 px directly beneath the hero's identical line. Drawing the grown card's facts in `T_CAPTION` (`20 px`) without duplicating the yellow IMDb plate makes the hero clearly primary and the card footer secondary.

### N4. Minor Continue Watching card & kicker typography details
- **Where:** `src/ui/widgets.c:314-323`, `src/screens/board_noir.inc:114`
- **Observation:**
  - Add `&& cp->lbl[nl + 1] == ' '` in `widgets.c:315` before indexing `cp->lbl + nl + 2` (guards against a 1-byte OOB read if a long title truncates right after the first space).
  - Add `TEXT_TNUM` on `widgets.c:321` (`sub`, which holds `"S2 E4 · 23min left"`).
  - Align CW card text inset (`16`) and progress bar inset (`12`) — currently the progress bar extends 4 px left of the title in `noir-b1-home.png` and `noir-b2-pill.png` (`16` for both, or `12` with `20` text).
  - Kicker prints `"23MIN LEFT"` (`sb_fmt_runtime` omits a space before `min`); `SPEC 4.5` shows `"S2 E4 · 23 MIN LEFT"`.

### N5. Small edge-case cleanups
- `src/screens/board_noir.inc:44`: multiply `row_put` alpha by `r->a.v` (`A * fa * r->a.v`) so a closing row (e.g. clearing the last Continue Watching item) fades out cleanly as `r->hk` shrinks.
- `src/screens/board.c:2211-2213`: `board_origin()` uses un-grown `cw` (`224`) when opening Detail from a dwell-grown card (`597`).
- `src/ui/noirkit.c:74`: `btn_px()` uses `T_META.px` (`24`) for `h >= 72` instead of `T_LABEL.px` (`22`, `SPEC 2`); looks good at 10 ft, just worth noting in `SPEC.md` if kept.
- `src/ui/navpill.c:129`: `IT_FACE` -> `IT_SEARCH` distance is `IH + ITOP = 112 px` while the text-colour blend divides by `IH + IGAP = 96 px`, leaving a brief 16 px dead zone during the vertical glide.

### N6. Minor bake & lookup cleanups
- `src/core/app.c:813-815` & `src/ui/glass.c:69-70`: grain tiling loops emit ~64 / ~24 quads per bake; a `GL_REPEAT` texture wrap would emit 2 quads (bake-only, so zero per-frame impact).
- `src/ui/navpill.c:50`: `pill_w()` calls `text_width(T("Home"), ...)` 3–4 times per frame; easy to cache per `i18n_gen()`.
