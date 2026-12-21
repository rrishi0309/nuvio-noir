/* Run Home's real key handling and rebuilds with delayed addon replies. */
#define SB_BOARD_NAV_TEST 1
#include "../../src/screens/board.c"
#include <assert.h>

Scr SCR = SCR_HOME;
TopNav topNav;
unsigned anim_moves;
int app_splash_done = 1;
static unsigned scope = 1;
static int billboard = 1, picks = 1, reversed, held, pinned, cw;
static void *pending[2];

static void cards(ItemList *l, int count, const char *prefix) {
  *l = (ItemList){ .items = calloc(count, sizeof(Item)), .n = count, .total = count };
  assert(l->items);
  for (int i = 0; i < count; ++i)
    snprintf(l->items[i].id, sizeof l->items[i].id, "%s%d", prefix, i);
}
int recs_billboard_k(int pg, ItemList *l) {
  *l = (ItemList){ 0 };
  if (billboard)
    cards(l, 1, "hero");
  return l->n;
}
int recs_rows_k(int pg) { return picks; }
int recs_row_info_k(int pg, int i, char *title, size_t cap, int *rank, int *count) {
  snprintf(title, cap, "Row %d", picks - i);
  *rank = 0;
  *count = 3;
  return 1;
}
int recs_row_items_k(int pg, int i, ItemList *l) {
  cards(l, 3, "pick");
  return l->n;
}
int sb_home_defs_all(CatalogDef *out, int max) {
  assert(max >= 2);
  out[reversed] = (CatalogDef){ .title = "Trending", .type = "movie", .url = "A", .skip = 1 };
  out[!reversed] = (CatalogDef){ .title = "Trending", .type = "movie", .url = "B", .skip = 1 };
  return 2;
}
void sb_catalog_url(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  if (!strcmp(url, "pin")) {
    static int loaded;
    if (!loaded++) {
      ItemList *l = calloc(1, sizeof *l);
      cards(l, 2, "pin");
      cb(l, 1, ud);
    }
    return;
  }
  assert(cb == on_home_catalog && (*url == 'A' || *url == 'B'));
  pending[*url - 'A'] = ud;
}
static void answer(int source) {
  ItemList *l = calloc(1, sizeof *l);
  assert(l && pending[source]);
  cards(l, 16, source ? "B" : "A");
  on_home_catalog(l, 0, pending[source]);
  pending[source] = NULL;
}
static void refresh(Board *b) {
  load_catalog_rows(b, 0, 0);
  rows_window(b);
}
static void check_late_rows(Board *b) {
  /* Continue Watching and an earlier catalogue arrive during a glide. */
  tween_set(&b->hostY, -3 * row_h(&b->rows[1]));
  tween_to(&b->hostY, -4 * row_h(&b->rows[1]), GLIDE_DUR, GLIDE_EASE);
  tween_tick(&b->hostY, .05f);
  Tween before = b->hostY;
  cw = 1;
  board_cw_refresh(b);
  assert(b->hostY.v == before.v - row_h(&b->rows[0]));
  assert(b->hostY.to == before.to - row_h(&b->rows[0]) && b->hostY.velocity == before.velocity);
  cw = 0;
  board_cw_refresh(b);
  assert(fabsf(b->hostY.v - before.v) < .001f && b->hostY.to == before.to);
  assert(b->hostY.on && b->hostY.velocity == before.velocity);
}
static int tuned;
void player_choose_best(const char *t, const char *id, const char *vid) {
  assert(!strcmp(t, "tv") && !strcmp(id, "ch1") && !strcmp(vid, id));
  tuned++;
}
static int opened;
static void live_shelf(void) {
  Board *b = &boards[B_LIVE];
  b->n = 1;
  b->kind = 1;
  b->winRow = -1;
  Row *r = &b->rows[0];
  r->hasDef = r->def.skip = 1;
  strcpy(r->def.type, "movie");
  ItemList *home = calloc(1, sizeof *home);
  cards(home, 16, "film");
  home->total = 100;
  on_catalog(home, 1, tok(b, 0));
  assert(r->more && r->skipAt == 16);
  strcpy(r->def.type, "tv");
  ItemList *l = calloc(1, sizeof *l);
  cards(l, 20, "ch");
  l->total = 100;
  on_catalog(l, 0, tok(b, 0));
  assert(r->more && r->skipAt == 20);
  strcpy(r->items.items[1].type, "tv");
  r->col = 1;
  assert(board_key(b, K_PLAY) && tuned == 1);
  r->paging = 1;
  l = calloc(1, sizeof *l);
  cards(l, 3, "ch");
  strcpy(l->items[0].id, "ch20");
  strcpy(l->items[1].id, "ch21");
  on_page(l, 1, tok(b, 0));
  assert(r->items.n == 22 && !strcmp(r->items.items[20].id, "ch20"));
  assert(r->col == 1 && r->skipAt == 23 && r->more);
  strcpy(r->title, "Formula 1");
  BoardChoice jump;
  b->rowScope = scope;
  b->built = 1;
  assert(!board_live_shortcuts(&jump, 1));
  SCR = SCR_DISC;
  discBoard = B_LIVE;
  assert(board_live_shortcuts(&jump, 1) == 1 && !strcmp(jump.title, r->title));
  board_live_open(jump.key);
  assert(opened == 1);
  r->hidden = 1;
  assert(!board_live_shortcuts(&jump, 1));
  r->resolved = 0;
  assert(board_live_shortcuts(&jump, 1) == 1); /* a later, unfetched sports row */
  r->hidden = 0;
  b->gen++;
  board_live_open(jump.key);
  assert(opened == 1);
  b->rowScope++;
  assert(!board_live_shortcuts(&jump, 1));
  discBoard = 1;
  SCR = SCR_HOME;
  row_clear(r);
}
/* The Live TV tab: its buttons come first, then the channels last watched. */
static int sport, finding, choices, playing, nrecent;
static unsigned saved = 1;
static char recent[3][8], added[4][64];
static void live_tab(void) {
  Board *b = &boards[B_LIVE];
  memset(b, 0, sizeof *b);
  b->kind = 1;
  b->dtype = 5;
  b->winRow = -1;
  discBoard = B_LIVE;
  SCR = SCR_DISC;
  strcpy(recent[0], "one");
  strcpy(recent[1], "two");
  nrecent = 2;
  load_catalog_rows(b, 1, 0);
  assert(b->n == 2 && b->rows[0].strip && b->rows[1].recent && b->rows[1].items.n == 2);
  assert(!b->rowIdx && !focused_of(b)); /* no channel, so OK cannot open one by accident */
  board_key(b, K_OK);
  board_key(b, K_RIGHT);
  board_key(b, K_OK);
  board_key(b, K_RIGHT);
  board_key(b, K_OK);
  assert(sport == 1 && finding == 1 && choices == 1);
  board_key(b, K_RIGHT); /* the last one */
  assert(!b->rowIdx && b->rows[0].col == 2);
  board_key(b, K_DOWN);
  assert(b->rowIdx == 1 && !strcmp(focused_of(b)->id, "one"));
  board_key(b, K_RIGHT);
  assert(!strcmp(focused_of(b)->id, "two"));
  /* It is watched: the row waits for the player to close, and the highlight goes with the channel. */
  strcpy(recent[0], "two");
  strcpy(recent[1], "one");
  saved++;
  playing = 1;
  live_recent_tick(b);
  assert(!strcmp(b->rows[1].items.items[0].id, "one"));
  playing = 0;
  live_recent_tick(b);
  assert(!strcmp(b->rows[1].items.items[0].id, "two") && !strcmp(focused_of(b)->id, "two") && !b->rows[1].col);
  /* The same page built again keeps the highlight; cleared, the row goes. */
  load_catalog_rows(b, 1, 0);
  assert(b->rowIdx == 1 && !strcmp(focused_of(b)->id, "two"));
  /* What the player does not know comes from the card. */
  strcpy(b->rows[1].items.items[0].name, "Card name");
  strcpy(b->rows[1].items.items[0].logo, "card.png");
  b->built = 1;
  board_channel_watched("two", "", "", "");
  assert(!strcmp(added[0], "two") && !strcmp(added[1], "Card name") && !strcmp(added[2], "card.png") && !*added[3]);
  board_channel_watched("two", "Own name", "own.png", "own.jpg");
  assert(!strcmp(added[1], "Own name") && !strcmp(added[2], "own.png") && !strcmp(added[3], "own.jpg"));
  b->rowScope++; /* another profile's rows are never read */
  board_channel_watched("two", "", "", "");
  assert(!*added[1] && !*added[2]);
  b->rowScope--;
  nrecent = 0;
  saved++;
  live_recent_tick(b);
  assert(b->rows[1].hidden && first_visible_row(b, 1, 1) < 0);
  for (int i = 0; i < b->n; i++)
    row_clear(&b->rows[i]);
  memset(b, 0, sizeof *b);
  discBoard = 1;
  SCR = SCR_HOME;
}
/* Continue Watching changes under the focus: "a b c" is what it holds, newest first */
static const char *watching = "";
static void now_watching(Board *b, const char *ids, int whole) {
  watching = ids;
  if (whole)
    refresh(b);
  else
    board_cw_refresh(b);
}
static const char *resting(Board *b) {
  Row *r = board_cw_find(b);
  assert(r->off.to == r->col * step_of(r) && r->pos.to == (float)r->col);
  return r->items.n ? r->items.items[r->col].id : "";
}
static void continue_watching(void) {
  for (int whole = 0; whole < 2; whole++) { /* in place, and with every row of the page made again */
    Board *b = &boards[0];
    scope++;
    cw = 2;
    billboard = 0;
    picks = 1;
    topNav.active = 0;
    now_watching(b, "a b c d e", 1);
    assert(b->rows[0].isCw && !b->rows[0].hidden && b->rowIdx == 0 && !spotOn(b));
    /* nothing pressed yet: the phone's newest title comes first and the page opens on it */
    now_watching(b, "p a b c d e", whole);
    assert(!strcmp(resting(b), "p"));
    now_watching(b, "a b c d e", whole);
    assert(key_home(K_RIGHT) && key_home(K_RIGHT) && !strcmp(resting(b), "c"));
    b->expRow = 0;
    b->expCol = 2;
    /* played: it goes first and keeps the focus, its card neither popping nor shutting */
    now_watching(b, "c a b d e", whole);
    assert(!strcmp(resting(b), "c") && b->rows[0].col == 0 && b->rowIdx == 0);
    assert(b->rows[0].popCol == 0 && b->expRow == 0 && b->expCol == 0);
    /* another device plays two others */
    now_watching(b, "e x c a b d", whole);
    assert(!strcmp(resting(b), "c") && b->rows[0].col == 2);
    /* gone: the one that followed it; the last one gone: the one before */
    now_watching(b, "e x a b d", whole);
    assert(!strcmp(resting(b), "a"));
    now_watching(b, "d e x b", whole);
    assert(!strcmp(resting(b), "b"));
    now_watching(b, "d e x", whole);
    assert(!strcmp(resting(b), "x"));
    now_watching(b, "q r", whole);
    assert(!strcmp(resting(b), "q")); /* none of them left */
    /* the focus further down: the row at its start stays there, one moved along keeps its title */
    assert(key_home(K_DOWN) && b->rowIdx > 0);
    now_watching(b, "n q r", whole);
    assert(!strcmp(resting(b), "n") && b->rowIdx > 0);
    b->rows[0].col = 1;
    tween_set(&b->rows[0].off, step_of(&b->rows[0]));
    tween_set(&b->rows[0].pos, 1);
    now_watching(b, "r n q", whole);
    assert(!strcmp(resting(b), "q") && b->rows[0].col == 2);
    for (int i = 0; i < b->n; ++i)
      row_clear(&b->rows[i]);
    b->n = 0;
  }
  cw = 0;
  puts("Continue Watching holds the focus");
}
int main(void) {
  live_shelf();
  live_tab();
  continue_watching();
  scope++;
  billboard = 1;
  Board *b = &boards[0];
  refresh(b);
  assert(spotOn(b));
  assert(key_home(K_DOWN) && key_home(K_RIGHT));
  assert(!spotOn(b) && b->rowIdx == 1 && b->rows[1].col == 1);
  refresh(b);
  assert(!spotOn(b) && b->rowIdx == 1 && b->rows[1].col == 1);
  /* Insert recommendations above the selected row while an arrow is held. */
  held = 1;
  picks = 4;
  refresh(b);
  assert(!spotOn(b) && b->rowIdx == 4 && b->rows[4].col == 1);
  assert(b->hostY.v == -3 * row_h(&b->rows[1]));
  answer(1);
  assert(key_home(K_DOWN) && key_home(K_RIGHT));
  check_late_rows(b);
  float before = b->hostY.v;
  answer(0);
  assert(b->hostY.v == before - row_h(&b->rows[5]));
  assert(!strcmp(focused_of(b)->id, "B1"));
  assert(adjacent_row(b) == 5);
  void *old = (void *)b->rows[b->rowIdx].homeRequest;
  reversed = 1;
  refresh(b);
  assert(!spotOn(b) && b->rowIdx == 5 && !strcmp(focused_of(b)->id, "B1"));
  assert(!home_reply(old) && home_reply((void *)b->rows[5].homeRequest));
  answer(0);
  assert(adjacent_row(b) == 6);
  assert(key_home(K_UP) && b->rowIdx == 4);
  held = 0;
  assert(!key_home(K_BACK) && spotOn(b));
  /* A different profile starts fresh. A late billboard can't take the first row. */
  scope++;
  billboard = 0;
  refresh(b);
  assert(!spotOn(b) && b->rowIdx == 0 && !b->rows[5].items.n);
  board_from_bar();
  assert(b->rowIdx == 1 && b->rows[1].col == 0);
  billboard = 1;
  refresh(b);
  assert(!spotOn(b) && b->rowIdx == 1);
  assert(key_home(K_UP) && spotOn(b));
  pinned = 1;
  picks = 1;
  refresh(b);
  assert(key_home(K_DOWN) && key_home(K_DOWN) && key_home(K_RIGHT));
  assert(!strcmp(focused_of(b)->id, "pin1"));
  refresh(b);
  assert(!spotOn(b) && !strcmp(focused_of(b)->id, "pin1"));
  for (int i = 0; i < b->n; ++i)
    row_clear(&b->rows[i]);
  puts("Home arrows, refresh, delayed shelves and profile changes passed");
}

