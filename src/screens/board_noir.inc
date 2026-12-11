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
  const Row *r = &b->rows[b->rowIdx]; if (!tr_can(r) || WIDE(r) || badge(r) || r->col < 0 || r->col >= r->items.n || nr_is_notnow(&r->items.items[r->col])) return 0;
  float x, top, GW = NX_DWELL_W * RK(r), cw = card_w(r), ch = card_h(r), s = 1 + NX_LIFT; nr_card_at(b, r, &x, &top); float gx = app_rtl() ? x + cw - GW : x;
  return gx - GW * (s - 1) / 2 >= 0 && gx + GW * (s + 1) / 2 <= SB_W && top - ch * (s - 1) / 2 >= 0 && top + ch * (s + 1) / 2 <= SB_H; }
static float nr_row_top(Board *b, int i) { return NX_ROWS_Y + nr_cum(b, i) - NR.y.v; }
static void nr_tick(Board *b, float dt) {
  int base = b->kind == 0 && ED.arr && NR.base >= 0 ? NR.base : nr_base(b), held = app_key_held(); float to = base >= 0 ? nr_cum(b, base) : 0; /* (Arrange rows: the page stays where it was under it) */
  if (!NR.set || LS.snap || ui_reduce_motion()) { tween_set(&NR.y, to); NR.set = 1; } /* (Reduce Motion: the page moves at once, SPEC 1.5) */
  else if (base != NR.base) tween_to(&NR.y, to, held ? M_GLIDE_HELD : M_GLIDE, held ? EASE_OUT : EASE_ROW); /* a row down or up: one glide; a held key's steps quicker, each from where the last one is */
  else if (fabsf(NR.y.to - to) > 0.25f) { if (NR.y.on) tween_to(&NR.y, to, NR.y.dur / ANIM_SPEED - NR.y.t / ANIM_SPEED, NR.y.ease); else tween_set(&NR.y, to); } /* (a row above opening or closing: followed as it goes) */
  NR.base = base; tween_tick(&NR.y, dt); if (b->kind == 0) { nr_top10_tick(b); nr_plan_tick(b); }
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
/* ---- the row planner applied (SPEC 4.1-4.3; core/rowplan.h does the sums) ----
   Kept per profile in rowplan.<profile>.json in the data folder: {"at": when made, "rows": [{"k": a row's key, "why": its
   kind, "ids": its titles as thinned}], "drop": [the rows left out], "seen": [the last three sessions' titles shown],
   "sess": [this session's]}. Home is made in the applied plan's order (PL.cur) at once; a newer plan (PL.next) waits for
   the next Home entry or for Back taking the focus to the top, so a row never moves on screen. A plan is made when there
   is none, at a Home entry when it is over 30 min old, and after Taste's picks or marks or the Top 10 change (a minute
   apart at most), once Home's rows have answered (6 s at most). Pure sums over what Home holds: no network, under a
   millisecond. The rows the person moved or hid keep their place (core/homeslots.h "m"); Continue Watching is first and
   For you second unless moved. A session ends after 30 min away from Home */
#define PL_OLD (30 * 60.0)
static struct { cJSON *cur, *next, *seen, *sess; char pid[24]; unsigned tver, t10g; int want; double wantAt, made, lastHome; } PL;
static int nr_smart(void) { return home_style() == LY_NOIR && strcmp(store_get("noirSmartRows", "true"), "false"); }
static double pl_num(const cJSON *j, const char *k) { const cJSON *v = j ? cJSON_GetObjectItemCaseSensitive(j, k) : NULL; return cJSON_IsNumber(v) ? v->valuedouble : 0; }
static const cJSON *pl_rows(const cJSON *p) { return p ? cJSON_GetObjectItemCaseSensitive(p, "rows") : NULL; }
static int pl_index(const cJSON *p, const char *key) { int i = 0; const cJSON *e; cJSON_ArrayForEach(e, pl_rows(p)) { const cJSON *k = cJSON_GetObjectItemCaseSensitive(e, "k"); if (cJSON_IsString(k) && !strcmp(k->valuestring, key)) return i; i++; } return -1; }
static int pl_dropped(const cJSON *p, const char *key) { const cJSON *e, *d = p ? cJSON_GetObjectItemCaseSensitive(p, "drop") : NULL; cJSON_ArrayForEach(e, d) if (cJSON_IsString(e) && !strcmp(e->valuestring, key)) return 1; return 0; }
static void pl_path(char *out, size_t cap) { snprintf(out, cap, "%s/rowplan.%s.json", store_data_dir(), profiles_active()); }
static void pl_save(void) { const cJSON *p = PL.next ? PL.next : PL.cur; if (!p) return; cJSON *j = cJSON_Duplicate(p, 1); if (!j) return;
  cJSON_AddItemToObject(j, "seen", PL.seen ? cJSON_Duplicate(PL.seen, 1) : cJSON_CreateArray()); cJSON_AddItemToObject(j, "sess", PL.sess ? cJSON_Duplicate(PL.sess, 1) : cJSON_CreateArray());
  char f[1200]; pl_path(f, sizeof f); store_write_json(f, j); cJSON_Delete(j); }
/* the profile's plan read once (again after a switch): the last one made is the one Home starts with */
static void pl_load(void) {
  if (PL.pid[0] && !strcmp(PL.pid, profiles_active())) return; snprintf(PL.pid, sizeof PL.pid, "%s", profiles_active());
  cJSON_Delete(PL.cur); cJSON_Delete(PL.next); cJSON_Delete(PL.seen); cJSON_Delete(PL.sess); PL.cur = PL.next = PL.seen = PL.sess = NULL; PL.want = 1; PL.wantAt = app_now(); PL.made = 0;
  char f[1200]; pl_path(f, sizeof f); int bad = 0; cJSON *j = store_read_json(f, &bad); if (!cJSON_IsObject(j)) { cJSON_Delete(j); return; }
  PL.seen = cJSON_DetachItemFromObjectCaseSensitive(j, "seen"); PL.sess = cJSON_DetachItemFromObjectCaseSensitive(j, "sess"); PL.cur = j;
  if ((double)time(NULL) - pl_num(j, "at") < PL_OLD) PL.want = 0; /* (a recent one: kept until something changes) */
  fprintf(stderr, "[rowplan] kept plan: %d rows\n", cJSON_GetArraySize(pl_rows(j))); }
/* the locked top, whichever are there: Continue Watching, the cold start's row, For you (fixed -2 until placed) */
static void pl_top(const int *type, int *fixed, int n) { static const int TOP[3] = { RP_CW, RP_COLD, RP_FORYOU }; int top = 0;
  for (int t = 0; t < 3; t++) for (int i = 0; i < n; i++) if (fixed[i] == -2 && type[i] == TOP[t]) fixed[i] = top++; }
/* Home's rows in the order shown (board_home_slots): the fixed ones where the person's order has them, the others in
   the applied plan's order, those it left out marked (a row it has never seen goes last, until the next plan) */
static void nr_plan_slots(HomeSlot *s, int n) {
  if (n <= 0 || !nr_smart()) return; pl_load(); if (!PL.cur) return; if (n > MAXROWS + 3) n = MAXROWS + 3;
  int fixed[MAXROWS + 3], ty[MAXROWS + 3], ord[MAXROWS + 3]; float rk[MAXROWS + 3]; static HomeSlot tmp[MAXROWS + 3];
  for (int i = 0; i < n; i++) { int p = pl_index(PL.cur, s[i].key), t = ty[i] = rowplan_type_of(s[i].key);
    fixed[i] = s[i].touched || s[i].hidden || t == RP_OTHER ? i : t == RP_CW || t == RP_COLD || t == RP_FORYOU ? -2 : -1; /* (Upcoming and Live TV: where they are, as today) */ rk[i] = p >= 0 ? (float)p : 1000.0f + (float)i; s[i].dropped = fixed[i] == -1 && pl_dropped(PL.cur, s[i].key); }
  pl_top(ty, fixed, n); rowplan_merge(fixed, rk, n, ord); for (int i = 0; i < n; i++) tmp[i] = s[ord[i]]; memcpy(s, tmp, sizeof(HomeSlot) * (size_t)n); }
/* a row's titles as they come (on_catalog, Taste's rows as made, a row's kept titles): its first RP_FIRST places cleared
   of the titles the plan has in the rows above it (Continue Watching and Top 10 keep theirs) */
static void nr_plan_filter(const char *key, ItemList *l) {
  if (!l || l->n <= 0 || !key || !key[0] || !nr_smart() || !PL.cur) return; int t = rowplan_type_of(key); if (t == RP_CW || t == RP_TOP10 || t == RP_COLD) return;
  int at = pl_index(PL.cur, key); if (at <= 0) return; int k = 0, kept = 0;
  for (int i = 0; i < l->n; i++) { int dup = 0;
    if (kept < RP_FIRST) { int q = 0; const cJSON *e; cJSON_ArrayForEach(e, pl_rows(PL.cur)) { if (q++ >= at || dup) break; const cJSON *id; cJSON_ArrayForEach(id, cJSON_GetObjectItemCaseSensitive(e, "ids")) if (cJSON_IsString(id) && !strncmp(id->valuestring, l->items[i].id, 23)) { dup = 1; break; } } }
    if (dup) continue; if (k != i) l->items[k] = l->items[i]; k++; kept++; }
  l->n = k; }
/* this session's titles shown (each row's first ones, as far as they were on screen), and a session over: kept as one of the last three */
static void pl_sess_add(Board *b) {
  if (!PL.sess) PL.sess = cJSON_CreateArray(); int n = cJSON_GetArraySize(PL.sess);
  for (int i = 0; i < b->n && n < 200; i++) { Row *r = &b->rows[i]; for (int c = 0; c < r->seenN && c < r->items.n && n < 200; c++) { const char *id = r->items.items[c].id; int has = 0; const cJSON *e; cJSON_ArrayForEach(e, PL.sess) if (cJSON_IsString(e) && !strcmp(e->valuestring, id)) { has = 1; break; }
      if (!has) { cJSON_AddItemToArray(PL.sess, cJSON_CreateString(id)); n++; } } r->seenN = 0; } }
static void pl_sess_roll(Board *b) { pl_sess_add(b); if (!cJSON_GetArraySize(PL.sess)) return; if (!PL.seen) PL.seen = cJSON_CreateArray();
  cJSON_InsertItemInArray(PL.seen, 0, PL.sess); PL.sess = cJSON_CreateArray(); while (cJSON_GetArraySize(PL.seen) > 3) cJSON_DeleteItemFromArray(PL.seen, 3); fprintf(stderr, "[rowplan] a Home session ended\n"); }
static float pl_fresh(const RpRow *p) { static char seen[600][24]; int ns = 0; const cJSON *s, *e; cJSON_ArrayForEach(s, PL.seen) cJSON_ArrayForEach(e, s) if (cJSON_IsString(e) && ns < 600) { snprintf(seen[ns], 24, "%s", e->valuestring); ns++; }
  return rowplan_fresh(p, (const char (*)[24])seen, ns); }
static double pl_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; } /* (the plan's own cost, for its log line) */
/* a plan from Home's rows as they are now (PL.next), saved */
static void nr_plan_make(Board *b) {
  static const char *const WHY[RP_NTYPES] = { "cw", "foryou", "top10", "because", "gem", "new", "catalog", "trakt", "other", "cold" };
  static HomeSlot hs[MAXROWS + 3]; static CatalogDef defs[MAXROWS]; static RpRow rows[MAXROWS + 3]; int ord[MAXROWS + 3], nd = sb_home_defs(defs, MAXROWS - 1), n = 0; double t0 = pl_ms();
  int ns = home_slots(hs, MAXROWS + 3, defs, nd, band_on(), (nr_top10_on() ? HS_F_TOP10 : 0) | HS_F_NOIR | (nr_cold_on() ? HS_F_COLD : 0)); /* (the person's own order: where the fixed rows stand) */
  pl_sess_add(b);
  for (int i = 0; i < ns; i++) { if (hs[i].hidden) continue; const Row *r = NULL; for (int q = 0; q < b->n && !r; q++) if (!strcmp(b->rows[q].key, hs[i].key)) r = &b->rows[q];
    if (!r || (r->hasDef && !r->answered) || (r->t10 && !r->items.n)) continue; /* (not in yet: left out of this plan, shown where it comes) */
    RpRow *p = &rows[n++]; memset(p, 0, sizeof *p); snprintf(p->key, sizeof p->key, "%s", hs[i].key); p->type = rowplan_type_of(p->key);
    p->fixed = hs[i].touched || p->type == RP_OTHER ? i : p->type == RP_CW || p->type == RP_COLD || p->type == RP_FORYOU ? -2 : -1; p->keep = p->type == RP_CW || p->type == RP_TOP10 || p->type == RP_OTHER || p->type == RP_COLD; p->E = 1; /* (E: counted from slice C5; Upcoming and Live TV where they are, as today) */
    for (int c = 0; c < r->items.n && p->n < RP_ITEMS; c++) { RpItem *it = &p->it[p->n++]; snprintf(it->id, sizeof it->id, "%s", r->items.items[c].id); it->s = taste_score(it->id); }
    p->F = pl_fresh(p); }
  { int ty[MAXROWS + 3], fx[MAXROWS + 3]; for (int i = 0; i < n; i++) { ty[i] = rows[i].type; fx[i] = rows[i].fixed; } pl_top(ty, fx, n); for (int i = 0; i < n; i++) rows[i].fixed = fx[i]; } /* (the top, whichever of its rows have titles) */
  int m = rowplan_assemble(rows, n, ord, RP_ROWS_MAX);
  cJSON *j = cJSON_CreateObject(); cJSON_AddNumberToObject(j, "at", (double)time(NULL)); cJSON *a = cJSON_AddArrayToObject(j, "rows"), *dr = cJSON_AddArrayToObject(j, "drop"); int smart = 0;
  for (int q = 0; q < m; q++) { const RpRow *r = &rows[ord[q]]; cJSON *e = cJSON_CreateObject(); cJSON_AddStringToObject(e, "k", r->key); cJSON_AddStringToObject(e, "why", WHY[r->type >= 0 && r->type < RP_NTYPES ? r->type : RP_OTHER]);
    cJSON *ids = cJSON_AddArrayToObject(e, "ids"); for (int c = 0; c < r->n; c++) cJSON_AddItemToArray(ids, cJSON_CreateString(r->it[c].id)); cJSON_AddItemToArray(a, e); smart += r->fixed < 0; }
  for (int i = 0; i < n; i++) if (rows[i].place < 0) cJSON_AddItemToArray(dr, cJSON_CreateString(rows[i].key));
  cJSON_Delete(PL.next); PL.next = j; PL.made = app_now(); pl_save();
  fprintf(stderr, "[rowplan] made: %d rows (%d placed by score), %d left out, %.2f ms\n", m, smart, n - m, pl_ms() - t0); }
