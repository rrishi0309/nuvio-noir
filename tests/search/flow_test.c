/* The TV's Search screen from keys to requests to what is drawn, with a fake clock, network, channel finder and
   renderer. Nothing leaves the machine. */
#include <assert.h>
#include "../../src/screens/search.c"

/* ---- the outside world ---- */
Scr SCR = SCR_SEARCH;
TopNav topNav;
Screen *app_overlay;
unsigned anim_moves;
uint32_t ACC, ACC2;
static double now = 100;
static int rtl, memory = 2048, best, touch, hover, tuned, listed, opened, saves, resets, keysMoved;
static unsigned scope = 1;
static char lastOpen[64], historyOff[8] = "false";
static cJSON *saved;
double app_now(void) { return now; }
int plat_mem_total_mb(void) { return memory; }
unsigned store_scope_serial(void) { return scope; }
const char *store_get(const char *key, const char *fallback) {
  return !strcmp(key, "searchHistoryOff") ? historyOff : fallback;
}
cJSON *store_node(const char *key) {
  assert(!strcmp(key, "searchHistory"));
  return saved;
}
void store_set(const char *key, const char *value) {
  if (!strcmp(key, "searchHistoryOff"))
    snprintf(historyOff, sizeof historyOff, "%s", value);
}
int store_set_node(const char *key, cJSON *node) {
  assert(!strcmp(key, "searchHistory"));
  cJSON_Delete(saved);
  saved = node;
  saves++;
  return 1;
}
void app_glow_kick(void) {}
float app_hold_progress(void) { return 0; }
int app_ptr_hold(void) { return hover; }
int app_rtl(void) { return rtl; }
int app_mirror_key(int k) { return !rtl ? k : k == K_LEFT ? K_RIGHT : k == K_RIGHT ? K_LEFT : k; }
void topnav_leave(void) { topNav.active = 0; }
void topnav_focus(void) { topNav.active = 1; }
void nudge_start(Nudge *n, int k) { (void)n, (void)k; keysMoved++; }
void nudge_tick(Nudge *n, float dt) { (void)n, (void)dt; }
float nudge_x(const Nudge *n) { (void)n; return 0; }
float nudge_y(const Nudge *n) { (void)n; return 0; }
void app_open_item(const Item *it) {
  opened++;
  snprintf(lastOpen, sizeof lastOpen, "%s", it->id);
}
int best_on(void) { return best; }
void player_choose_best(const char *type, const char *id, const char *vid) {
  assert(!strcmp(type, "tv") && !strcmp(id, vid));
  tuned++;
  snprintf(lastOpen, sizeof lastOpen, "%s", id);
}
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *label) {
  assert(!strcmp(type, "tv") && !strcmp(id, vid) && title[0] && !label[0]);
  listed++;
  snprintf(lastOpen, sizeof lastOpen, "%s", id);
}
int form_touch(void) { return touch; }
unsigned httpd_hits(void) { return 0; }
int httpd_search_extend(const char *url) { (void)url; return 0; }
int httpd_url(const char *suffix, char *out, size_t cap) { (void)suffix, (void)out, (void)cap; return 0; }
int httpd_typed(int since, char *out, size_t cap) { (void)since, (void)out, (void)cap; return 0; }
void itemlist_clear(ItemList *l) {
  free(l->items);
  *l = (ItemList){ 0 };
}
void itemlist_free(ItemList *l) {
  if (l)
    itemlist_clear(l);
  free(l);
}
const char *sb_poster_of(const Item *it, char *buf, size_t cap) { snprintf(buf, cap, "%s", it->poster); return buf; }
const char *sb_logo_of(const Item *it, char *buf, size_t cap) { (void)it, (void)cap; buf[0] = 0; return buf; }
unsigned i18n_gen(void) { return 1; }
const char *i18n_lang(void) { return "en"; }
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) {
  static char out[4][300];
  static int turn;
  char *o = out[turn++ & 3], find[16];
  snprintf(find, sizeof find, "{%s}", k);
  const char *at = strstr(en, find);
  snprintf(o, sizeof out[0], "%.*s%s%s", at ? (int)(at - en) : (int)strlen(en), en, at ? v : "", at ? at + strlen(find) : "");
  return o;
}
SDL_bool SDL_IsTextInputActive(void) { return SDL_FALSE; }
SDL_bool SDL_IsScreenKeyboardShown(SDL_Window *w) { (void)w; return SDL_FALSE; }
SDL_Window *SDL_GetKeyboardFocus(void) { return NULL; }
void SDL_SetTextInputRect(const SDL_Rect *r) { (void)r; }
void SDL_StartTextInput(void) {}
void SDL_StopTextInput(void) {}
int SDL_SetClipboardText(const char *s) { (void)s; return 0; }
int tedit_clipboard(char *out, int cap) { (void)out, (void)cap; return 0; }

