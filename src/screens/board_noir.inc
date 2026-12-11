/* Nuvio Noir's Home (homeStyle 4, LY_NOIR; docs/design/SPEC.md 3.1). #included once by board.c, after its other
   layouts (it needs the board's own statics; a .c would be built twice by tools/build.sh). What it has:
   - the page: the focused row's title on y 518, the rows under it stacked down the screen, the ones above gone up and
     faded in the 40 px over 518; the page glides as the focus moves a row (M_GLIDE, a held key M_GLIDE_HELD);
   - its rows: titles at the 104 gutter, cards 24 apart, left-anchored (ui/strip.h: once a row has moved its focused
     card stands at the gutter), the focus noirkit's (a 4 px white ring outside the card, a 1.03 lift, one glare);
   - the hero's words at the gutter over the black (the picture is the backdrop's hero box, core/app.c BG_HERO): the
     title's art in a 544x160 box standing on y 264 (or its name), the kicker on 288, the facts on 326, three lines of
     its description from 372.
   The sizes are board.c's own geometry (card_w, row_h, step_of, row_x0...: their LY_NOIR lines and the NR_* numbers).
   Not here yet: the nav pill and drawer (slice B2), dwell growth and the in-card preview (B3), Top 10 (B4). */

static struct { Tween y; int base, set; } NR = { { 0 }, -1, 0 }; /* y: the page's scroll (the rows' heights above the one on 518) */
/* the row the page stands on: the focused one (the pointer holding it where it was) */
static int nr_base(Board *b) { int base = b->ptrHold ? b->holdRow : b->rowIdx; if (!row_on(b, base)) base = first_visible_row(b, base > 0 ? base : 0, 1); if (base < 0) base = first_visible_row(b, 0, 1); return base; }
/* the rows' heights above row i, as they are now (a row opening or closing among them: as far as it has) */
static float nr_cum(Board *b, int i) { float y = 0; for (int q = 0; q < i && q < b->n; q++) if (row_on(b, q)) y += row_h(&b->rows[q]); return y; }
static float nr_row_top(Board *b, int i) { return NX_ROWS_Y + nr_cum(b, i) - NR.y.v; }
static void nr_tick(Board *b, float dt) {
  int base = b->kind == 0 && ED.arr && NR.base >= 0 ? NR.base : nr_base(b), held = app_key_held(); float to = base >= 0 ? nr_cum(b, base) : 0; /* (Arrange rows: the page stays where it was under it) */
  if (!NR.set || LS.snap) { tween_set(&NR.y, to); NR.set = 1; }
  else if (base != NR.base) tween_to(&NR.y, to, held ? M_GLIDE_HELD : M_GLIDE, held ? EASE_OUT : EASE_ROW); /* a row down or up: one glide; a held key's steps quicker, each from where the last one is */
  else if (fabsf(NR.y.to - to) > 0.25f) { if (NR.y.on) tween_to(&NR.y, to, NR.y.dur / ANIM_SPEED - NR.y.t / ANIM_SPEED, NR.y.ease); else tween_set(&NR.y, to); } /* (a row above opening or closing: followed as it goes) */
  NR.base = base; tween_tick(&NR.y, dt); }
/* the page: every row from its place, the ones above the focused row fading out in the 40 px over its title */
static void nr_draw(Board *b, float A) {
  int vis = 0; float cum = 0; A *= 1 - 0.5f * navpill_dim(); /* (the drawer open: the rows at half) */
  for (int i = 0; i < b->n; i++) { if (!row_on(b, i)) continue; Row *r = &b->rows[i]; float h = row_h(r), y = NX_ROWS_Y + cum - NR.y.v; cum += h;
    float fa = y >= NX_ROWS_Y ? 1 : clampf((y - (NX_ROWS_Y - NR_FADE)) / NR_FADE, 0, 1);
    if (fa > 0.003f && y < SB_H) row_put(b, r, i, y, A * fa, vis++);
    else row_ahead(b, r, i); } }
/* a row: its title at the gutter, its cards from 46 under it, left-anchored; the focused card drawn last (its lift over
   its neighbours), noirkit's ring round it */