static void nr_plan_tick(Board *b) {
  if (b->kind != 0 || !nr_smart() || !b->built || ED.on || editAll) return; pl_load(); double now = app_now();
  if (SCR == SCR_HOME) PL.lastHome = (double)time(NULL);
  unsigned tv = taste_version(), tg = tmdb_top10_gen(); if (tv != PL.tver || tg != PL.t10g) { PL.tver = tv; PL.t10g = tg; if (!PL.want) { PL.want = 1; PL.wantAt = now; } }
  if (!PL.want || (PL.made > 0 && now - PL.made < 60)) return;
  int waiting = 0; for (int i = 0; i < b->n; i++) waiting += b->rows[i].hasDef && !b->rows[i].answered; if (waiting && now - PL.wantAt < 6) return; /* (Home's rows answered first, 6 s at most) */
  PL.want = 0; nr_plan_make(b); }
/* the newer plan applied: at a Home entry or with Back to the top (Home is made again in its order). 1 when it was */
static int nr_plan_apply(Board *b) {
  if (!PL.next || !nr_smart()) return 0; cJSON_Delete(PL.cur); PL.cur = PL.next; PL.next = NULL; if (!b->built) return 1;
  board_home_relayout(); int seen = 0; for (int i = 0; i < b->n && seen < 2; i++) { Row *r = &b->rows[i]; if (r->hidden || !r->items.n) continue; seen++; /* the first two rows' pictures asked now, ahead of the rest (SPEC 4.3) */
    int cw = (int)own_w(r), ch = (int)own_h(r); for (int c = 0; c < r->items.n && c < 6; c++) { int hold; const CardPrep *cp = row_prep(r, c, 1, &hold, NULL); if (cp && cp->pre[0]) img_get_shaped(cp->pre, cw, ch, card_rad(r), land(r) ? 1 : 0); } }
  fprintf(stderr, "[rowplan] applied: %d rows\n", cJSON_GetArraySize(pl_rows(PL.cur))); return 1; }