/* the network: what was asked, whether it was dropped, and the answers when a test sends them */
typedef struct {
  char url[600], q[200];
  int cat, dropped, answered;
  void *ud;
} Req;
static Req req[4096];
static int nreq, ncats = 1, warmed;
unsigned net_get_bg(const char *url, int ms, NetCb cb, void *ud) { (void)url, (void)ms, (void)cb, (void)ud; warmed++; return 0; }
void net_link_reset(void) { resets++; }
void net_cancel(unsigned id) {
  assert(id >= 1 && id <= (unsigned)nreq);
  req[id - 1].dropped = 1;
}
int sb_search_defs(const char *q, CatalogDef *out, int max) {
  int n = ncats < max ? ncats : max;
  for (int i = 0; i < n; i++) {
    out[i] = (CatalogDef){ 0 };
    snprintf(out[i].path, sizeof out[i].path, "https://addon%d.invalid/catalog/movie/find", i);
    snprintf(out[i].url, sizeof out[i].url, "%.80s/search=%.80s.json", out[i].path, q);
    snprintf(out[i].type, sizeof out[i].type, "movie");
  }
  return n;
}
static unsigned asked(const char *text, int cat, void *ud) {
  assert(nreq < (int)(sizeof req / sizeof *req));
  Req *r = &req[nreq];
  *r = (Req){ .cat = cat, .ud = ud };
  snprintf(r->url, sizeof r->url, "%s", text);
  return (unsigned)++nreq;
}
unsigned sb_suggest(const char *q, void (*cb)(ItemList *, char[6][128], int, void *), void *ud) {
  assert(cb == on_sug);
  return asked(q, -1, ud);
}
unsigned sb_search_catalog(const char *url, const char *type, int n, int bg, void (*cb)(ItemList *, int, void *), void *ud) {
  assert(cb == on_cat && n > 0 && type[0] && (bg == 0 || bg == 1));
  int cat = -2;
  if (sscanf(url, "https://addon%d.invalid", &cat) != 1)
    cat = 1000; /* Cinemeta by itself */
  return asked(url, cat, ud);
}
/* catalogue requests, all of them or only those still waited for */
static int cats_asked(int from) {
  int n = 0;
  for (int i = from; i < nreq; i++)
    n += req[i].cat >= 0;
  return n;
}
static int cats_open(int from) {
  int n = 0;
  for (int i = from; i < nreq; i++)
    n += req[i].cat >= 0 && !req[i].dropped && !req[i].answered;
  return n;
}
static ItemList *titles(const char *const *names, int n, const char *prefix) {
  ItemList *l = calloc(1, sizeof *l);
  l->n = l->total = n;
  l->items = calloc(n ? (size_t)n : 1, sizeof(Item));
  for (int i = 0; i < n; i++) {
    unsigned h = 0;
    for (const char *p = names[i]; *p; p++)
      h = h * 31 + (unsigned char)*p;
    snprintf(l->items[i].id, sizeof l->items[i].id, "%s%u", prefix, h % 1000000);
    snprintf(l->items[i].type, sizeof l->items[i].type, "movie");
    snprintf(l->items[i].name, sizeof l->items[i].name, "%s", names[i]);
  }
  return l;
}
static void answer(int i, ItemList *l) {
  req[i].answered = 1;
  if (req[i].cat < 0)
    on_sug(l, NULL, 0, req[i].ud);
  else
    on_cat(l, 0, req[i].ud);
}
static ItemList *failure(void) {
  ItemList *l = calloc(1, sizeof *l);
  l->total = -1;
  return l;
}
static int waiting(int cat) { /* the request still waited for */
  for (int i = nreq - 1; i >= 0; i--)
    if (req[i].cat == cat && !req[i].dropped && !req[i].answered)
      return i;
  return -1;
}
static void answer_all(ItemList *(*make)(void)) {
  for (int i = 0; i < nreq; i++)
    if (!req[i].answered && !req[i].dropped)
      answer(i, make());
}
static ItemList *nothing(void) {
  return calloc(1, sizeof(ItemList));
}

/* the channel finder */
static LiveHit hits[12];
static int nhits, liveOn, wants, liveQueries;
static unsigned liveVersion = 1;
static char liveQ[QCAP];
int livefind_available(void) { return liveOn; }
void livefind_want(void) {
  assert(S.q[0]);
  wants++;
}
int livefind_loading(void) { return 0; }
unsigned livefind_version(void) { return liveVersion; }
int livefind_query(const char *q, time_t at, LiveHit *out, int max) {
  (void)at;
  liveQueries++;
  snprintf(liveQ, sizeof liveQ, "%s", q);
  int n = nhits < max ? nhits : max;
  memcpy(out, hits, (size_t)n * sizeof *out);
  return n;
}
void livefind_reset(void) {}
static void hit(int i, const char *channel, const char *show, int live, int inSeconds) {
  hits[i] = (LiveHit){ .live = live, .byShow = show[0] != 0 };
  snprintf(hits[i].channel.id, sizeof hits[i].channel.id, "ch:%s", channel);
  snprintf(hits[i].channel.type, sizeof hits[i].channel.type, "tv");
  snprintf(hits[i].channel.name, sizeof hits[i].channel.name, "%s", channel);
  snprintf(hits[i].show.title, sizeof hits[i].show.title, "%s", show);
  snprintf(hits[i].source, sizeof hits[i].source, "Channels");
  hits[i].show.start = time(NULL) + inSeconds;
}

