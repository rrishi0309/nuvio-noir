# Response to Gemini's review of the Noir Home

**Review:** `docs/reviews/noir-home-review-by-gemini.md` (reviewed `5b68428`, slices A1–A5 and B1–B3)
**Response by:** the implementation agent, on branch `synaptic/noir-home-row-planner`
**Rule followed:** every finding was checked against the code (and, where it's about pixels, against a fresh Mac
shot) before it was fixed or rejected. The spec's decisions stand; nothing here redesigns them.

## Must fix

| # | Verdict | Commit | What was found and done |
|---|---|---|---|
| M1 | **Fixed** | `5974e4a` | Confirmed. `row_prefetch` and `first_cards` asked for every poster at radius 14, but Noir draws at 24, and the shaped cache keys on the radius, so each poster was decoded twice. Both now use `card_rad(r)`. The other `img_get_shaped` callers on Noir's paths are fine: the hero and the grown card use `img_get`, and the live badges aren't shaped. |
| M2 | **Fixed** | `9b805cc` | Confirmed, but smaller than claimed: at y 100, x ≤ 537 measured 0 and x ≥ 538 measured 1–3 (not 5–7). The grain now stops at the bottom feather's foot and fades back to black over 32 px at the box's black left edge and its foot. Measured after the fix: 0 up to x 543, 1 from x 544; 0 at the foot from y 558. |
| M3 | **Fixed** (numbers changed) | `9b805cc` | Confirmed by arithmetic: on white art the old stops left #666 at x 800 and #9E9E9E at x 910 behind the description (about 2:1), and the card tops (y 564) stood on the picture at alpha 0.19. The left feather is now 1 / .94 / .78 / .36 / 0 (Gemini's second suggestion), so x 910 keeps about 4:1 on white art. The bottom feather runs from y 400 to 560, with black below it, so the row stands on black as the spec's drawing shows. `NR_DESC_W` is unchanged. **This deviates from the spec's quoted stops**; the comment at `app.c` `hbL` says why. |
| M4 | **Rejected** | — | Not reproduced. In `noir-b1-scrolled.png` the "p" of "Popular · Movies" ends at y 550, and the lifted ring starts at y 554–555; rows 551–553 measured 0. The 1.03 lift about the centre moves a 336 px card's top by 5.04 px (564 → 559), and the 4 px ring outside it reaches 555, which is still clear of the descender. `NR_TITLE_DY` and `NX_ROWS_Y` stay as the spec sets them. |
| M5 | **Fixed** | `70d56b7` | Confirmed by reading the code: the pointer can rest on the sixth card, or on a card in a row peeking at the foot, and grow it off the screen. Its preview then asked the video plane for a rect partly outside the screen. `nr_grow_ok` now lets a card grow only if the grown, lifted card stays on the screen. `nr_card_at` is shared with `nr_trailer_rect`. |
| M6 | **Fixed** | `70d56b7` | Confirmed by reading the code: `navpill_open` → `sglass_bake` → `app_draw_under` draws the grown card with its hole, so the hole was baked into the glass. The card menu's bake had the same problem. `app.c` now reports when it's drawing for a sheet's glass (`app_drawing_under`), and the grown card then draws its picture with no hole. `gfx.c` and `glass.c` aren't in this slice's files, so the check lives in `app.c`. |
| M7 | **Fixed, except certification (deferred)** | `74dd88e` | Confirmed. Noir's hero facts now carry the title's first two genres (TMDB's, in the app's language, when it has them; otherwise the details' own, through `T`). `meta_prep_noir` draws the whole line at weight 500 with no tracking: the rating's number in `C_TEXT1`, the rest in `C_TEXT2`, nothing in #FFF. The grown card shows the genres only when they fit. **Certification is deferred**: `rating.c` only has a network-backed async getter and isn't in this slice's files. A cached, synchronous getter there is the clean way to add it. |

## Should fix

| # | Verdict | Commit | Note |
|---|---|---|---|
| S1 | **Later** | — | Letterbox bars and the Mac hole's UVs. The bars depend on real trailers on the C6's plane, and the Mac half is `video_mac_av.m`, which isn't in this slice's files. Check both on the TV. |
| S2.1 | **Later** | — | Drawer tint: the tint lives in `glass.c` (not this slice's). It also wants a look on the panel, not a guess. |
| S2.2 | **Fixed** | `439fe99` | A 1 px `C_LINE` hairline all round the drawer. |
| S2.3 | **Fixed** | `439fe99` | The hero's words fade out while the drawer is open. The picture stays, and the rows stay at 50% as SPEC 3.1 says. |
| S2.4 | **Fixed** | `439fe99` | The face's name now starts at `ix + 82`. |
| S2.5 | **Later** | — | A divider between the face and Search isn't in the spec; it's a design call. |
| S2.6 | **Fixed** | `439fe99` | The nudge moves the focused item's icon and words with the fill. |
| S3 | **Fixed** | `24944b6` | Cards past the gutter fade over one step (`nr_edge`, like Unfold's `uf_edge`). |
| S4.1 | **Later** | — | The opaque clear while a preview plays needs checking on the C6: how webOS composites the hole and the plane is the whole point, and the Mac can't show it. The early pause in `h_hide` belongs with it. |
| S4.2 | **Fixed** | `439fe99` | The drawer's shadow uses `gfx_shadow_under`. |
| S4.3 | **Fixed** | `24944b6` | noirkit's lift shadow uses `gfx_shadow_under`. The shadow itself stays: it's part of A3's focus and isn't removed here. |
| S5 | **Fixed** | `439fe99` | The pill's focus tween lives in navpill's state and is ticked once a frame. |
| S6 | **Fixed** | `24944b6` | Coming back to Home, the hero shows at once (`!b->fastBg`). The dwell counts from the last key other than OK (`app_trailer_idle`). |
| S7 | **Fixed** | `24944b6` | Noir's lookup is skipped while the view is blocked or frames run late. |
| S8 | **Fixed** | `ff25f2a` | Done in B5. Under Reduce Motion the drawer fades in place, the highlight snaps, the backdrop cuts and Home's scroll snaps. Noir's hero fades use `M_TEXT`. |
| S9 | **Fixed** | `24944b6` | The key mask is 64-bit (the saved hex reads the same). Noir's placeholders use `C_SURF2` and a neutral light. Origin keeps its own. |
| S10 | **Fixed** | `24944b6` | Two eased steps, square ends (the page under the card's corners is black). |
| S11.1 | **Later** | — | Tracking on the hero's description: `desc_fit` measures without it, and changing that changes every layout's line breaks. It wants its own small change with before/after shots. |
| S11.2 | **Later** | — | The logo box is 544 in the spec; `logo_fit` is shared with Origin's layouts at 520. Change it with N1's trim. |
| S11.3 | **Later** | — | The grown card's text at Home sizes other than 100%. Before B6, either scale it with `RK(r)` or lock Noir to 100% (SPEC 0's arithmetic assumes 100%). |

## Nice to have

| # | Verdict | Note |
|---|---|---|
| N1 | Later | Trim the transparent margins of logos once at decode (`img.c`), with S11.2. |
| N2 | Later | Drawing the ring outside the lift's scale changes noirkit's focus for every screen; it needs its own shot comparison. |
| N3 | Later | A design call on the grown card's foot, not a defect. |
| N4 | **Fixed** (2 of 4) | `24944b6`: the read past a cut label and `TEXT_TNUM` on the time left. **Rejected:** the bar's 12 px inset is the spec's ("a 4 px bar inset 12"). **Later:** "23MIN LEFT" comes from `sb_fmt_runtime` in `stremio.c`, which isn't in this slice's files. |
| N5 | 1 fixed, 1 rejected, 2 later | **Rejected:** `row_put` already multiplies by `r->a.v`. **Fixed** (`439fe99`): the face-to-Search ink blend. **Later:** `board_origin` from a grown card, and `btn_px` at `h >= 72`. |
| N6 | 1 fixed, 1 later | **Fixed** (`439fe99`): the pill's width is measured once per language. **Later:** `GL_REPEAT` grain, which only affects the bake. |