int app_key_held(void) { return held; }
unsigned store_scope_serial(void) { return scope; }
double app_now(void) { return 1; }
int text_line_height(int px) { return px; }
void itemlist_clear(ItemList *l) { free(l->items); *l = (ItemList){ 0 }; }
void itemlist_free(ItemList *l) { itemlist_clear(l); free(l); }
int lib_cw_items_k(ItemList *out, int kind) {
  *out = (ItemList){ 0 };
  if (cw == 1)
    cards(out, 1, "cw");
  else if (cw) {
    int n = ((int)strlen(watching) + 1) / 2;
    cards(out, n, "");
    for (int i = 0; i < n; i++)
      snprintf(out->items[i].id, sizeof out->items[i].id, "%c", watching[2 * i]);
  }
  return out->n;
}
const char *T(const char *en) { return en; }
const char *store_get(const char *k, const char *def) { return def; }
cJSON *store_node(const char *k) { return NULL; }
int app_ptr_hold(void) { return 0; }
int form_touch(void) { return 0; }
int plat_mem_total_mb(void) { return 1024; }
unsigned recs_version(void) { return 1; }
unsigned lib_version(void) { return 1; }
unsigned lib_anime_version(void) { return 1; }
void focus_pop(FocusPop *p) {}
void nudge_start(Nudge *n, int key) {}
void topnav_focus(void) { topNav.active = 1; }
void accent_scope(const char *id, const char *poster, const char *logo) {}
void accent_tint_fetch(const char *id, const char *poster, const char *logo) {}
const char *sb_poster_of(const Item *it, char *buf, size_t cap) { return ""; }
const char *sb_logo_of(const Item *it, char *buf, size_t cap) { return ""; }
int net_link_down(void) { return 0; }
void net_link_reset(void) {}
int sb_pinned_defs(CatalogDef *out, int max) {
  if (pinned)
    out[0] = (CatalogDef){ .title = "Pinned", .type = "movie", .url = "pin" };
  return pinned;
}
void sb_catalog_page(const CatalogDef *d, int skip, void (*cb)(ItemList *, int, void *), void *ud) { assert(0); }