/* the renderer: what was written where, and what can be pointed at */
static struct { char s[300]; float x, y; int px; } said[512];
static struct { float x, y, w, h; HitFn focus, act; int a, b; } spot[512];
static int nsaid, nspot, offs, clips, fades;
static float ox[16], oy[16], cx, cy;
void gfx_offset_push(float dx, float dy) { ox[offs] = dx, oy[offs++] = dy, cx += dx, cy += dy; }
void gfx_offset_pop(void) { offs--, cx -= ox[offs], cy -= oy[offs]; }
void gfx_opacity_push(float k) { (void)k; fades++; }
void gfx_opacity_pop(void) { fades--; }
void gfx_clip_push(float x, float y, float w, float h) { (void)x, (void)y; assert(w > 0 && h > 0); clips++; }
void gfx_clip_pop(void) { clips--; }
void gfx_rect(float x, float y, float w, float h, uint32_t c) { (void)x, (void)y, (void)w, (void)h, (void)c; }
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) { (void)r; gfx_rect(x, y, w, h, c); }
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t a, uint32_t b) { (void)r, (void)b; gfx_rect(x, y, w, h, a); }
void gfx_ring(float x, float y, float w, float h, float r, float t, uint32_t c) { (void)r, (void)t; gfx_rect(x, y, w, h, c); }
void gfx_ring_out(float x, float y, float w, float h, float r, float t, uint32_t c) { (void)r, (void)t; gfx_rect(x, y, w, h, c); }
void gfx_shadow(float x, float y, float w, float h, float r, float b, uint32_t c) { (void)r, (void)b; gfx_rect(x, y, w, h, c); }
void gfx_circle(float x, float y, float r, uint32_t c) { gfx_rect(x, y, r, r, c); }
void gfx_image(GLuint t, float x, float y, float w, float h, float r, uint32_t c, float u0, float v0, float u1, float v1) {
  (void)t, (void)r, (void)u0, (void)v0, (void)u1, (void)v1;
  gfx_rect(x, y, w, h, c);
}
void icon_draw(const char *name, float x, float y, float size, uint32_t c) { (void)name; gfx_rect(x, y, size, size, c); }
void hold_trace_draw(float x, float y, float w, float h, float r, float p) { (void)r, (void)p; gfx_rect(x, y, w, h, 0); }
int text_line_height(int px) { return px * 5 / 4; }
float text_width(const char *s, int px, int weight, float tracking) { (void)weight, (void)tracking; return (float)strlen(s) * px * 0.5f; }
int text_wrap_count(const char *s, float w, int max, int px, int weight, float tracking) {
  int n = 1 + (int)(text_width(s, px, weight, tracking) / w);
  return n < max ? n : max;
}
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t c, float tracking, float maxW, int align) {
  (void)c, (void)align;
  assert(px >= 22 && nsaid < 512);
  snprintf(said[nsaid].s, sizeof said[0].s, "%s", s);
  said[nsaid].x = x + cx, said[nsaid].y = y + cy, said[nsaid++].px = px;
  float w = text_width(s, px, weight, tracking);
  return maxW > 0 && w > maxW ? maxW : w;
}
int text_draw_wrapped(const char *s, float x, float y, float maxW, int max, int px, int weight, uint32_t c, float tracking,
                      int align, float lh) {
  (void)lh;
  text_draw(s, x, y, px, weight, c, tracking, maxW, align);
  return text_wrap_count(s, maxW, max, px, weight, tracking);
}
GLuint img_get(const char *u, int w, int h, float *a) { (void)u, (void)w, (void)h; *a = 1.5f; return 1; }
GLuint img_get_shaped(const char *u, int w, int h, float r, int fit) { (void)u, (void)w, (void)h, (void)r, (void)fit; return 1; }
int img_shaped_failed(const char *u, int w, int h, float r, int fit) { (void)u, (void)w, (void)h, (void)r, (void)fit; return 0; }
void img_prefetch_mode(int on) { (void)on; }
void img_prefetch_pri(const char *u, int w, int h) { (void)u, (void)w, (void)h; }
unsigned long long lift_key(const void *o, int i) { (void)o; return (unsigned long long)i; }
float lift_begin(unsigned long long k, int f, float hold, float x, float y, float w, float h, float r) {
  (void)k, (void)hold, (void)x, (void)y, (void)w, (void)h, (void)r;
  return (float)f;
}
void lift_end(unsigned long long k, float x, float y, float w, float h, float r) { (void)k, (void)x, (void)y, (void)w, (void)h, (void)r; }
int ph_picture(GLuint t, float x, float y, float w, float h, float r, uint32_t c) { (void)t, (void)r; gfx_rect(x, y, w, h, c); return 1; }
void ph_surface(float x, float y, float w, float h, float r) { (void)r; gfx_rect(x, y, w, h, 0); }
int qr_draw(const char *s, float x, float y, float size, float r, float p) { (void)s, (void)x, (void)y, (void)size, (void)r, (void)p; return 1; }
const char *splash_art_uri(SbArtKind kind, char *out, size_t cap) { (void)kind, (void)out, (void)cap; return 0; }
const TmdbLoc *tmdb_loc(const char *type, const char *id, int light) { (void)type, (void)id, (void)light; return NULL; }
void hit_add(float x, float y, float w, float h, HitFn focus, HitFn act, int a, int b) {
  assert(nspot < 512);
  spot[nspot].x = x + cx, spot[nspot].y = y + cy, spot[nspot].w = w, spot[nspot].h = h;
  spot[nspot].focus = focus, spot[nspot].act = act, spot[nspot].a = a, spot[nspot++].b = b;
}
void hit_act(float x, float y, float w, float h, HitFn act, int a, int b) { hit_add(x, y, w, h, NULL, act, a, b); }