static void nr_row_draw(Board *b, Row *r, int ri, float y, int near, float rowA) {
  int rtl = app_rtl(), active = focusOn(b) && ri == b->rowIdx;
  float d = 0.04f + (ri < 3 ? ri : 3) * 0.06f, rx = app_revealing() ? 30 * (1 - ease_apply(EASE_WEB, app_reveal_x(d, 0.5f))) : 0, ra = ease_apply(EASE_CSS_EASE, app_reveal_x(d, 0.4f)) * rowA; /* (first launch: each row rises in, as Origin's) */
  if (ra <= 0.001f) return;
  if (!r->locAt && r->items.n && near) r->locAt = app_now();
  gfx_offset_push(nudge_x(&r->nudge), nudge_y(&r->nudge) + rx); if (ra < 1) gfx_opacity_push(ra);
  if (!ovNoTitle) text_draw(T(r->title), rtl ? SB_W - NX_GUTTER : NX_GUTTER, y, title_px(r), T_ROW.weight, C_TEXT1, T_ROW.track, SB_W - 2 * NX_GUTTER, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  float cy = y + cards_dy(r), step = step_of(r), off = r->off.v, cw = card_w(r), ch = card_h(r), x0 = row_x0(r), cr = badge(r) ? cw / 2 : RAD_CARD * RK(r);
  int i0, i1; strip_span(off, step, cw, x0, SB_W, r->items.n, &i0, &i1);
  prep_check(r); card_noir(1);
  if (r->ngone) { float gk = (float)((app_now() - r->goneAt) / 0.38); if (gk >= 1) { r->ngone = 0; free(r->gone); r->gone = NULL; } else { gk = ease_apply(EASE_CSS_EASEOUT, gk); float s = 0.86f + 0.14f * (1 - gk); /* the ones taken out: fading and shrinking where they stood */
    for (int g = 0; g < r->ngone; g++) { float gx = x0 + r->goneIdx[g] * step - r->goneOff; if (rtl) gx = SB_W - gx - cw; if (gx > SB_W || gx + cw < 0) continue;
      gfx_opacity_push(1 - gk); gfx_scale_push(s, s, gx + cw / 2, cy + ch / 2); card_at(r, &r->gone[g], NULL, gx, cy, cw, ch, 0, 0, 1); gfx_scale_pop(); gfx_opacity_pop(); } } }
  for (int i = i0; i <= i1; i++) {
    float x = x0 + i * step - off; if (rtl) x = SB_W - x - cw; float mfa; x = move_x(r, i, x, step, &mfa);
    int load = near && i >= r->col - 2 && i < r->col + 9;
    hit_add(x, cy, cw, ch, card_focus, NULL, ri, i);
    if (active && i == r->col) continue;
    if (mfa < 1) gfx_opacity_push(mfa);
    int hold; const CardPrep *cp = row_prep(r, i, load, &hold, NULL); unsigned long long k = nk_key(r, i);
    nk_focus_begin(k, 0, x, cy, cw, ch, cr); card_at(r, &r->items.items[i], cp, x, cy, cw, ch, !hold && (load || near), 0, 0); nk_focus_end(k, x, cy, cw, ch, cr, 1); /* (the one the focus just left settles back) */
    if (mfa < 1) gfx_opacity_pop(); }
  if (near) { row_prefetch(r, 0, i1 + 1, i1 + 6); row_prefetch(r, 1, i0 - 2, i0 - 1); }
  if ((active || (b->kind == 0 && ED.on && ri == b->rowIdx)) && r->col < r->items.n) { float x = x0 + r->col * step - off; if (rtl) x = SB_W - x - cw; x = move_x(r, r->col, x, step, NULL);
    int hold, rest = !active || ED.rest.v > 0.003f; const CardPrep *cp = row_prep(r, r->col, 1, &hold, NULL); unsigned long long k = nk_key(r, r->col); float hp = active ? app_hold_progress() : 0; /* (the studio open, or closing: Home's focus resting, its quiet ring) */
    nk_focus_begin(k, !rest, x, cy, cw, ch, cr); card_at(r, &r->items.items[r->col], cp, x, cy, cw, ch, 1, 1, 0); nk_focus_end(k, x, cy, cw, ch, cr, 1);
    if (rest) st_rest_ring(x, cy, cw, ch, cr, 1);
    if (hp > 0) hold_trace_draw(x, cy, cw, ch, cr, ease_apply(EASE_IN_OUT, hp)); }
  card_noir(0);
  if (ra < 1) gfx_opacity_pop(); gfx_offset_pop(); }
/* the kicker: why the title is there. An episode in Continue Watching or Upcoming: its number and time left; a
   catalog's title: its name (SPEC 4.5; the reasons of Taste's rows come with the row planner, slice C1) */
static const char *nr_kick(Board *b) {
  static char k[200]; static unsigned ver = ~0u; static unsigned lg; if (ver == b->viewVer && lg == i18n_gen()) return k; ver = b->viewVer; lg = i18n_gen();
  if (b->vEp[0] || b->vLeft[0]) { snprintf(k, sizeof k, "%s%s%s", b->vEp, b->vEp[0] && b->vLeft[0] ? "  \xc2\xb7  " : "", b->vLeft); text_upper(k, sizeof k); }
  else snprintf(k, sizeof k, "%s", b->kick);
  return k; }
/* the title's formats at the end of the facts line, only once warm sources know them (SPEC 3.1, 5.3): none yet.
   TODO(fmtfacts): slice A6's src/core/fmtfacts.c maps a stream to these chips (and D1's warm sources say which); a stub till then */
static int nr_chips(const Item *it, const char **label, NxInk *ink, NkChip *st, int max) { (void)it; (void)label; (void)ink; (void)st; (void)max; return 0; }
/* the hero's words, at the gutter (a in: the hero's fade with the page's) */
static void nr_hero_draw(Board *b, float a, float ry) {
  HeroView *v = &b->view; HeroLay *hl = hero_lay(b); int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float x = rtl ? SB_W - NX_GUTTER : NX_GUTTER;
  gfx_opacity_push(a); gfx_offset_push(0, ry);
  { float lw, lh; GLuint lt; int hasLogo = logo_fit(v->logo, NR_LOGO_W, NR_LOGO_H, &lw, &lh, &lt); float la, na; hx_step(0, v->id, hasLogo, !v->wait, &la, &na); /* (the name and the art crossfade) */
    int nl = hl->lyName > 0 ? hl->lyName : 1; float ny = NR_LOGO_FOOT - nl * T_HERO.lh; /* (the name stands on the box's foot too) */
    if (hasLogo) { if (na > 0.003f) { gfx_opacity_push(na); text_draw_wrapped(v->name, x, ny, NR_DESC_W, 2, T_HERO.px, T_HERO.weight, C_TEXT1, T_HERO.track, al, T_HERO.lh); gfx_opacity_pop(); }
      char sk[80]; snprintf(sk, sizeof sk, "logo:%s", v->id); sx_image(sk, lt, rtl ? x - lw : x, NR_LOGO_FOOT - lh, lw, lh, 0, WHITE_A((int)(255 * b->logoIn.v * la)), 0, 0, 1, 1); }
    else if (!v->wait) { gfx_opacity_push(na); sx_text_wrapped(hero_key(b), v->name, x, ny, NR_DESC_W, 2, T_HERO.px, T_HERO.weight, C_TEXT1, T_HERO.track, al, T_HERO.lh); gfx_opacity_pop(); } } /* (its art on its way: the name waits unseen) */
  nk_kicker(nr_kick(b), x, NR_KICK_Y, NR_DESC_W, C_TEXT1, al);
  float mw = meta_draw_p(&hl->mpL, x, NR_META_Y, C_TEXT2, al);
  { const char *lab[6]; NxInk ink[6]; NkChip cs[6]; int nc = nr_chips(&b->viewIt, lab, ink, cs, 6); float h = 32, cx = rtl ? x - mw - SP_16 : x + mw + SP_16, cyy = NR_META_Y + (text_line_height(T_META.px) - h) / 2;
    for (int i = 0; i < nc; i++) { float w = nk_chip_w(lab[i], h); if (rtl) cx -= w; nk_chip(cx, cyy, h, lab[i], ink[i], cs[i], 1); cx += rtl ? -SP_8 : w + SP_8; } }
  if (v->desc[0] && !hero_live(&b->viewIt)) { int n; const char *d = desc_fit(v->desc, NR_DESC_W, NR_DESC_N, T_BODY.px, &n); if (n > 0) text_draw_wrapped(d, x, NR_DESC_Y, NR_DESC_W, n, T_BODY.px, T_BODY.weight, WHITE_A(219), 0, al, T_BODY.lh); } /* (86% white; measured without T_BODY's tracking, as desc_fit measures) */
  gfx_offset_pop(); gfx_opacity_pop(); }
/* Back on Home: first to row 1, card 1 (its scroll back to the start), then Origin's own (0: the bar, the exit prompt) */
static int nr_back(Board *b) {
  if (topNav.active) return 0; /* (the pill: the exit question, core/app.c) */
  int n = first_visible_row(b, 0, 1); if (n < 0) return 0; Row *t = &b->rows[n]; if (b->rowIdx == n && t->col <= 0) return 0;
  b->rowIdx = n; t->col = 0; slide_row(t); hero_soon(b, hs_ms(b)); return 1; }