/* Home entered: a session after 30 min away ends; a plan over 30 min old is made again; a newer one applies now */
static void nr_plan_enter(Board *b) {
  if (b->kind != 0 || !nr_smart()) return; pl_load(); double wall = (double)time(NULL);
  if (PL.lastHome > 0 && wall - PL.lastHome > PL_OLD) pl_sess_roll(b);
  if (!PL.next && (!PL.cur || wall - pl_num(PL.cur, "at") > PL_OLD) && !PL.want) { PL.want = 1; PL.wantAt = app_now(); PL.made = 0; }
  nr_plan_apply(b); }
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
  if (b->kind == 0 && y < SB_H && y + row_h(r) > 0 && i1 + 1 > r->seenN) r->seenN = (short)(i1 + 1); /* (shown this session: the planner's freshness) */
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
    nk_focus_begin(k, 0, x, cy, cw, ch, cr); if (r->cold) nr_cold_card(r, i, cp, x, cy, cw, ch, cr, !hold && (load || near), 0); else card_at(r, &r->items.items[i], cp, x, cy, cw, ch, !hold && (load || near), 0, 0); if (r->t10) nr_t10_tag(b, r, i, x, cy, cw); nk_focus_end(k, x, cy, cw, ch, cr, 1); /* (the one the focus just left settles back) */
    if (mfa < 1) gfx_opacity_pop(); }
  if (near) { row_prefetch(r, 0, i1 + 1, i1 + 6); row_prefetch(r, 1, i0 - 2, i0 - 1); }
  int focusRow = (active || (b->kind == 0 && ED.on && ri == b->rowIdx)) && r->col < r->items.n;
  if (gi >= 0 && !(focusRow && r->col == gi)) { float x = x0 + gi * step - off, ea = nr_edge(r, x, step); if (rtl) x = SB_W - x - cw; /* (the focus moved on: it folds back under it) */
    if (ea > 0.003f) { if (ea < 1) gfx_opacity_push(ea); nr_grown(b, r, gi, move_x(r, gi, x, step, NULL), cy, cw, ch, cr, g, 0); if (ea < 1) gfx_opacity_pop(); } }
  if (focusRow) { float x = x0 + r->col * step - off; if (rtl) x = SB_W - x - cw; x = move_x(r, r->col, x, step, NULL); if (gi >= 0 && r->col > gi) x += rtl ? -dx : dx;
    int hold, rest = !active || ED.rest.v > 0.003f; const CardPrep *cp = row_prep(r, r->col, 1, &hold, NULL); unsigned long long k = nk_key(r, r->col); float hp = active ? app_hold_progress() : 0; /* (the studio open, or closing: Home's focus resting, its quiet ring) */
    if (r->col == gi) { nr_grown(b, r, gi, x, cy, cw, ch, cr, g, !rest); if (rtl) x -= dx; cw += dx; if (r->cold) nr_love_tag(r, &r->items.items[gi], x, cy, cw); } /* (the trace and rings below go round it as it stands) */
    else { nk_focus_begin(k, !rest, x, cy, cw, ch, cr); if (r->cold) nr_cold_card(r, r->col, cp, x, cy, cw, ch, cr, 1, 1); else card_at(r, &r->items.items[r->col], cp, x, cy, cw, ch, 1, 1, 0); if (r->t10) nr_t10_tag(b, r, r->col, x, cy, cw); nk_focus_end(k, x, cy, cw, ch, cr, 1); }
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
/* ---- the cold start (SPEC 4.6): "Pick a few you love", second while a profile is new (core/taste.h taste_cold_due).
   Whether it shows is settled on the way into Home (and with Back to the top), never under the person's eyes. OK marks a
   title Love (again: the mark taken away), the row's name counting them to three; "Not now" at its end, or Back on the
   row, puts it away for good (that profile). The marks seed Taste's next build as any mark does ---- */
#define NC_NOTNOW "noir:notnow"
static int NC = -1; /* (shown this time; -1: not settled yet) */
static int nr_cold_on(void) { if (home_style() != LY_NOIR) return 0; if (NC < 0) NC = taste_cold_due(); return NC == 1; }
static int nr_is_notnow(const Item *it) { return it && !strcmp(it->id, NC_NOTNOW); }
static void nr_cold_title(Row *r) { int c = 0; for (int i = 0; i < r->items.n; i++) c += taste_mark(r->items.items[i].id) == TASTE_LOVE;
  if (!c) { snprintf(r->title, sizeof r->title, "%s", T("Pick a few you love")); return; } char n[8]; snprintf(n, sizeof n, "%d", c > 3 ? 3 : c);
  snprintf(r->title, sizeof r->title, "%s  \xc2\xb7  %s", T("Pick a few you love"), T1("{n} of 3", "n", n)); }
/* its titles (core/taste.h taste_cold_list), and "Not now" last: a card of its own, never a title (no details asked) */
static void nr_cold_fill(Row *r) {
  ItemList l; if (taste_cold_list(&l, 12) <= 0) { itemlist_clear(&l); return; } Item *g = realloc(l.items, sizeof(Item) * (size_t)(l.n + 1)); if (!g) { itemlist_clear(&l); return; }
  l.items = g; Item *e = &l.items[l.n++]; memset(e, 0, sizeof *e); l.total = l.n; snprintf(e->id, sizeof e->id, "%s", NC_NOTNOW); snprintf(e->type, sizeof e->type, "other");
  snprintf(e->name, sizeof e->name, "%s", T("Not now")); snprintf(e->description, sizeof e->description, "%s", T("Put this row away. Your Love marks stay."));
  r->items = l; r->answered = 1; nr_cold_title(r); }
/* Home entered: shown or not, settled again (a change made again in Home's order) */
static void nr_cold_enter(Board *b) { if (b->kind != 0) return; int was = NC, now = home_style() == LY_NOIR && taste_cold_due(); NC = now; if (was >= 0 && was != now && b->built) board_home_relayout(); }
static void nr_cold_away(Board *b, Row *r) { taste_cold_off(); NC = 0; r->hidden = 1; int n = first_visible_row(b, b->rowIdx + 1, 1); if (n < 0) n = first_visible_row(b, b->rowIdx - 1, -1); if (n >= 0) b->rowIdx = n; hero_soon(b, hs_ms(b)); sound_play(SND_TOGGLE); }
/* OK on its card: Love, or no mark again; on "Not now": away */
static void nr_cold_ok(Board *b, Row *r) { if (r->col < 0 || r->col >= r->items.n) return; const Item *it = &r->items.items[r->col];
  if (nr_is_notnow(it)) { nr_cold_away(b, r); return; } int m = taste_mark(it->id); taste_set_mark(it->id, it->type, m == TASTE_LOVE ? TASTE_NONE : TASTE_LOVE); sound_play(SND_TOGGLE); nr_cold_title(r); hero_kick(b); }
static void nr_love_tag(const Row *r, const Item *it, float x, float cy, float cw) { if (taste_mark(it->id) != TASTE_LOVE) return; /* (loved: a small heart in the card's top corner) */
  float k = RK(r), d = 44 * k, hx = app_rtl() ? x + 12 * k : x + cw - 12 * k - d, hy = cy + 12 * k; gfx_rrect(hx, hy, d, d, d / 2, BLACK_A(170)); icon_draw("tm_love", hx + (d - 26 * k) / 2, hy + (d - 26 * k) / 2, 26 * k, WHITE_A(255)); }
/* its cards: a title's (a small heart once loved), or "Not now" */
static void nr_cold_card(Row *r, int i, const CardPrep *cp, float x, float cy, float cw, float ch, float cr, int load, int focused) {
  const Item *it = &r->items.items[i]; float k = RK(r);
  if (nr_is_notnow(it)) { gfx_rrect(x, cy, cw, ch, cr, C_SURF2); float lh = text_line_height(T_ROW.px), mh = text_line_height(T_META.px), y = cy + (ch - lh - 8 * k - mh) / 2;
    text_draw(T("Not now"), x + cw / 2, y, T_ROW.px, 700, C_TEXT1, 0, cw - 32 * k, ALIGN_CENTER); text_draw(T("Hide this row"), x + cw / 2, y + lh + 8 * k, T_META.px, T_META.weight, C_TEXT2, 0, cw - 32 * k, ALIGN_CENTER); return; }
  card_at(r, it, cp, x, cy, cw, ch, load, focused, 0); nr_love_tag(r, it, x, cy, cw); }
/* Back on Home: first to row 1, card 1 (its scroll back to the start), then Origin's own (0: the bar, the exit prompt) */
static int nr_back(Board *b) {
  if (topNav.active) return 0; /* (the pill: the exit question, core/app.c) */
  if (b->rowIdx >= 0 && b->rowIdx < b->n && b->rows[b->rowIdx].cold) { nr_cold_away(b, &b->rows[b->rowIdx]); return 1; } /* (the cold start's row: Back puts it away, SPEC 4.6) */
  int n = first_visible_row(b, 0, 1); if (n < 0) return 0; Row *t = &b->rows[n]; if (b->rowIdx == n && t->col <= 0) return 0;
  b->rowIdx = n; t->col = 0; slide_row(t); hero_soon(b, hs_ms(b)); nr_plan_apply(b); /* (at the top: a newer row plan may apply, SPEC 4.3) */ return 1; }