/* ---- what a viewer does ---- */
static void frame(void) {
  now += 1 / 60.0;
  searchScreen.tick(1 / 60.0f);
  nsaid = nspot = 0;
  searchScreen.draw();
  assert(!offs && !clips && !fades);
}
static void wait_s(double s) {
  for (int n = (int)(s * 60 + .5); n > 0; n--)
    frame();
}
/* a card opens as the app opens it: focused(), then open() */
static int press(int k) {
  if (rtl)
    k = app_mirror_key(k);
  const Item *it = k == K_OK && !topNav.active ? searchScreen.focused() : NULL;
  if (it) {
    searchScreen.open(it);
    return 1;
  }
  return searchScreen.key(k);
}
static void type(const char *s) {
  for (; *s; s++) {
    char one[2] = { *s, 0 };
    searchScreen.text(one);
  }
}
static const char *seen_text(const char *s) {
  for (int i = 0; i < nsaid; i++)
    if (strstr(said[i].s, s))
      return said[i].s;
  return NULL;
}
static int says(const char *s) {
  return seen_text(s) != NULL;
}
static int said_at(const char *s) {
  for (int i = 0; i < nsaid; i++)
    if (!strcmp(said[i].s, s))
      return i;
  return -1;
}
static int spot_of(HitFn f, int a) {
  for (int i = 0; i < nspot; i++)
    if ((spot[i].focus == f || spot[i].act == f) && spot[i].a == a)
      return i;
  return -1;
}
/* another profile, so nothing is left of the test before */
static void fresh(int catalogues) {
  searchScreen.leave();
  scope++;
  ncats = catalogues;
  nhits = liveOn = tuned = listed = opened = saves = resets = wants = liveQueries = rtl = best = touch = hover = 0;
  topNav.active = 0;
  snprintf(historyOff, sizeof historyOff, "false");
  cJSON_Delete(saved);
  saved = NULL;
  searchScreen.enter(NULL);
  nreq = 0;
  assert(!S.q[0] && !S.items.n && S.zone == KEYS);
  frame();
}
static const char *first(int i) {
  return i < S.items.n ? S.items.items[i].name : "";
}

/* ---- the tests ---- */
static void test_typing(void) {
  fresh(40);
  type("mer");
  wait_s(.1);
  assert(!nreq); /* still typing */
  wait_s(.1);
  assert(nreq == 1 && !cats_asked(0));
  wait_s(.3);
  assert(cats_asked(0) == NGROUP);
  answer_all(nothing); /* even though they are all in, the next group waits: letters come slowly from a remote */
  wait_s(1);
  assert(cats_asked(0) == NGROUP);
  int before = nreq;
  type("i");
  wait_s(.4);
  assert(cats_asked(before) == NGROUP && cats_open(before) == NGROUP);
  int open = nreq;
  type("d");
  wait_s(.2);
  assert(!cats_open(before)); /* requests on their way are dropped, not only those in the queue */
  for (int i = before; i < open; i++)
    assert(req[i].dropped);
  /* an answer that was already on its way back changes nothing */
  static const char *const LATE[] = { "Meridian" };
  answer(before + 1, titles(LATE, 1, "tt"));
  assert(!S.items.n);
  wait_s(.3);
  assert(cats_open(open) == NGROUP);
  answer_all(nothing);
  wait_s(1.7);
  assert(cats_asked(open) == NGROUP * 2); /* nobody has typed for two seconds */
  answer_all(nothing);
  frame();
  assert(cats_asked(open) == 40);
  answer_all(nothing);
  wait_s(5);
  assert(cats_asked(open) == 40 && !search_busy());
}

