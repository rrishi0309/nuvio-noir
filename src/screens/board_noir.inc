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
   - dwell (B3): a poster the focus rests on grows to 16:9 at its own height after DWELL_EXPAND (its backdrop, its
     title's art and a line of facts), the cards after it making way; its trailer, looked up at DWELL_LOOKUP and loaded
     at DWELL_LOAD (screens/btrailer.c, muted), shows through it once steady. Any key folds it back.
   The pill and drawer over it are ui/navpill.c. Not here yet: Top 10 (B4). */

static struct { Tween y; int base, set; Tween g; int gr, gc; char gid[SB_ID]; } NR = { { 0 }, -1, 0, { 0 }, -1, -1, "" }; /* y: the page's scroll (the rows' heights above the one on 518); g: the dwelled poster grown, 0..1 (row gr, card gc, its title gid) */
/* the row the page stands on: the focused one (the pointer holding it where it was) */
static int nr_base(Board *b) { int base = b->ptrHold ? b->holdRow : b->rowIdx; if (!row_on(b, base)) base = first_visible_row(b, base > 0 ? base : 0, 1); if (base < 0) base = first_visible_row(b, 0, 1); return base; }
/* the rows' heights above row i, as they are now (a row opening or closing among them: as far as it has) */
static float nr_cum(Board *b, int i) { float y = 0; for (int q = 0; q < i && q < b->n; q++) if (row_on(b, q)) y += row_h(&b->rows[q]); return y; }
/* the focused card where it comes to rest: its leading edge (mirrored right to left) and its top */
static void nr_card_at(Board *b, const Row *r, float *x, float *top) { float cw = card_w(r), cx = row_x0(r) + r->col * step_of(r) - r->off.to; if (app_rtl()) cx = SB_W - cx - cw;
  *x = cx; *top = NX_ROWS_Y + nr_cum(b, b->rowIdx) - NR.y.to + cards_dy(r); }
/* the focused card may grow (SPEC 3.1, Dwell): a row of posters on Noir's Home, the focus in it, nothing over the page,
   Reduce Motion off (never Continue Watching: its 16:9 cards are wide already, a trailer there could spoil); and only
   where the grown card stays on the screen (the pointer can rest on the sixth card, or on a row peeking at the foot:
   none grows there, and the TV's plane is never asked to sit off the screen) */
static int nr_grow_ok(Board *b) {
  if (b->kind != 0 || style_shown() != LY_NOIR || !focusOn(b) || ui_reduce_motion() || app_overlay || navpill_dim() > 0.001f || b->rowIdx < 0 || b->rowIdx >= b->n) return 0;
  const Row *r = &b->rows[b->rowIdx]; if (!tr_can(r) || WIDE(r) || badge(r) || r->col < 0 || r->col >= r->items.n) return 0;
  float x, top, GW = NX_DWELL_W * RK(r), cw = card_w(r), ch = card_h(r), s = 1 + NX_LIFT; nr_card_at(b, r, &x, &top); float gx = app_rtl() ? x + cw - GW : x;
  return gx - GW * (s - 1) / 2 >= 0 && gx + GW * (s + 1) / 2 <= SB_W && top - ch * (s - 1) / 2 >= 0 && top + ch * (s + 1) / 2 <= SB_H; }
static float nr_row_top(Board *b, int i) { return NX_ROWS_Y + nr_cum(b, i) - NR.y.v; }
static void nr_tick(Board *b, float dt) {
  int base = b->kind == 0 && ED.arr && NR.base >= 0 ? NR.base : nr_base(b), held = app_key_held(); float to = base >= 0 ? nr_cum(b, base) : 0; /* (Arrange rows: the page stays where it was under it) */
  if (!NR.set || LS.snap || ui_reduce_motion()) { tween_set(&NR.y, to); NR.set = 1; } /* (Reduce Motion: the page moves at once, SPEC 1.5) */
  else if (base != NR.base) tween_to(&NR.y, to, held ? M_GLIDE_HELD : M_GLIDE, held ? EASE_OUT : EASE_ROW); /* a row down or up: one glide; a held key's steps quicker, each from where the last one is */
  else if (fabsf(NR.y.to - to) > 0.25f) { if (NR.y.on) tween_to(&NR.y, to, NR.y.dur / ANIM_SPEED - NR.y.t / ANIM_SPEED, NR.y.ease); else tween_set(&NR.y, to); } /* (a row above opening or closing: followed as it goes) */
  NR.base = base; tween_tick(&NR.y, dt); if (b->kind == 0) nr_top10_tick(b);
  /* dwell: resting DWELL_EXPAND on a poster, it grows (M_EXPAND); any key (the idle from 0), it folds back where it is */
  { int want = nr_grow_ok(b) && app_trailer_idle() >= DWELL_EXPAND && !LS.snap; /* (OK held for the card's menu: it stays grown under the trace) */
    if (want && NR.g.to < 0.5f) { Row *r = &b->rows[b->rowIdx]; NR.gr = b->rowIdx; NR.gc = r->col; snprintf(NR.gid, sizeof NR.gid, "%s", r->items.items[r->col].id); tween_to(&NR.g, 1, M_EXPAND, EASE_EMPH); }
    else if (!want && NR.g.to > 0.5f) tween_to(&NR.g, 0, M_EXPAND, EASE_EMPH);
    if (LS.snap) tween_set(&NR.g, 0);
    tween_tick(&NR.g, dt); } }
/* the page: every row from its place, the ones above the focused row fading out in the 40 px over its title */
static void nr_draw(Board *b, float A) {
  int vis = 0; float cum = 0; A *= 1 - 0.5f * navpill_dim(); /* (the drawer open: the rows at half) */
  for (int i = 0; i < b->n; i++) { if (!row_on(b, i)) continue; Row *r = &b->rows[i]; float h = row_h(r), y = NX_ROWS_Y + cum - NR.y.v; cum += h;
    float fa = y >= NX_ROWS_Y ? 1 : clampf((y - (NX_ROWS_Y - NR_FADE)) / NR_FADE, 0, 1);
    if (fa > 0.003f && y < SB_H) row_put(b, r, i, y, A * fa, vis++);
    else row_ahead(b, r, i); } }
/* the poster grown to 16:9 at its own height (x: the poster's place): its backdrop uncovered from the reading side as it
   grows (cut as the full card's, so nothing zooms), the poster fading off it, the title's art (max 360x110) and a line of
   facts at its foot, inset 24. Its trailer, placed at this rect (nr_trailer_rect), shows through a hole once steady; the
   words stay over it on their shade. Folding back, the picture goes at once (it can't follow a moving card) */
static void nr_grown(Board *b, Row *r, int i, float x, float cy, float cw, float ch, float cr, float g, int focused) {
  const Item *it = &r->items.items[i]; int rtl = app_rtl(), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT; float GW = NX_DWELL_W * RK(r), w = cw + (GW - cw) * g, gx = rtl ? x + cw - w : x, in = 24 * RK(r);
  unsigned long long k = nk_key(r, i); nk_focus_begin(k, focused, gx, cy, w, ch, cr);
  gfx_rrect(gx, cy, w, ch, cr, C_SURF2);
  char u[512]; float asp = 0; const char *bu = sb_bg_mid(it, u, sizeof u); GLuint t = bu && *bu ? img_get(bu, (int)GW, (int)ch, &asp) : 0;
  if (t && asp > 0) { float u0, v0, u1, v1, f = w / GW; img_cover_uv(asp, GW / ch, 0, &u0, &v0, &u1, &v1); if (rtl) u0 = u1 - (u1 - u0) * f; else u1 = u0 + (u1 - u0) * f; gfx_image(t, gx, cy, w, ch, cr, WHITE_A(255), u0, v0, u1, v1); }
  { float pa = t ? 1 - g : 1; if (pa > 0.003f) { int hold; const CardPrep *cp = row_prep(r, i, 1, &hold, NULL); if (pa < 1) gfx_opacity_push(pa); card_at(r, it, cp, x, cy, cw, ch, 1, focused, 0); if (pa < 1) gfx_opacity_pop(); } } /* (no backdrop yet: the poster stays, the rest the card's grey) */
  { float tk = NR.g.to > 0.5f && g >= 0.999f ? btr_card_k(it->id) : 0; if (tk > 0.001f && !app_drawing_under()) gfx_hole(gx, cy, w, ch, cr, tk); } /* (a sheet's glass baking the page: the card's picture, never a hole in its glass) */
  float ca = clampf((g - 0.55f) / 0.45f, 0, 1);
  if (ca > 0.003f) { gfx_opacity_push(ca); gfx_clip_push(gx, cy, w, ch);
    gfx_rrect_v(gx, cy + ch * 0.42f, w, ch * 0.28f, 0, BLACK_A(0), BLACK_A(64)); gfx_rrect_v(gx, cy + ch * 0.70f, w, ch * 0.30f + 1, 0, BLACK_A(64), BLACK_A(225)); /* (the words' shade, over the picture or the trailer: two steps, eased, never a band; square, the page under its corners is black) */
    float tx = rtl ? gx + w - in : gx + in, fy = cy + ch - in - text_line_height(T_META.px); HeroView *v = &b->view; int same = !strcmp(v->id, it->id); /* (the hero has its art and facts by now: the same title) */
    float lw, lh; GLuint lt; if (same && logo_fit(v->logo, 360 * RK(r), 110 * RK(r), &lw, &lh, &lt)) gfx_image(lt, rtl ? tx - lw : tx, fy - 10 - lh, lw, lh, 0, WHITE_A(255), 0, 0, 1, 1);
    else text_draw(it->name, tx, fy - 10 - text_line_height(T_ROW.px), T_ROW.px, 700, C_TEXT1, 0, w - 2 * in, al);
    if (same) { HeroLay *hl = hero_lay(b); meta_draw_p(hl->mpL.w <= GW - 2 * in ? &hl->mpL : &hl->mpS, tx, fy, C_TEXT2, al); } /* (the genres when they fit the grown card) */
    gfx_clip_pop(); gfx_opacity_pop(); }
  nk_focus_end(k, gx, cy, w, ch, cr, 1); }
/* where the preview plays: the dwelled poster as it stands grown, its lift included (none before it grows) */
static int nr_trailer_rect(Board *b, float *x, float *y, float *w, float *h) {
  if (NR.g.to < 0.5f || !nr_grow_ok(b) || NR.gr != b->rowIdx) return 0; Row *r = &b->rows[b->rowIdx]; if (NR.gc != r->col) return 0;
  float cx, top, cw = card_w(r), ch = card_h(r), GW = NX_DWELL_W * RK(r), s = 1 + ui_motion_zoom(NX_LIFT); nr_card_at(b, r, &cx, &top); float gx = app_rtl() ? cx + cw - GW : cx;
  *w = GW * s; *h = ch * s; *x = gx + GW / 2 - *w / 2; *y = top + ch / 2 - *h / 2; return 1; }
/* a row: its title at the gutter, its cards from 46 under it, left-anchored; the focused card drawn last (its lift over
   its neighbours), noirkit's ring round it */
/* a card whose leading edge (x, before mirroring; a Top 10's numeral) has gone past the gutter fades out over a step: the
   104 px spine the hero, the titles and the focus share stays clean, never a cut sliver at the screen's edge (as Unfold's
   uf_edge) */
static float nr_edge(const Row *r, float x, float step) { if (r->t10) x -= NR_T10_LEAD * RK(r); return x >= NX_GUTTER - 0.5f ? 1 : 1 - sstep(0.05f, 0.85f, (NX_GUTTER - x) / step); }

/* ---- Top 10 Films and Series Today (SPEC 3.1, 4.1): TMDB's trending titles of the day (core/tmdb.h tmdb_top10), each
   poster with its place's numeral under its left 40 px. A Not-for-me title is left out; the others keep their true
   numbers. A row fills when its list comes; a list that changes later shows on the next Home entry (what is on screen
   never moves). Never deduplicated against the other rows ---- */
static int nr_top10_on(void) { return home_style() == LY_NOIR && strcmp(store_get("noirTop10", "true"), "false") && tmdb_top10_offered(); }
static void nr_top10_fill(Board *b, Row *r) {
  (void)b; if (!r->t10) return; int tv = r->t10 == 2, k = 0; TmdbTop t[10]; int n = tmdb_top10(tv, t, 10); Item *its = calloc(10, sizeof(Item)); if (!its) return;
  for (int i = 0; i < n && k < 10; i++) { if (taste_hidden(t[i].imdb)) continue; Item *it = &its[k]; snprintf(it->id, sizeof it->id, "%s", t[i].imdb); snprintf(it->type, sizeof it->type, "%s", tv ? "series" : "movie");
    snprintf(it->name, sizeof it->name, "%s", t[i].name); snprintf(it->poster, sizeof it->poster, "%s", t[i].poster); snprintf(it->background, sizeof it->background, "%s", t[i].bg);
    snprintf(it->description, sizeof it->description, "%s", t[i].desc); if (t[i].year) snprintf(it->metaLine, sizeof it->metaLine, "%d", t[i].year); r->t10rank[k++] = (unsigned char)t[i].rank; }
  if (!k) { free(its); return; }
  row_clear(r); r->items.items = its; r->items.n = r->items.total = k; r->answered = 1; r->hidden = 0; r->locAt = 0; if (r->col >= k) r->col = k - 1;
  if (cur() == b) slide_row(r); }
/* the empty Top 10 rows filled once their list is in */
static void nr_top10_tick(Board *b) { static unsigned seen; unsigned g = tmdb_top10_gen(); if (g == seen) return; seen = g;
  for (int i = 0; i < b->n; i++) if (b->rows[i].t10 && !b->rows[i].items.n) nr_top10_fill(b, &b->rows[i]); }
/* the numerals 1-10: 300 tall (Inter 800 at 412), black with a 3 px C_TEXT3 outline, baked once side by side into one
   target (the outline is 16 passes: never drawn per frame; one texture: a row's numerals one batch), once all ten lines
   are rasterised. Inter's digits are 140-250 wide at that height and the 10 420, against the 168 the row leaves (the 128
   before the poster and the 40 under it): they are drawn condensed, 1-9 by one factor (the 4 fits), the 10 tighter */
#define NUM_PX 412
#define NUM_H 305.0f  /* a digit's height at NUM_PX (Inter's round ones overshoot its 300) */
#define NUM_PAD 6.0f
#define NUM_ROOM 160.0f
static struct { GfxTarget t; float x[10], w[10], h, W; int st; } NUM; /* x, w: each numeral's cell in the strip (layout units); W its width */
static int nr_num_ready(void) {
  if (NUM.st) return NUM.st > 0; const SbLine *L[10]; char s[10][4]; int miss = 0;
  for (int i = 0; i < 10; i++) { snprintf(s[i], sizeof s[i], "%d", i + 1); L[i] = text_line(s[i], NUM_PX, 800, i == 9 ? -28 : 0, 0); miss += !L[i]; } if (miss) return 0; /* (a line not rasterised yet: the next frame) */
  float wide = text_width("4", NUM_PX, 800, 0), sx[10], ss = gfx_scale(), X = 0;
  for (int i = 0; i < 10; i++) { sx[i] = fminf(1, NUM_ROOM / (i == 9 ? L[i]->width : wide)); NUM.x[i] = X; NUM.w[i] = L[i]->width * sx[i] + 2 * NUM_PAD; X += NUM.w[i] + 2; }
  if (!gfx_target_create(&NUM.t, (int)ceilf(X * ss), (int)ceilf((NUM_H + 2 * NUM_PAD) * ss))) { NUM.st = -1; return 0; }
  NUM.W = NUM.t.w / ss; NUM.h = NUM.t.h / ss; float k = SB_W / NUM.W; gfx_target_begin(&NUM.t, 0); text_flags_on(0); /* (the target's whole width is the layout's: drawn at the screen's own pixels) */
  for (int i = 0; i < 10; i++) { float ty = NUM_PAD - (L[i]->baseline - NUM_H), tr = i == 9 ? -28 : 0, x = NUM_PAD / sx[i]; gfx_scale_push(k * sx[i], k, 0, 0); gfx_offset_push(NUM.x[i] / sx[i], 0); /* (condensed by sx, from its cell's start) */
    for (int a = 0; a < 16; a++) { float an = a * 3.14159265f / 8; text_draw(s[i], x + 3 * cosf(an) / sx[i], ty + 3 * sinf(an), NUM_PX, 800, C_TEXT3, tr, 0, ALIGN_LEFT); }
    text_draw(s[i], x, ty, NUM_PX, 800, RGB(0, 0, 0), tr, 0, ALIGN_LEFT); gfx_offset_pop(); gfx_scale_pop(); }
  text_flags_on(1); gfx_target_end(); NUM.st = 1; return 1; }
/* a Top 10 card's numeral, its digits' foot on the poster's and its last 40 px under it (right to left: mirrored) */
static void nr_numeral(const Row *r, int i, float x, float cy, float cw, float ch, float a) {
  int rank = i < 16 && r->t10rank[i] ? r->t10rank[i] : i + 1; if (a <= 0.003f || rank < 1 || rank > 10 || !nr_num_ready()) return; float k = RK(r), w = NUM.w[rank - 1] * k, h = NUM.h * k;
  float nx = app_rtl() ? x + cw - (40 + NUM_PAD) * k : x + 40 * k - w + NUM_PAD * k, u0 = NUM.x[rank - 1] / NUM.W, u1 = (NUM.x[rank - 1] + NUM.w[rank - 1]) / NUM.W;
  gfx_image(NUM.t.tex, nx, cy + ch - h + NUM_PAD * k, w, h, 0, WHITE_A((int)(255 * a)), u0, 1, u1, 0); }
/* "Resume" on a Top 10 poster that is in Continue Watching too */
static void nr_t10_tag(Board *b, const Row *r, int i, float x, float cy, float cw) {
  const char *id = r->items.items[i].id; int in = 0; for (int q = 0; q < b->n && !in; q++) { const Row *c = &b->rows[q]; if (strcmp(c->key, "cw")) continue; for (int j = 0; j < c->items.n && !in; j++) in = !strcmp(c->items.items[j].id, id); }
  if (!in) return; float k = RK(r), h = 32 * k, w = nk_chip_w(T("Resume"), h); nk_chip(app_rtl() ? x + cw - 12 * k - w : x + 12 * k, cy + 12 * k, h, T("Resume"), INK_NEUTRAL, NK_EXACT, 1); }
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
  float g = NR.g.v, dx = 0; int gi = -1; /* a poster grown (or folding back): the cards after it make way */
  if (ri == NR.gr && g > 0.001f && NR.gc >= 0 && NR.gc < r->items.n && !strcmp(r->items.items[NR.gc].id, NR.gid)) { gi = NR.gc; dx = (NX_DWELL_W * RK(r) - cw) * g; }
  if (r->t10) for (int i = i0; i <= i1 + 1 && i < r->items.n; i++) { float x = x0 + i * step - off, ea = nr_edge(r, x, step); if (rtl) x = SB_W - x - cw; float mfa; x = move_x(r, i, x, step, &mfa); if (gi >= 0 && i > gi) x += rtl ? -dx : dx; nr_numeral(r, i, x, cy, cw, ch, ea * mfa); } /* (the numerals first: each poster over its own) */
  for (int i = i0; i <= i1; i++) {
    float x = x0 + i * step - off, ea = nr_edge(r, x, step); if (rtl) x = SB_W - x - cw; float mfa; x = move_x(r, i, x, step, &mfa); if (gi >= 0 && i > gi) x += rtl ? -dx : dx;
    int load = near && i >= r->col - 2 && i < r->col + 9, fo = (active && i == r->col) || i == gi;
    if (!fo && ea <= 0.003f) continue; /* (gone past the gutter: neither drawn nor pointed at) */
    if (i == gi) hit_add(rtl ? x - dx : x, cy, cw + dx, ch, card_focus, NULL, ri, i); else hit_add(x, cy, cw, ch, card_focus, NULL, ri, i);
    if (fo) continue;
    mfa *= ea; if (mfa < 1) gfx_opacity_push(mfa);
    int hold; const CardPrep *cp = row_prep(r, i, load, &hold, NULL); unsigned long long k = nk_key(r, i);
    nk_focus_begin(k, 0, x, cy, cw, ch, cr); card_at(r, &r->items.items[i], cp, x, cy, cw, ch, !hold && (load || near), 0, 0); if (r->t10) nr_t10_tag(b, r, i, x, cy, cw); nk_focus_end(k, x, cy, cw, ch, cr, 1); /* (the one the focus just left settles back) */
    if (mfa < 1) gfx_opacity_pop(); }
  if (near) { row_prefetch(r, 0, i1 + 1, i1 + 6); row_prefetch(r, 1, i0 - 2, i0 - 1); }
  int focusRow = (active || (b->kind == 0 && ED.on && ri == b->rowIdx)) && r->col < r->items.n;
  if (gi >= 0 && !(focusRow && r->col == gi)) { float x = x0 + gi * step - off, ea = nr_edge(r, x, step); if (rtl) x = SB_W - x - cw; /* (the focus moved on: it folds back under it) */
    if (ea > 0.003f) { if (ea < 1) gfx_opacity_push(ea); nr_grown(b, r, gi, move_x(r, gi, x, step, NULL), cy, cw, ch, cr, g, 0); if (ea < 1) gfx_opacity_pop(); } }
  if (focusRow) { float x = x0 + r->col * step - off; if (rtl) x = SB_W - x - cw; x = move_x(r, r->col, x, step, NULL); if (gi >= 0 && r->col > gi) x += rtl ? -dx : dx;
    int hold, rest = !active || ED.rest.v > 0.003f; const CardPrep *cp = row_prep(r, r->col, 1, &hold, NULL); unsigned long long k = nk_key(r, r->col); float hp = active ? app_hold_progress() : 0; /* (the studio open, or closing: Home's focus resting, its quiet ring) */
    if (r->col == gi) { nr_grown(b, r, gi, x, cy, cw, ch, cr, g, !rest); if (rtl) x -= dx; cw += dx; } /* (the trace and rings below go round it as it stands) */
    else { nk_focus_begin(k, !rest, x, cy, cw, ch, cr); card_at(r, &r->items.items[r->col], cp, x, cy, cw, ch, 1, 1, 0); if (r->t10) nr_t10_tag(b, r, r->col, x, cy, cw); nk_focus_end(k, x, cy, cw, ch, cr, 1); }
    if (rest) st_rest_ring(x, cy, cw, ch, cr, 1);
    if (hp > 0) hold_trace_draw(x, cy, cw, ch, cr, ease_apply(EASE_IN_OUT, hp)); }
  card_noir(0);
  if (ra < 1) gfx_opacity_pop(); gfx_offset_pop(); }
/* the kicker: why the title is there. An episode in Continue Watching or Upcoming: its number and time left; a
   catalog's title: its name (SPEC 4.5; the reasons of Taste's rows come with the row planner, slice C1) */
static const char *nr_kick(Board *b) {
  static char k[200]; static unsigned ver = ~0u, lg, ser; if (ver == b->viewVer && lg == i18n_gen() && ser == store_serial()) return k; ver = b->viewVer; lg = i18n_gen(); ser = store_serial();
  if (!strcmp(store_get("noirWhy", "true"), "false")) { k[0] = 0; return k; } /* (Home Studio's Show why off: none, the facts line stays) */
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