/* The board also hosts other tabs. No requests to them should be made. */
void app_go(Scr s, const void *p, int clear) {
  assert(s == SCR_CAT && !clear && !strcmp(((const CatParams *)p)->title, "Formula 1"));
  opened++;
}
void app_open_item(const Item *it) { assert(0); }
void board_live_options(void) { choices++; }
void sports_open(void) { sport++; }
void live_find_open(void) { finding++; }
int player_open(void) { return playing; }
unsigned store_serial(void) { return saved; }
int recent_channels(Item *out, int max) {
  assert(max >= nrecent);
  for (int i = 0; i < nrecent; i++) {
    out[i] = (Item){ .type = "tv", .name = "Channel" };
    strcpy(out[i].id, recent[i]);
  }
  return nrecent;
}
void recent_channel_add(const char *id, const char *name, const char *logo, const char *poster) {
  const char *all[] = { id, name, logo, poster };
  for (int i = 0; i < 4; i++)
    snprintf(added[i], sizeof added[i], "%s", all[i]);
}
int livefind_find(const char *id) { return -1; }
int livefind_item(int channel, Item *out) { return 0; }
const Item *catgrid_channel(const char *id) { return NULL; }
int app_anime_on(void) { return 0; }
int anilist_request_count(void) { return 0; }
void anime_meta_ask(const char *type, const char *id) { assert(0); }
void anime_page_ask(const AnimeRow *r, AlCb cb, void *ud) { assert(0); }
int anime_page_billboard(ItemList *out) { return 0; }
int anime_page_def(const AnimeRow *r, CatalogDef *d) { return 0; }
void anime_page_open(void) { assert(0); }
int anime_page_plan(AnimeRow *r, int max, int *mode) { return 0; }
unsigned anime_page_sig(void) { return 0; }
const ColSet *colstore(void) { return NULL; }
void img_prefetch_pri(const char *url, int w, int h) {}
cJSON *lib_all(void) { return NULL; }
int lib_item_is_anime(const cJSON *item) { return 0; }
int lib_watch_again_items(ItemList *l, int noAnime, int max) { return 0; }
int recs_on(void) { return 0; }
int recs_page_ready(int pg) { return 0; }
int tmdb_has_key(void) { return 0; }
const TmdbLoc *tmdb_peek(const char *id) { return NULL; }
void nv_row_key(char out[20], char kind, const char *name, const char *type, const char *id) { assert(0); }
const cJSON *saved_collections(void) { return NULL; }
const char *saved_collection_name(const cJSON *c) { return ""; }
int saved_collection_items(const cJSON *c, ItemList *out) { return 0; }
void sb_fill_item(Item *it, const cJSON *m, const char *type) { assert(0); }
int sb_home_defs(CatalogDef *out, int max) { return 0; }
int sb_all_defs(CatalogDef *out, int max) { return 0; }
int sb_live_defs(CatalogDef *out, int max) { return 0; }
int sb_disc_defs(CatalogDef *out, int max, const char *type, int own) { return 0; }
int sb_kind_defs(CatalogDef *out, int max, const char *type, int low) { return 0; }
int sb_name_defs(const char *title, CatalogDef *out, int max) { return 0; }
int sb_search_defs(const char *q, CatalogDef *out, int max) { return 0; }
int sb_source_def(const char *a, const char *b, const char *t, const char *c, const char *g, const char *s,
                  CatalogDef *d) { return 0; }
void sb_catalog(const CatalogDef *d, void (*cb)(ItemList *, int, void *), void *ud) { assert(0); }
void sb_catalog_url_no_anime(const char *u, const char *t, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  assert(0);
}