static void test_groups(int low) {
  int most = low ? NASK_LOW : NASK;
  fresh(100);
  type("heat");
  assert(press(K_OK)); /* Enter: at once, no waiting for a pause */
  assert(cats_asked(0) == NGROUP && saves == 1);
  for (int c = 0; c < NGROUP; c++)
    assert(req[c + 1].cat == c);
  wait_s(1);
  assert(cats_asked(0) == NGROUP);
  for (int c = 0; c < 11; c++)
    answer(waiting(c), nothing());
  frame();
  assert(cats_asked(0) == NGROUP);
  answer(waiting(11), nothing());
  frame();
  assert(cats_asked(0) == NGROUP * 2); /* most of the first group is in */
  frame();
  assert(cats_asked(0) == NGROUP * 2);
  wait_s(GROUP_WAIT + .1); /* a group that hangs holds the next one up only so long */
  assert(cats_asked(0) == (low ? most : NGROUP * 3));
  wait_s(20);
  assert(cats_asked(0) == most && cats_open(0) == most - 12);
  char names[20][24];
  const char *p[20];
  answer(waiting(-1), nothing());
  for (int c = 0; c < most; c++) {
    int i = waiting(c);
    if (i < 0)
      continue;
    for (int k = 0; k < 20; k++) {
      snprintf(names[k], sizeof names[k], "Heat %c%c%c", 'a' + c / 26, 'a' + c % 26, 'a' + k);
      p[k] = names[k];
    }
    answer(i, titles(p, 20, "tt"));
    assert(S.items.n <= results_room());
  }
  assert(S.items.n == (low ? SMAX_LOW : SMAX) && !search_busy());
  /* asked and answered: typed again it is there at once, with no request */
  int before = nreq, n = S.items.n;
  searchScreen.text("\b");
  wait_s(.1);
  type("t");
  assert(S.items.n == n && nreq == before);
}

static void test_no_reshuffle(void) {
  static const char *const A[] = { "Dune Drifter", "Dune World", "Sea of Dune", "Children of Dune", "Dune Bug", "The Dune Sea",
                                   "Dune Part A", "Dune Part B", "Dune Part C", "Dune Part D", "Dune Part E", "Dune Part F" };
  static const char *const B[] = { "Dune" }, *const C[] = { "Dune: Prophecy", "Unrelated" };
  fresh(3);
  type("dune");
  press(K_OK);
  answer(waiting(0), titles(A, 12, "a"));
  assert(!strcmp(first(10), "Sea of Dune") && !strcmp(first(11), "Children of Dune")); /* names it only appears in */
  assert(S.zone == RESULTS && S.ri == 0);
  frame();
  press(K_RIGHT);
  press(K_RIGHT);
  char at[96], row[12][96];
  snprintf(at, sizeof at, "%s", first(S.ri));
  for (int i = 0; i < 12; i++)
    snprintf(row[i], sizeof row[i], "%s", first(i));
  answer(waiting(-1), titles(B, 1, "tt"));
  answer(waiting(1), titles(C, 2, "c"));
  frame();
  assert(!strcmp(searchScreen.focused()->name, at) && S.ri == 2);
  for (int i = 0; i < 12; i++)
    assert(!strcmp(row[i], first(i))); /* two rows and the edge of the third are on screen */
  assert(S.items.n == 15 && !strcmp(first(12), "Dune") && !strcmp(first(13), "Dune: Prophecy")); /* the rest in order */
  /* before the viewer moves in, a better title still takes its place */
  fresh(3);
  type("dune");
  wait_s(.5);
  answer(waiting(0), titles(A, 12, "a"));
  answer(waiting(-1), titles(B, 1, "tt"));
  assert(S.zone == KEYS && !strcmp(first(0), "Dune"));
}

static void test_near_end(void) {
  static const char *const A[] = { "Alien A", "Alien B", "Alien C", "Alien D", "Alien E", "Alien F" };
  fresh(40);
  type("alien");
  press(K_OK);
  answer(waiting(0), titles(A, 6, "a"));
  assert(cats_asked(0) == NGROUP);
  frame(); /* six titles: the viewer sits near the end, so the next group does not wait for the first */
  assert(cats_asked(0) == NGROUP * 2);
  wait_s(1);
  assert(cats_asked(0) == NGROUP * 2 && cats_open(0) == NGROUP * 2 - 1); /* one ahead at most */
}

static void test_leave_and_return(void) {
  static const char *const A[] = { "Alien A", "Alien B", "Alien C" };
  fresh(5);
  type("alien");
  press(K_OK);
  answer(waiting(-1), nothing());
  answer(waiting(2), titles(A, 3, "a"));
  frame();
  press(K_RIGHT);
  assert(press(K_OK) && opened == 1);
  char at[64];
  snprintf(at, sizeof at, "%s", lastOpen);
  searchScreen.leave();
  assert(!cats_open(0)); /* the title page gets the connections */
  int before = nreq;
  searchScreen.enter(NULL);
  assert(cats_asked(before) == 4 && !strcmp(searchScreen.focused()->id, at) && S.ri == 1);
  answer_all(nothing);
  assert(!search_busy() && S.items.n == 3);
}

static void test_failure(void) {
  fresh(3);
  type("north");
  press(K_OK);
  assert(S.focusResults);
  answer_all(failure);
  frame();
  assert(S.allFailed && S.zone == RETRY && says("Search is unavailable right now") && says("Try again"));
  int before = nreq;
  assert(press(K_OK) && resets == 1);
  assert(cats_asked(before) == 3 && nreq == before + 4 && search_busy());
  frame();
  assert(says("Searching…") && !says("Try again"));
  static const char *const A[] = { "North" };
  answer(waiting(0), titles(A, 1, "a"));
  assert(S.zone == RESULTS && !strcmp(searchScreen.focused()->name, "North"));
  answer_all(failure);
  assert(S.zone == RESULTS && !S.allFailed); /* some did not answer: what was found is shown, nothing else is said */
  /* nothing found, one addon down: said so, and it can be asked again */
  fresh(2);
  type("south");
  press(K_OK);
  answer(waiting(-1), nothing());
  answer(waiting(0), nothing());
  answer(waiting(1), failure());
  frame();
  assert(says("No results for “south”") && says("Some addons didn’t answer.") && S.zone == RETRY);
  /* the pointer reaches it too, and Back goes to the keys */
  press(K_BACK);
  assert(S.zone == KEYS);
  int i = spot_of(retry_focus, 0);
  assert(i >= 0 && spot[i].act == retry);
  spot[i].act(0, 0);
  assert(search_busy() && resets == 1);
}

static void test_nothing_found(void) {
  fresh(2);
  type("lost sgnal");
  press(K_OK);
  answer_all(nothing);
  frame();
  assert(says("No results for “lost sgnal”") && says("Check the spelling") && says("Try one of these"));
  assert(S.nsug == 2 && !strcmp(S.sug[0], "lost") && !strcmp(S.sug[1], "sgnal") && !S.focusResults);
  press(K_RIGHT); /* from the keys: first along the row */
  for (int i = 0; i < 12 && S.zone == KEYS; i++)
    press(K_RIGHT);
  assert(S.zone == CHIPS);
  int before = nreq;
  assert(press(K_OK) && !strcmp(S.q, "lost") && cats_asked(before) == 2);
  /* nothing but spaces is no query: the history stays */
  fresh(1);
  searchScreen.text("  ");
  wait_s(1);
  assert(!S.q[0] && !nreq && says("Recent searches"));
  /* an actor's films: the source knows why they fit, so nothing is said about a missing title */
  static const char *const F[] = { "Big", "Sully" };
  type("tom hanks");
  press(K_OK);
  answer(waiting(0), titles(F, 2, "tt"));
  answer(waiting(-1), nothing());
  frame();
  assert(says("Results for “tom hanks”"));
  /* IMDb knew a near name: that is offered, and the page says it is the closest */
  fresh(1);
  type("interstelar");
  press(K_OK);
  static const char *const A[] = { "Interstellar" };
  char names[6][128] = { "Interstellar" };
  int i = waiting(-1);
  req[i].answered = 1;
  ItemList *l = titles(A, 1, "tt");
  l->items[0].catalog.popularity = 300; /* a film everybody knows is put high up: it is still another name */
  l->items[0].catalog.hasPopularity = 1;
  on_sug(l, names, 1, req[i].ud);
  answer_all(nothing);
  frame();
  assert(S.nsug == 1 && says("No title called “interstelar”"));
}

static void test_focus_order(void) {
  static const char *const A[] = { "Mars A", "Mars B", "Mars C", "Mars D", "Mars E", "Mars F", "Mars G" };
  char names[6][128] = { "Mars Attacks", "Mars Needs Moms" };
  for (rtl = 0; rtl < 2; rtl++) {
    int side = rtl;
    fresh(1);
    rtl = side;
    int in = rtl ? K_LEFT : K_RIGHT, out = rtl ? K_RIGHT : K_LEFT;
    type("mars");
    wait_s(.5);
    int i = waiting(-1);
    req[i].answered = 1;
    on_sug(titles(A, 7, "tt"), names, 2, req[i].ud);
    answer_all(nothing);
    frame();
    assert(S.zone == KEYS); /* late results never take the focus from the keyboard */
    for (int k = 0; k < 12 && S.zone == KEYS; k++)
      press(in);
    assert(S.zone == CHIPS && S.si == 0);
    press(in);
    assert(S.si == 1);
    press(K_DOWN);
    assert(S.zone == RESULTS && S.ri == 0);
    press(in);
    press(K_DOWN);
    assert(S.ri == 6);
    press(K_DOWN); /* the last row */
    assert(S.ri == 6);
    press(K_UP);
    press(K_UP);
    assert(S.zone == CHIPS);
    press(K_UP);
    assert(topNav.active);
    topNav.active = 0;
    press(K_DOWN);
    assert(S.zone == RESULTS && S.ri == 1); /* the poster left */
    press(K_DOWN);
    press(K_BACK);
    assert(S.zone == KEYS);
    for (int k = 0; k < 12 && S.zone == KEYS; k++)
      press(in);
    press(K_DOWN);
    assert(S.zone == RESULTS && S.ri == 6);
    press(K_UP);
    press(out);
    press(out);
    assert(S.zone == KEYS);
    assert(!press(K_BACK)); /* the app's own Back from here */
    wait_s(1);
    for (int k = 0; k < nspot; k++) /* everything that can be pointed at is on the screen */
      assert(spot[k].x > -1 && spot[k].x + spot[k].w < SB_W + 1);
  }
  rtl = 0;
  frame();
  /* two rows, their names and all, above the bottom edge */
  int a = said_at("Mars A"), g = said_at("Mars G");
  assert(a >= 0 && g >= 0 && said[g].y > said[a].y && said[g].y + 2 * 29 <= SB_H);
}

static void test_live(void) {
  static const char *const A[] = { "F1: The Movie", "Formula 1 A", "F1 B", "F1 C", "F1 D", "F1 E", "F1 F" };
  fresh(1);
  liveOn = 1;
  hit(0, "Sky Sports F1", "Monaco Grand Prix", 1, -600);
  hit(1, "Arena", "Formula 1: Practice", 0, 86400);
  hit(2, "F1 TV", "", 0, 0);
  frame();
  assert(says("Search titles and Live TV") && !wants && !liveQueries); /* nothing before a query */
  nhits = 3;
  type("f1");
  wait_s(.5);
  assert(!strcmp(liveQ, "f1") && S.nlive == 3 && !wants); /* what is loaded answers at once. Loading waits */
  wait_s(1.6);
  assert(wants > 0);
  assert(says("Live TV") && says("On now") && says("Tomorrow at ") && says("Sky Sports F1") && says("Channels"));
  answer(waiting(-1), titles(A, 7, "tt"));
  answer_all(nothing);
  wait_s(.5);
  int name = said_at("F1: The Movie"), card = said_at("Monaco Grand Prix");
  assert(name >= 0 && card >= 0 && said[card].y < said[name].y && said[name].y + 2 * 29 <= SB_H);
  press(K_OK); /* Enter on the keyboard: the title keeps the first focus */
  assert(S.zone == RESULTS && S.ri == 0);
  press(K_UP);
  assert(S.zone == LIVE && S.li == 0);
  assert(press(K_OK) && listed == 1 && !tuned && !strcmp(lastOpen, "ch:Sky Sports F1") && saves == 1);
  best = 1;
  press(K_RIGHT);
  assert(S.li == 1 && press(K_OK) && tuned == 1 && !strcmp(lastOpen, "ch:Arena"));
  assert(press(K_PLAY) && tuned == 2);
  press(K_DOWN);
  assert(S.zone == RESULTS && S.ri == 0);
  /* no matches any more: gone, and the poster stays where it was on the screen */
  frame();
  wait_s(1);
  int i = said_at("F1: The Movie");
  float y = said[i].y;
  nhits = 0;
  liveVersion++;
  wait_s(.3);
  assert(!S.nlive && S.zone == RESULTS && !says("Live TV") && !says("Monaco"));
  /* found late, after the viewer moved: the focus and the poster under it do not */
  press(K_RIGHT);
  wait_s(1);
  i = said_at("F1: The Movie");
  y = said[i].y;
  nhits = 2;
  liveVersion++;
  for (int f = 0; f < 60; f++) {
    frame();
    i = said_at("F1: The Movie");
    assert(i >= 0 && fabsf(said[i].y - y) < 1.5f);
  }
  assert(S.nlive == 2 && S.zone == RESULTS && S.ri == 1 && S.liveFold);
  i = spot_of(live_show, 0); /* the hint line says they are there */
  assert(i >= 0 && says("Live TV") && !says("Monaco"));
  press(K_UP);
  assert(S.zone == LIVE);
  wait_s(.5);
  assert(says("Monaco"));
  /* a channel list that grows keeps the focused card */
  press(K_RIGHT);
  hit(3, "Eleven", "F1 Review", 1, -60);
  hits[4] = hits[1];
  hits[1] = hits[3];
  hits[3] = hits[4];
  nhits = 4;
  liveVersion++;
  wait_s(.3);
  assert(S.nlive == 4 && S.li == 1 && !strcmp(searchScreen.focused()->id, "ch:Arena"));
  /* and it goes while the focus is on it: to the titles */
  nhits = 0;
  liveVersion++;
  wait_s(.3);
  assert(S.zone == RESULTS && !S.nlive);
  /* the finder is asked again only when it could answer differently */
  int n = liveQueries;
  wait_s(1);
  assert(liveQueries <= n + 1); /* (the minute may turn) */
  /* more than fit are bounded, and no titles at all is no problem */
  fresh(1);
  liveOn = 1;
  for (int k = 0; k < 12; k++) {
    char c[24];
    snprintf(c, sizeof c, "News %d", k);
    hit(k, c, "", 0, 0);
  }
  nhits = 12;
  type("news");
  press(K_OK);
  frame();
  answer_all(nothing);
  wait_s(.3);
  assert(S.nlive == LMAX && S.zone == LIVE && !says("No results")); /* OK found channels only */
  for (int k = 0; k < 12; k++)
    press(K_RIGHT);
  assert(S.li == LMAX - 1);
  wait_s(1);
  int last = said_at("News 7");
  assert(last >= 0 && said[last].x > RIGHT_X && said[last].x < SB_W);
  type("x");
  nhits = 0;
  wait_s(.3);
  assert(!S.nlive);
  n = wants;
  for (int k = 0; k < 5; k++)
    searchScreen.text("\b");
  wait_s(3);
  assert(!S.q[0] && wants == n); /* history is on screen: nothing is loaded for it */
  /* the pointer */
  nhits = 3;
  type("news");
  wait_s(.5);
  i = spot_of(live_focus, 1);
  assert(i >= 0);
  hover = 1;
  float x = S.liveX.v;
  spot[i].focus(1, 0);
  wait_s(.5);
  assert(S.zone == LIVE && S.li == 1 && S.liveX.v == x);
  hover = 0;
  /* in a right-to-left language */
  rtl = 1;
  frame();
  i = spot_of(live_focus, 0);
  int j = spot_of(live_focus, 1);
  assert(i >= 0 && j >= 0 && spot[i].x > spot[j].x);
}

static void test_channel_in_titles(void) { /* an addon's own search can send channels: they tune in as well */
  static const char *const A[] = { "Meridian TV" };
  fresh(1);
  type("meridian");
  press(K_OK);
  ItemList *l = titles(A, 1, "ch");
  snprintf(l->items[0].type, sizeof l->items[0].type, "tv");
  answer(waiting(0), l);
  frame();
  assert(S.zone == RESULTS && press(K_OK) && listed == 1 && !opened);
}

static void test_history(void) {
  fresh(1);
  const char *longOne = "властелин колец две крепости"; /* 53 bytes */
  searchScreen.text(longOne);
  assert(!strcmp(S.q, longOne));
  press(K_OK);
  assert(saves == 1 && cJSON_GetArraySize(saved) == 1);
  char most[200] = "";
  for (int i = 0; i < 50; i++)
    strcat(most, "é");
  set_q("");
  frame();
  assert(says("Recent searches") && says(longOne) && says("Turn off and clear history"));
  searchScreen.text(most);
  assert(strlen(S.q) == QCAP - 2 && !strncmp(S.q, most, QCAP - 2)); /* whole letters */
  frame();
  set_q("");
  for (int i = 0; i < 12 && S.zone == KEYS; i++)
    press(K_RIGHT);
  assert(S.zone == HISTORY && press(K_OK) && !strcmp(S.q, longOne));
  /* switched off: nothing is kept, and what was kept is gone */
  set_q("");
  for (int i = 0; i < 12 && S.zone == KEYS; i++)
    press(K_RIGHT);
  for (int i = 0; i < 6; i++)
    press(K_DOWN);
  press(K_OK);
  assert(!strcmp(historyOff, "true") && !cJSON_GetArraySize(saved) && !recent.n);
  type("quiet");
  press(K_OK);
  assert(!recent.n && !cJSON_GetArraySize(saved));
}

static void test_other_profile(void) {
  static const char *const A[] = { "Secret Film" };
  fresh(1);
  liveOn = 1;
  hit(0, "Secret TV", "", 0, 0);
  nhits = 1;
  type("secret");
  press(K_OK);
  answer(waiting(0), titles(A, 1, "a"));
  frame();
  int open = waiting(-1);
  scope++;
  cJSON_Delete(saved);
  saved = NULL; /* the other profile has none */
  open_result(&S.items.items[0]); /* a press that was already on its way */
  assert(!opened && !saved);
  searchScreen.leave();
  searchScreen.enter(NULL);
  assert(req[open].dropped && !S.q[0] && !S.items.n && !S.nlive && !recent.n);
  type("secret");
  wait_s(.5);
  assert(!S.items.n); /* not from memory either */
}

static void test_phone_page(void) { /* what screens/phone_search.c uses */
  static const char *const A[] = { "Alien A", "Alien B", "Alien C", "Alien D", "Alien E", "Alien F" };
  static const char *const B[] = { "Alien" };
  fresh(40);
  touch = liveOn = nhits = 1;
  hit(0, "Alien TV", "", 0, 0);
  search_set_query("alien");
  search_now();
  answer(waiting(0), titles(A, 6, "a"));
  frame();
  assert(cats_asked(0) == NGROUP && !S.nlive && !wants); /* it has no place for channels, so none are looked for */
  search_shown(6);
  frame();
  assert(cats_asked(0) == NGROUP * 2);
  answer(waiting(-1), titles(B, 1, "tt"));
  assert(!strcmp(first(6), "Alien")); /* scrolled: what is under the finger stays there */
  fresh(1);
  touch = 1;
  search_set_query("alien");
  search_now();
  assert(!search_failed());
  answer_all(failure);
  assert(search_failed());
  search_retry();
  assert(search_busy() && resets == 1);
}

int main(int argc, char **argv) {
  int low = argc > 2 && !strcmp(argv[2], "low");
  assert(argc > 1 && freopen(argv[1], "w", stderr)); /* the log, read by run.sh */
  setenv("SB_CLEAN_SHOT", "1", 1); /* no QR code and no warm-up requests */
  setenv("TZ", "UTC", 1);
  searchScreen.enter(NULL);
  if (low) {
    memory = 1000;
    test_groups(1);
  } else {
    test_typing();
    test_groups(0);
    test_no_reshuffle();
    test_near_end();
    test_leave_and_return();
    test_failure();
    test_nothing_found();
    test_focus_order();
    test_live();
    test_channel_in_titles();
    test_history();
    test_other_profile();
    test_phone_page();
  }
  fresh(0);
  searchScreen.leave();
  smem_clear();
  cJSON_Delete(saved);
  fflush(stderr);
  printf("Search flow%s passed\n", low ? " on a small device" : "");
  return 0;
}
