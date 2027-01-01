/* One grid for addon catalogues and native TMDB Discover. Provider order stays in items; view is a local index. */
#include "screens/catgrid.h"
#include "screens/player.h"
#include "screens/streams.h"
#include "core/best.h"
#include "core/tvguide.h"
#include "core/reltime.h"
#include "screens/art.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/store.h"
#include "core/tmdb.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include "ui/img.h"
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define COLS 6
#define POSTER_W 232
#define POSTER_H 348
#define GRID_GAP 56
#define GRID_EDGE ((SB_W - COLS * POSTER_W - (COLS - 1) * GRID_GAP) / 2)
#define ROWH (POSTER_H + 72.0f)
#define GRID_PAD 26 /* clear the zoomed poster and focus ring */
#define GRID_TOP 224
#define TV_TOP (GRID_TOP + 44)
#define TV_ROWS 8
#define TV_ROW_H 96
#define MAX_PROVIDER_FIELDS 16
#define SHEET_ROWS 8

enum { HEADER_FILTERS, HEADER_MORE };
enum {
  FIELD_TYPE, FIELD_GENRE, FIELD_YEAR, FIELD_SORT, FIELD_SCORE_SOURCE, FIELD_SCORE,
  FIELD_VOTES, FIELD_RUNTIME_MIN, FIELD_RUNTIME_MAX, FIELD_UNRATED, FIELD_PROVIDER
};

typedef struct {
  DiscoverQuery query;
  CatalogOrder order, score;
  int floor, includeUnrated;
  char extra[CATALOG_EXTRA_CAP];
  int option[MAX_PROVIDER_FIELDS];
} Filters;

typedef struct {
  const char *name;
  const char **options;
  int noptions, required;
} ProviderField;

static struct {
  CatParams p;
  Filters active, draft;
  ItemList items;
  cJSON *manifest;
  ProviderField provider[MAX_PROVIDER_FIELDS];
  int view[CATALOG_GRID_LIMIT], nview;
  int nprovider, editRow, editScroll, yearNow;
  unsigned orders, editOrders;
  int idx, header, loading, paging, more, failed, skipAt, duplicatePages;
  unsigned gen, request, resolve, tmdbGen, scope, profile;
  int first, guideLoading;
  Item opening, restore;
  double loadT0;
  Tween gridY;
  Timer1 fade, slide;
  Nudge nudge;
  int idFly, idAt;
  double idWait;
} G;

/* Discover's titles carry TMDB ids and the library IMDb ones: what a poster needs to find its marks. By place in G.items */
enum { ID_NEW, ID_ASKED, ID_KNOWN, ID_NONE };
typedef struct {
  unsigned req;
  char tt[16];
  unsigned char state;
} PosterId;
static PosterId posterIds[CATALOG_GRID_LIMIT];
#define ID_FLIGHTS 3
#define ID_REST 0.25 /* seconds the focus stays put before its surroundings are looked up */
#define ID_RETRY 15.0

static Screen filterSheet;
static SGlass filterGlass;
static void ask_page(void);
static void load(void);

int catgrid_is_channels(void) {
  return !G.p.discover && !strcmp(G.p.def.type, "tv");
}

/* An account token refresh can increment the stream serial without changing
   this catalogue. Only keep the list if the same profile still has its addon. */
static int channel_scope_current(void) {
  if (G.profile != store_scope_serial())
    return 0;
  if (G.scope != store_stream_scope()) {
    if (!sb_catalog_manifest(&G.p.def))
      return 0;
    G.scope = store_stream_scope();
  }
  return 1;
}

static void show_channel(void) {
  if (G.first > G.nview - TV_ROWS)
    G.first = G.nview > TV_ROWS ? G.nview - TV_ROWS : 0;
  if (G.idx < G.first)
    G.first = G.idx;
  if (G.idx >= G.first + TV_ROWS)
    G.first = G.idx - TV_ROWS + 1;
}

static const Item *at(int i) {
  return i >= 0 && i < G.nview ? &G.items.items[G.view[i]] : NULL;
}

static const Item *focused_card(void) {
  return !topNav.active && G.header < 0 && app_overlay != &filterSheet ? at(G.idx) : NULL;
}

/* The generic long-press menu assumes the item already has a playable ID. */
static const Item *focused(void) {
  return G.p.discover ? NULL : focused_card();
}

static int same_item(const Item *a, const Item *b) {
  return !strcmp(a->id, b->id) && !strcmp(a->type, b->type);
}

static void update_view(void) {
  const Item *current = at(G.idx);
  const Item *wanted = G.restore.id[0] ? &G.restore : current;
  G.nview = catalog_index(G.items.items, G.items.n, G.view,
                          G.p.discover ? (G.active.query.order == CAT_ORDER_RUNTIME ? CAT_ORDER_RUNTIME
                                                                                   : CAT_ORDER_ORIGINAL)
                                       : G.active.order,
                          G.active.score, G.active.floor, G.active.includeUnrated);
  G.idx = 0;
  for (int i = 0; wanted && i < G.nview; i++)
    if (same_item(at(i), wanted)) {
      G.idx = i;
      G.restore.id[0] = 0;
      break;
    }
  if (catgrid_is_channels())
    show_channel();
  if (!G.nview || G.idx < COLS)
    tween_set(&G.gridY, 0);
}

static void on_page(ItemList *page, int lastPage, void *ud) {
  if ((unsigned)(uintptr_t)ud != G.gen || (catgrid_is_channels() && !channel_scope_current())) {
    itemlist_free(page);
    return;
  }
  G.paging = 0;
  G.request = 0;
  int oldCount = G.items.n;
  int added = page ? catalog_append(&G.items, page) : -1;
  if (added < 0) {
    G.failed = 1;
    G.loading = 0;
    if (!G.nview && G.header < 0)
      G.header = HEADER_MORE;
    itemlist_free(page);
    return;
  }
  for (int i = oldCount; i < G.items.n; i++)
    for (int order = CAT_ORDER_POPULARITY; order < CAT_ORDER_COUNT; order++)
      if (catalog_has_order(&G.items.items[i].catalog, (CatalogOrder)order))
        G.orders |= 1u << order;
  update_view();
  int raw = page->total;
  if (G.p.discover)
    G.more = raw > 0 && G.skipAt++ < lastPage;
  else if (raw > INT_MAX - G.skipAt)
    G.more = 0;
  else {
    G.skipAt += raw;
    G.more = G.p.def.skip && raw > 0; /* some addons report hasMore=false before the end */
  }
  G.duplicatePages = added ? 0 : G.duplicatePages + 1;
  if (G.items.n >= CATALOG_GRID_LIMIT || G.duplicatePages >= 3)
    G.more = 0;
  if (!G.more)
    G.restore.id[0] = 0;
  if (G.header == HEADER_MORE && (!G.more || (!oldCount && G.nview)))
    G.header = G.nview ? -1 : HEADER_FILTERS;
  if (G.loading)
    timer_start(&G.fade, 0.24f);
  G.loading = 0;
  itemlist_free(page);
}

static void on_discover(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != G.gen)
    return;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  int last = 0;
  ItemList *items = j ? discover_parse(j, G.active.query.tv, G.skipAt, &last) : NULL;
  net_json_free(j);
  on_page(items, last, ud);
}

static void ask_page(void) {
  if (G.paging || !G.more || (G.p.discover && !tmdb_has_user_key()))
    return;
  G.paging = 1;
  G.failed = 0;
  void *ud = (void *)(uintptr_t)G.gen;
  if (G.p.discover) {
    char path[384];
    const char *lang = i18n_lang();
    if (discover_path(path, sizeof path, &G.active.query, !strcmp(lang, "pt") ? "pt-BR" : lang, G.skipAt))
      G.request = tmdb_request(path, on_discover, ud);
    if (!G.request)
      on_page(NULL, 0, ud);
  } else {
    CatalogDef def = G.p.def;
    memcpy(def.extra, G.active.extra, sizeof def.extra);
    G.request = sb_catalog_grid_page(&def, G.skipAt, on_page, ud);
  }
}

const Item *catgrid_channel(const char *id) {
  for (int i = 0; catgrid_is_channels() && channel_scope_current() && i < G.nview; i++)
    if (!strcmp(at(i)->id, id))
      return at(i);
  return NULL;
}
int catgrid_channel_step(const char *id, int step, Item *out) {
  if (!catgrid_is_channels() || !channel_scope_current() || !id || !*id || !out || (step != 1 && step != -1))
    return 0;
  int current = 0;
  while (current < G.nview && strcmp(at(current)->id, id))
    current++;
  if (current == G.nview)
    return 0;
  for (int n = 1; n < G.nview; n++) {
    int j = (current + n * step + G.nview) % G.nview;
    const Item *it = at(j);
    if (*it->id && !strcmp(it->type, "tv") && strcmp(it->id, id)) {
      *out = *it;
      G.idx = j;
      G.restore.id[0] = 0;
      show_channel();
      if (step > 0 && G.nview - j <= TV_ROWS && !G.failed && G.active.order == CAT_ORDER_ORIGINAL)
        ask_page();
      return 1;
    }
  }
  return 0;
}

static void cancel_requests(void) {
  tvguide_reset();
  G.first = G.guideLoading = 0;
  G.gen++;
  if (G.request)
    net_cancel(G.request);
  if (G.resolve)
    net_cancel(G.resolve);
  G.request = G.resolve = 0;
  for (int i = 0; i < CATALOG_GRID_LIMIT; i++)
    if (posterIds[i].state == ID_ASKED && posterIds[i].req)
      net_cancel(posterIds[i].req);
  memset(posterIds, 0, sizeof posterIds);
  G.idFly = 0;
}

static void load(void) {
  cancel_requests();
  itemlist_clear(&G.items);
  G.idx = G.nview = G.orders = 0;
  G.skipAt = G.p.discover ? 1 : 0;
  G.more = !G.p.discover || tmdb_has_user_key();
  G.paging = G.failed = G.duplicatePages = 0;
  G.loading = G.more;
  G.loadT0 = app_now();
  tween_set(&G.gridY, 0);
  ask_page();
}

static Filters defaults(void) {
  Filters f = { .query = { .tv = G.p.tv, .order = CAT_ORDER_POPULARITY }, .score = CAT_ORDER_IMDB };
  memcpy(f.extra, G.p.def.extra, sizeof f.extra);
  for (int i = 0; i < G.nprovider; i++) {
    const ProviderField *p = &G.provider[i];
    f.option[i] = -1;
    for (int j = 0; j < p->noptions; j++)
      if (catalog_extra_selected(f.extra, p->name, p->options[j])) {
        f.option[i] = j;
        break;
      }
    if (p->required && f.option[i] < 0) {
      char without[CATALOG_EXTRA_CAP];
      memcpy(without, f.extra, sizeof without);
      if (catalog_extra_replace(without, p->name, NULL) && !strcmp(without, f.extra) &&
          catalog_extra_replace(f.extra, p->name, p->options[0]))
        f.option[i] = 0;
    }
  }
  return f;
}

static void provider_clear(void) {
  for (int i = 0; i < G.nprovider; i++)
    free(G.provider[i].options);
  G.nprovider = 0;
  cJSON_Delete(G.manifest);
  G.manifest = NULL;
}

static void provider_fields(void) {
  const cJSON *e;
  cJSON_ArrayForEach(e, js_arr(G.manifest, "extra")) {
    if (G.nprovider == MAX_PROVIDER_FIELDS)
      break;
    const char *name = js_str(e, "name", "");
    const cJSON *opts = NULL;
    int req = 0;
    if (!*name || !strcmp(name, "skip") || !strcmp(name, "search") || (G.p.def.epg && !strcmp(name, "date")) ||
        !addon_cat_extra(G.manifest, name, &req, &opts, NULL) || !opts)
      continue;
    int existing = 0;
    while (existing < G.nprovider && strcmp(name, G.provider[existing].name))
      existing++;
    if (existing < G.nprovider)
      continue;
    const char **options = calloc((size_t)cJSON_GetArraySize(opts), sizeof *options);
    if (!options)
      continue;
    const cJSON *v;
    int count = 0;
    cJSON_ArrayForEach(v, opts) {
      char extra[CATALOG_EXTRA_CAP] = "";
      if (cJSON_IsString(v) && catalog_extra_replace(extra, name, v->valuestring))
        options[count++] = v->valuestring;
    }
    if (count)
      G.provider[G.nprovider++] = (ProviderField){ name, options, count, req };
    else
      free(options);
  }
}

static const char *preset_key(int tv) {
  return tv ? "discoverTV" : "discoverMovie";
}

static DiscoverQuery last_query(int tv) {
  return discover_restore(store_node(preset_key(tv)), tv);
}

static void enter(const void *pp) {
  bg_clear();
  if (pp) {
    G.p = *(const CatParams *)pp;
    G.scope = store_stream_scope();
    G.profile = store_scope_serial();
    provider_clear();
    G.manifest = G.p.discover ? NULL : cJSON_Duplicate(sb_catalog_manifest(&G.p.def), 1);
    provider_fields();
    G.active = defaults();
    if (G.p.discover)
      G.active.query = last_query(G.p.tv);
    G.restore = (Item){ 0 };
    if (catgrid_is_channels() && G.p.channel[0]) {
      snprintf(G.restore.id, sizeof G.restore.id, "%s", G.p.channel);
      strcpy(G.restore.type, "tv");
    }
    G.header = G.p.discover ? HEADER_FILTERS : -1;
    G.tmdbGen = G.p.discover ? tmdb_generation() : 0;
    load();
  } else if (G.p.discover && G.tmdbGen != tmdb_generation()) {
    G.tmdbGen = tmdb_generation();
    load();
  }
}

int catgrid_discover_available(void) {
  return tmdb_has_user_key();
}

int catgrid_is_discover(void) {
  return G.p.discover;
}

void catgrid_open_discover(int tv) {
  CatParams p = { .discover = 1, .tv = tv != 0 };
  app_go(SCR_CAT, &p, 0);
}

static void open_detail(const Item *it) {
  DetailParams p = { .it = *it };
  app_go(SCR_DETAIL, &p, 0);
}

static int imdb_id(const char *id, size_t cap) {
  return id[0] == 't' && id[1] == 't' && id[2] && strlen(id) < cap && !id[2 + strspn(id + 2, "0123456789")];
}
static unsigned ask_ids(const Item *it, NetCb cb, void *ud) {
  char path[96];
  snprintf(path, sizeof path, "/%s/%s/external_ids", !strcmp(it->type, "series") ? "tv" : "movie", it->id + 5);
  return tmdb_request(path, cb, ud);
}

static void on_poster_id(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  unsigned u = (unsigned)(uintptr_t)ud, i = u % CATALOG_GRID_LIMIT;
  if (u / CATALOG_GRID_LIMIT != G.gen % (UINT_MAX / CATALOG_GRID_LIMIT) || posterIds[i].state != ID_ASKED)
    return;
  PosterId *p = &posterIds[i];
  p->req = 0;
  G.idFly--;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  const char *id = js_str(j, "imdb_id", "");
  if (imdb_id(id, sizeof p->tt)) {
    snprintf(p->tt, sizeof p->tt, "%s", id);
    p->state = ID_KNOWN;
  } else if (j || status == 404)
    p->state = ID_NONE;
  else {
    p->state = ID_NEW;
    G.idWait = app_now() + ID_RETRY;
  }
  net_json_free(j);
}

/* the posters on screen, the focused row first: a few at a time, and none while the focus is on the move */
static void ids_ahead(void) {
  if (!G.p.discover || !G.nview)
    return;
  double now = app_now();
  if (G.idAt != G.idx) {
    G.idAt = G.idx;
    if (G.idWait < now + ID_REST)
      G.idWait = now + ID_REST;
  }
  if (G.resolve)
    return;
  static const int rows[] = { 0, 1, -1, 2 };
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < COLS; c++) {
      int i = (G.idx / COLS + rows[r]) * COLS + c;
      if (i < 0 || i >= G.nview || strncmp(at(i)->id, "tmdb:", 5))
        continue;
      if (G.idFly >= ID_FLIGHTS || now < G.idWait)
        return;
      PosterId *p = &posterIds[G.view[i]];
      if (p->state != ID_NEW)
        continue;
      p->state = ID_ASKED;
      G.idFly++;
      unsigned tag = G.gen % (UINT_MAX / CATALOG_GRID_LIMIT) * CATALOG_GRID_LIMIT + (unsigned)G.view[i];
      unsigned req = ask_ids(at(i), on_poster_id, (void *)(uintptr_t)tag);
      if (p->state != ID_ASKED)
        continue; /* answered at once */
      p->req = req;
      if (!req) {
        p->state = ID_NEW;
        G.idFly--;
        G.idWait = now + ID_RETRY;
      }
    }
}

/* the title as the library knows it, in own; NULL when it isn't there, or not known yet */
static const Item *library_item(int i, Item *own) {
  const PosterId *p = &posterIds[G.view[i]];
  if (!G.p.discover || p->state != ID_KNOWN || !lib_get(p->tt))
    return NULL;
  *own = *at(i);
  snprintf(own->id, sizeof own->id, "%s", p->tt);
  return own;
}

static void on_external_ids(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if ((unsigned)(uintptr_t)ud != G.gen)
    return;
  G.resolve = 0;
  const Item *it = focused_card();
  if (SCR != SCR_CAT || !it || !same_item(it, &G.opening))
    return;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  const char *id = js_str(j, "imdb_id", "");
  if (imdb_id(id, sizeof G.opening.id)) {
    snprintf(G.opening.id, sizeof G.opening.id, "%s", id);
    net_json_free(j);
    open_detail(&G.opening);
    return;
  }
  net_json_free(j);
  toast(T(status == 200 ? "No compatible title ID found." : "Couldn't open this title. Try again."), 2200, NULL);
}

static void open_it(const Item *it) {
  if (catgrid_is_channels() && !strcmp(it->type, "tv")) {
    if (!channel_scope_current())
      return;
    G.restore.id[0] = 0;
    if (best_on())
      player_choose_best("tv", it->id, it->id);
    else
      streams_show("tv", it->id, it->id, it->name, "");
    return;
  }
  if (!G.p.discover) {
    open_detail(it);
    return;
  }
  if (G.resolve || !tmdb_has_user_key())
    return;
  G.opening = *it;
  G.resolve = ask_ids(it, on_external_ids, (void *)(uintptr_t)G.gen);
  if (!G.resolve)
    toast(T("Couldn't open this title. Try again."), 2200, NULL);
}

static int card_menu(void) {
  return G.p.discover; /* Discover cards keep their native IDs until a title is opened. */
}

static int has_order(CatalogOrder order) {
  return (G.editOrders & (1u << order)) != 0;
}

static int controls(int *rows, int *providers) {
  int n = 0;
  if (G.p.discover) {
    rows[n++] = FIELD_TYPE;
    rows[n++] = FIELD_GENRE;
    rows[n++] = FIELD_YEAR;
    rows[n++] = FIELD_SORT;
    rows[n++] = FIELD_SCORE;
    rows[n++] = FIELD_VOTES;
    rows[n++] = FIELD_RUNTIME_MIN;
    rows[n++] = FIELD_RUNTIME_MAX;
  } else {
    for (int p = 0; p < G.nprovider; p++) {
      providers[n] = p;
      rows[n++] = FIELD_PROVIDER;
    }
    int imdb = has_order(CAT_ORDER_IMDB) || (G.draft.floor && G.draft.score == CAT_ORDER_IMDB);
    int tmdb = has_order(CAT_ORDER_TMDB) || (G.draft.floor && G.draft.score == CAT_ORDER_TMDB);
    rows[n++] = FIELD_SORT;
    if (imdb && tmdb)
      rows[n++] = FIELD_SCORE_SOURCE;
    if (imdb || tmdb) {
      rows[n++] = FIELD_SCORE;
      rows[n++] = FIELD_UNRATED;
    }
  }
  return n;
}

static const char *order_label(CatalogOrder order) {
  switch (order) {
  case CAT_ORDER_POPULARITY:
    return T("Popularity");
  case CAT_ORDER_TMDB:
    return T("TMDB score");
  case CAT_ORDER_VOTES:
    return T("Vote count");
  case CAT_ORDER_YEAR:
    return T("Newest year");
  case CAT_ORDER_RUNTIME:
    return T("Longest runtime (loaded titles)");
  case CAT_ORDER_IMDB:
    return T("IMDb score");
  case CAT_ORDER_NAME:
    return T("A–Z");
  default:
    return T("Original order");
  }
}

static const char *provider_label(const char *name) {
  if (!strcmp(name, "genre"))
    return T("Genre");
  if (!strcmp(name, "sort"))
    return T("Provider sort");
  if (!strcmp(name, "year"))
    return T("Year");
  return name;
}

static int choices(int field, int *v, const char **labels) {
  DiscoverQuery *q = &G.draft.query;
  static const int scores[] = { 0, 6, 7, 8, 9 }, votes[] = { 0, 50, 100, 300, 500, 1000, 5000 };
  static const int minutes[] = { 0, 15, 20, 30, 45, 60, 90, 120, 150, 180, 240 };
  int count = 0;
  if (field == FIELD_GENRE) {
    int n;
    const DiscoverGenre *g = discover_genres(q->tv, &n);
    v[count] = 0;
    labels[count++] = T("Any");
    for (int i = 0; i < n; i++) {
      v[count] = g[i].id;
      labels[count++] = T(g[i].name);
    }
  } else if (field == FIELD_SORT) {
    for (int i = 0; i < CAT_ORDER_COUNT; i++) {
      int available = G.p.discover ? (i >= CAT_ORDER_POPULARITY && i <= CAT_ORDER_YEAR)
                                    : (i == CAT_ORDER_ORIGINAL || has_order((CatalogOrder)i));
      if (available || (i == CAT_ORDER_RUNTIME && has_order(CAT_ORDER_RUNTIME)) ||
          i == (int)(G.p.discover ? q->order : G.draft.order)) {
        v[count] = i;
        labels[count++] = order_label((CatalogOrder)i);
      }
    }
  } else if (field == FIELD_TYPE || field == FIELD_UNRATED) {
    v[0] = 0;
    v[1] = 1;
    labels[0] = field == FIELD_TYPE ? T("Movies") : T("Off");
    labels[1] = field == FIELD_TYPE ? T("TV Shows") : T("On");
    count = 2;
  } else if (field == FIELD_SCORE_SOURCE) {
    v[0] = CAT_ORDER_IMDB;
    v[1] = CAT_ORDER_TMDB;
    labels[0] = "IMDb";
    labels[1] = "TMDB";
    count = 2;
  } else {
    const int *values = scores;
    size_t n = sizeof scores / sizeof *scores;
    if (field == FIELD_VOTES) {
      values = votes;
      n = sizeof votes / sizeof *votes;
    } else if (field == FIELD_RUNTIME_MIN || field == FIELD_RUNTIME_MAX) {
      values = minutes;
      n = sizeof minutes / sizeof *minutes;
    }
    for (size_t i = 0; i < n; i++) {
      v[count] = values[i];
      labels[count++] = values[i] ? NULL : T("Any");
    }
  }
  return count;
}

static int field_get(int field) {
  DiscoverQuery *q = &G.draft.query;
  switch (field) {
  case FIELD_TYPE:
    return q->tv;
  case FIELD_GENRE:
    return q->genre;
  case FIELD_YEAR:
    return q->year;
  case FIELD_SORT:
    return G.p.discover ? q->order : G.draft.order;
  case FIELD_SCORE_SOURCE:
    return G.draft.score;
  case FIELD_SCORE:
    return G.p.discover ? q->minScore : G.draft.floor;
  case FIELD_VOTES:
    return q->minVotes;
  case FIELD_RUNTIME_MIN:
    return q->minRuntime;
  case FIELD_RUNTIME_MAX:
    return q->maxRuntime;
  case FIELD_UNRATED:
    return G.draft.includeUnrated;
  default:
    break;
  }
  return 0;
}

static void field_set(int field, int value) {
  DiscoverQuery *q = &G.draft.query;
  switch (field) {
  case FIELD_TYPE:
    if (q->tv != value)
      *q = last_query(value);
    break;
  case FIELD_GENRE:
    q->genre = value;
    break;
  case FIELD_YEAR:
    q->year = value;
    break;
  case FIELD_SORT:
    if (G.p.discover) {
      q->order = (CatalogOrder)value;
      if (q->order == CAT_ORDER_TMDB && !q->minVotes)
        q->minVotes = 100;
    } else
      G.draft.order = (CatalogOrder)value;
    break;
  case FIELD_SCORE_SOURCE:
    G.draft.score = (CatalogOrder)value;
    break;
  case FIELD_SCORE:
    if (G.p.discover)
      q->minScore = value;
    else
      G.draft.floor = value;
    break;
  case FIELD_VOTES:
    q->minVotes = value;
    break;
  case FIELD_RUNTIME_MIN:
    q->minRuntime = value;
    if (q->maxRuntime && value > q->maxRuntime)
      q->maxRuntime = value;
    break;
  case FIELD_RUNTIME_MAX:
    q->maxRuntime = value;
    if (value && value < q->minRuntime)
      q->minRuntime = value;
    break;
  case FIELD_UNRATED:
    G.draft.includeUnrated = value;
    break;
  default:
    break;
  }
}

static void field_change(int field, const ProviderField *p, int dir) {
  if (field == FIELD_PROVIDER) {
    int *selected = &G.draft.option[p - G.provider];
    int first = p->required ? 0 : -1;
    int next = *selected + dir;
    if (next < first)
      next = p->noptions - 1;
    if (next >= p->noptions)
      next = first;
    if (catalog_extra_replace(G.draft.extra, p->name, next < 0 ? NULL : p->options[next]))
      *selected = next;
    else
      toast(T("These provider filters are too long together."), 2200, NULL);
    return;
  }
  int current = field_get(field);
  if (field == FIELD_YEAR) {
    int year = current ? current - dir : dir > 0 ? G.yearNow + 1 : 1874;
    field_set(field, year >= 1874 && year <= G.yearNow + 1 ? year : 0);
    return;
  }
  int vals[32];
  const char *labels[32];
  int n = choices(field, vals, labels), i = 0;
  while (i < n && vals[i] != current)
    i++;
  if (n)
    field_set(field, vals[i == n ? (dir > 0 ? 0 : n - 1) : (i + dir + n) % n]);
}

static void apply(void) {
  const Item *it = at(G.idx);
  if (it)
    G.restore = *it;
  char before[384], after[384];
  int refresh;
  if (G.p.discover)
    refresh = !discover_path(before, sizeof before, &G.active.query, "en", 1) ||
              !discover_path(after, sizeof after, &G.draft.query, "en", 1) || strcmp(before, after);
  else
    refresh = strcmp(G.active.extra, G.draft.extra) != 0;
  G.active = G.draft;
  if (G.p.discover) {
    cJSON *preset = discover_preset(&G.active.query);
    if (preset)
      store_set_node(preset_key(G.active.query.tv), preset);
  }
  app_overlay = NULL;
  if (refresh) {
    load();
  } else {
    update_view();
    G.restore.id[0] = 0;
  }
}

static void edit_focus(int row, int unused) {
  (void)unused;
  G.editRow = row;
}

static void edit_act(int row, int dir) {
  int rows[MAX_PROVIDER_FIELDS + 8], providers[MAX_PROVIDER_FIELDS + 8];
  int n = controls(rows, providers);
  if (row == n)
    apply();
  else if (row == n + 1) {
    int tv = G.draft.query.tv;
    G.draft = defaults();
    G.draft.query.tv = tv;
    if (!has_order(CAT_ORDER_IMDB) && has_order(CAT_ORDER_TMDB))
      G.draft.score = CAT_ORDER_TMDB;
    G.editRow = G.editScroll = 0;
  } else if (row >= 0 && row < n)
    field_change(rows[row], rows[row] == FIELD_PROVIDER ? &G.provider[providers[row]] : NULL, dir);
}

static int edit_key(int k) {
  int rows[MAX_PROVIDER_FIELDS + 8], providers[MAX_PROVIDER_FIELDS + 8];
  int n = controls(rows, providers);
  if (k == K_BACK) {
    app_overlay = NULL;
    return 1;
  }
  if (k == K_DOWN && G.editRow < n + 1)
    G.editRow++;
  if (k == K_UP && G.editRow > 0)
    G.editRow--;
  if (G.editRow < n) {
    if (G.editRow < G.editScroll)
      G.editScroll = G.editRow;
    if (G.editRow >= G.editScroll + SHEET_ROWS)
      G.editScroll = G.editRow - SHEET_ROWS + 1;
  }
  if (G.editRow >= n && (k == K_LEFT || k == K_RIGHT))
    G.editRow = k == K_LEFT ? n + 1 : n;
  if (k == K_OK || ((k == K_LEFT || k == K_RIGHT) && G.editRow < n))
    edit_act(G.editRow, k == K_LEFT ? -1 : 1);
  return 1;
}

static int more_button(void) {
  return G.more || G.failed;
}

static void open_filters(void) {
  G.draft = G.active;
  G.editOrders = G.orders;
  if (!G.p.discover && G.items.n)
    G.editOrders |= 1u << CAT_ORDER_NAME;
  if (!G.draft.floor && !has_order(CAT_ORDER_IMDB) && has_order(CAT_ORDER_TMDB))
    G.draft.score = CAT_ORDER_TMDB;
  else if (!G.draft.floor && !has_order(G.draft.score) && has_order(CAT_ORDER_IMDB))
    G.draft.score = CAT_ORDER_IMDB;
  G.editRow = G.editScroll = 0;
  time_t now = time(NULL);
  struct tm t;
  G.yearNow = gmtime_r(&now, &t) ? t.tm_year + 1900 : 2026;
  int rows[MAX_PROVIDER_FIELDS + 8], providers[MAX_PROVIDER_FIELDS + 8];
  int n = controls(rows, providers);
  const float w = 780, h = 250 + 69 * (n < SHEET_ROWS ? n : SHEET_ROWS), y = (SB_H - h) / 2;
  float x = app_rtl() ? 88 : SB_W - 88 - w;
  sglass_bake(&filterGlass, x, y, w, h);
  timer_start(&G.slide, 0.23f);
  app_overlay = &filterSheet;
}

static void header_focus(int id, int unused) {
  (void)unused;
  topnav_leave();
  if (catgrid_is_channels())
    G.restore.id[0] = 0;
  G.header = id;
}

static void header_act(int id, int unused) {
  (void)unused;
  header_focus(id, 0);
  if (id == HEADER_FILTERS)
    open_filters();
  else
    ask_page();
}

static int key(int k) {
  if (k == K_BLUE) {
    open_filters(); /* Keep the current poster or header selected beneath the sheet. */
    return 1;
  }
  if (k == K_BACK) {
    cancel_requests();
    itemlist_clear(&G.items);
    provider_clear();
    G.nview = G.paging = G.loading = 0;
    return 0;
  }
  if (catgrid_is_channels() && (k == K_UP || k == K_DOWN || k == K_CH_UP || k == K_CH_DOWN ||
                                ((G.header >= 0 || !G.nview) && (k == K_LEFT || k == K_RIGHT))))
    G.restore.id[0] = 0;
  if (G.header >= 0 || !G.nview) {
    if (k == K_UP)
      topnav_focus();
    else if (k == K_DOWN && G.nview)
      G.header = -1;
    else if (k == K_LEFT)
      G.header = HEADER_FILTERS;
    else if (k == K_RIGHT && more_button())
      G.header = HEADER_MORE;
    else if (k == K_OK)
      header_act(G.header == HEADER_MORE && more_button() ? HEADER_MORE : HEADER_FILTERS, 0);
    return 1;
  }
  if (catgrid_is_channels()) {
    if (k == K_UP && !G.idx)
      G.header = HEADER_FILTERS;
    else if (k == K_DOWN && G.idx + 1 == G.nview && more_button())
      G.header = HEADER_MORE;
    else if (k == K_UP || k == K_DOWN || k == K_CH_UP || k == K_CH_DOWN) {
      G.idx += k == K_UP ? -1 : k == K_DOWN ? 1 : k == K_CH_UP ? -TV_ROWS : TV_ROWS;
      G.idx = G.idx < 0 ? 0 : G.idx >= G.nview ? G.nview - 1 : G.idx;
      show_channel();
    } else if (k == K_OK)
      open_it(at(G.idx));
    else if ((k == K_PLAY || k == K_PLAYPAUSE) && channel_scope_current()) {
      const Item *it = at(G.idx);
      G.restore.id[0] = 0;
      if (!strcmp(it->type, "tv"))
        player_choose_best("tv", it->id, it->id);
    }
    return 1;
  }
  if (k == K_OK && G.p.discover) {
    open_it(at(G.idx));
    return 1;
  }
  int before = G.idx;
  if (k == K_RIGHT && G.idx + 1 < G.nview)
    G.idx++;
  else if (k == K_LEFT && G.idx > 0)
    G.idx--;
  else if (k == K_DOWN) {
    if (G.idx + COLS < G.nview)
      G.idx += COLS;
    else if (G.idx / COLS < (G.nview - 1) / COLS)
      G.idx = G.nview - 1;
    else if (more_button())
      G.header = HEADER_MORE;
  } else if (k == K_UP) {
    if (G.idx >= COLS)
      G.idx -= COLS;
    else {
      G.header = HEADER_FILTERS;
      return 1;
    }
  }
  if (G.idx != before)
    G.restore.id[0] = 0;
  else if (G.header < 0)
    nudge_start(&G.nudge, k);
  return 1;
}
/* the text art of the titles around the focus, for their pages (drawn there at 520x175): ready when one opens */
static void logos_ahead(void) {
  if (G.p.discover)
    return;
  static double at0;
  double now = app_now();
  if (now - at0 < 0.5)
    return;
  at0 = now;
  for (int i = G.idx - COLS; i <= G.idx + COLS; i++) {
    if (i < 0 || i >= G.nview)
      continue;
    char lu[512];
    sb_logo_of(at(i), lu, sizeof lu);
    if (lu[0])
      img_prefetch_pri(lu, 520, 175);
  }
}
static void tick(float dt) {
  if (catgrid_is_channels() && !channel_scope_current()) {
    if (app_overlay == &filterSheet)
      app_overlay = NULL;
    cancel_requests();
    itemlist_clear(&G.items);
    provider_clear();
    G.nview = G.loading = G.paging = 0;
    if (!app_overlay && !player_open())
      app_back();
    return;
  }
  if (G.p.discover && G.tmdbGen != tmdb_generation()) {
    G.tmdbGen = tmdb_generation();
    load();
  }
  timer_tick(&G.fade, dt);
  timer_tick(&G.slide, dt);
  sglass_tick(&filterGlass, dt);
  if (!G.p.discover && G.more && !G.paging && !G.failed && !G.active.floor &&
      G.active.order == CAT_ORDER_ORIGINAL && G.header < 0 && !app_overlay && !player_open() &&
      ((G.nview && G.nview - G.idx <= COLS * 3) || (catgrid_is_channels() && G.restore.id[0])))
    ask_page();
  if (catgrid_is_channels()) {
    if (!app_overlay && !player_open() && G.nview) {
      int wanted = G.first + 2 * TV_ROWS;
      if (G.active.order != CAT_ORDER_ORIGINAL)
        wanted = G.items.n;
      G.guideLoading = tvguide_tick(&G.p.def, G.active.extra, wanted < G.items.n ? wanted : G.items.n, time(NULL));
    }
    return;
  }
  logos_ahead();
  ids_ahead();
  tween_tick(&G.gridY, dt);
  nudge_tick(&G.nudge, dt);
  int row = G.idx / COLS;
  float offset = row > 1 ? (row - 1) * ROWH : 0;
  if (!app_scroll_hold())
    tween_to(&G.gridY, -offset, GLIDE_DUR, GLIDE_EASE);
}
static int origin(float *x, float *y) {
  if (!focused_card())
    return 0;
  if (catgrid_is_channels()) {
    *x = SB_W / 2;
    *y = TV_TOP + (G.idx - G.first + .5f) * TV_ROW_H;
    return 1;
  }
  int row = G.idx / COLS;
  float cx = GRID_EDGE + (G.idx % COLS) * (POSTER_W + GRID_GAP);
  if (app_rtl())
    cx = SB_W - cx - POSTER_W;
  *x = cx + POSTER_W / 2;
  *y = GRID_TOP + G.gridY.v + GRID_PAD + row * ROWH + POSTER_H / 2;
  return 1;
}
static void cat_focus(int i, int b) {
  (void)b;
  topnav_leave();
  G.header = -1;
  if (G.idx != i)
    G.restore.id[0] = 0;
  G.idx = i;
}
static float mirrored(float x, float w);
static void channel_text(const char *label, float x, float y, float width, int size, int weight, uint32_t color) {
  text_draw(label, app_rtl() ? SB_W - x : x, y, size, weight, color, 0, width, app_rtl() ? ALIGN_RIGHT : ALIGN_LEFT);
}

static void programme(const TvShow *show, time_t now, float x, float y, float width, int active, int focus) {
  if (!show->title[0]) {
    channel_text("—", x, y + 28, width, 25, 500, focus ? NOIR_INK_SUB : WHITE_A(115));
    return;
  }
  struct tm local;
  char clock[24] = "";
  if (localtime_r(&show->start, &local))
    sb_fmt_clock(&local, !strcmp(i18n_lang(), "en"), clock, sizeof clock);
  channel_text(show->title, x, y + 12, width, 27, focus ? 650 : 550, focus ? NOIR_INK : WHITE_A(active ? 252 : 205));
  channel_text(clock, x, y + 49, 139, 21, 500, focus ? NOIR_INK_SUB : WHITE_A(170));
  if (active && show->end > show->start) {
    float bar = width - 160;
    float pct = (float)(now - show->start) / (float)(show->end - show->start);
    float elapsed = bar * (pct < 0 ? 0 : pct > 1 ? 1 : pct);
    gfx_rrect(mirrored(x + 155, bar), y + 60, bar, 5, 2.5f, focus ? col_alpha(NOIR_INK, 0.20f) : WHITE_A(44));
    if (elapsed > 1)
      gfx_rrect(mirrored(x + 155, elapsed), y + 60, elapsed, 5, 2.5f, focus ? ACC : ACC2);
  }
}

static void draw_channels(void) {
  time_t now = time(NULL);
  int guide = G.p.def.epg;
  float width = SB_W - GRID_EDGE * 2, mid = GRID_EDGE + 570, slot = (width - 570) / 2;
  channel_text(T("Channels"), GRID_EDGE + 22, GRID_TOP + 2, 520, 21, 700, WHITE_A(168));
  if (guide) {
    channel_text(T("On now"), mid, GRID_TOP + 2, slot - 30, 21, 700, WHITE_A(168));
    channel_text(T("Up next"), mid + slot, GRID_TOP + 2, slot - 30, 21, 700, WHITE_A(168));
  }
  noir_divider(GRID_EDGE, TV_TOP - 10, width, 0.85f);
  for (int i = G.first; i < G.nview && i < G.first + TV_ROWS; ++i) {
    const Item *it = at(i);
    int focus = i == G.idx && focused_card();
    float y = TV_TOP + (i - G.first) * TV_ROW_H;
    noir_pill(GRID_EDGE, y, width, TV_ROW_H - 8, 18, focus, 0);
    char index[16];
    snprintf(index, sizeof index, "%d", i + 1);
    channel_text(index, GRID_EDGE + 21, y + 30, 64, 22, focus ? 650 : 550, focus ? NOIR_INK_SUB : WHITE_A(155));
    float aspect = 0;
    const char *image = it->logo[0] ? it->logo : it->poster;
    GLuint logo = *image ? img_get(image, 100, 64, &aspect) : 0;
    if (logo && aspect > 0) {
      float wx = mirrored(GRID_EDGE + 82, 112);
      if (focus) {
        gfx_rrect(wx, y + 10, 112, 68, 12, RGBA(12, 16, 26, 215));
        gfx_ring(wx, y + 10, 112, 68, 12, 1.0f, WHITE_A(34));
      } else
        gfx_rrect(wx, y + 10, 112, 68, 12, RGBA(8, 11, 18, 92));
      float w = fminf(100, 64 * aspect), h = w / aspect;
      gfx_image(logo, mirrored(GRID_EDGE + 138 - w / 2, w), y + 44 - h / 2, w, h, 5, WHITE_A(255), 0, 0, 1, 1);
    }
    float nameW = guide ? 328 : width - 255;
    int description = !guide && it->description[0];
    channel_text(*it->name ? it->name : T("Live TV"), GRID_EDGE + 210, y + (description ? 11 : 25),
                 nameW, 29, focus ? 700 : 600, focus ? NOIR_INK : WHITE_A(248));
    if (description)
      channel_text(it->description, GRID_EDGE + 210, y + 50, nameW, 21, 500, focus ? NOIR_INK_SUB : WHITE_A(175));
    if (guide) {
      TvSchedule schedule = tvguide_get(it->id, now);
      programme(&schedule.now, now, mid, y, slot - 46, 1, focus);
      programme(&schedule.next, now, mid + slot, y, slot - 32, 0, focus);
    }
    if (focus && app_hold_progress() > 0)
      hold_trace_draw(GRID_EDGE, y, width, TV_ROW_H - 8, 18, ease_apply(EASE_IN_OUT, app_hold_progress()));
    hit_add(GRID_EDGE, y, width, TV_ROW_H - 8, cat_focus, NULL, i, 0);
  }
}

static void draw_header(void);
static void draw(void) {
  int rtl = app_rtl();
  draw_header();
  if (catgrid_is_channels() && G.nview) {
    draw_channels();
    return;
  }
  float top = GRID_TOP;
  gfx_clip_push(34, top, SB_W - 34, SB_H - top);
  float fa = G.fade.on ? 1 - powf(1 - timer_x(&G.fade), 2) : 1;
  gfx_opacity_push(fa);
  gfx_offset_push(nudge_x(&G.nudge), nudge_y(&G.nudge) + top + G.gridY.v);
  if (G.loading) { /* loading: a thin line under the title, a short accent stroke sweeping along it */
    double t = app_now() - G.loadT0;
    float in = (float)((t - 0.15) / 0.3);
    in = in < 0 ? 0 : in > 1 ? 1 : in;
    if (in > 0) {
      float W = 360, x0 = rtl ? SB_W - 48 - 40 - W : 48 + 40, ph = (float)fmod(t, 1.4) / 1.4f,
            e = ph * ph * (3 - 2 * ph), sw = W * 0.32f, sx = x0 - sw + (W + sw) * e;
      gfx_opacity_push(in);
      gfx_rrect(x0, 52, W, 3, 1.5f, WHITE_A(22));
      float l = sx < x0 ? x0 : sx, r = sx + sw > x0 + W ? x0 + W : sx + sw;
      if (r - l > 1)
        gfx_rrect(l, 52, r - l, 3, 1.5f, ACC);
      gfx_opacity_pop();
    }
  } /* the stroke enters and leaves at the line's ends */
  if (!G.nview && !G.loading) {
    const char *msg = G.p.discover && !G.more && !tmdb_has_user_key() ? T("Add a TMDB key in Settings to use Discover.")
                     : G.failed ? T("Couldn't load titles. Try again.") : T("Nothing found.");
    empty_art(G.failed ? SB_ART_EMPTY_OFFLINE : SB_ART_EMPTY_RESULTS, SB_W / 2, 98, 352);
    text_draw_wrapped(msg, SB_W / 2, 390, 1240, 3, 32, TEXT_DISPLAY, WHITE_A(230), 0, ALIGN_CENTER, 43);
  }
  /* the cards; the focused one last, over its neighbours as it grows */
  int fi = focused_card() ? G.idx : -1;
  float hp = app_hold_progress();
  int r0 = (int)((-G.gridY.v - GRID_PAD) / ROWH) - 1;
  if (r0 < 0)
    r0 = 0;
  int r1 = (int)((-G.gridY.v + SB_H - top) / ROWH) + 1;
  int a = r0 * COLS, z = (r1 + 1) * COLS;
  if (z > G.nview)
    z = G.nview;
  for (int pass = 0; pass < 2; pass++)
    for (int i = a; i < z; i++) {
      if ((i == fi) != pass)
        continue;
      int row = i / COLS;
      float y = GRID_PAD + row * ROWH;
      if (y + G.gridY.v > SB_H - top || y + POSTER_H + G.gridY.v < 0)
        continue;
      float x = GRID_EDGE + (i % COLS) * (POSTER_W + GRID_GAP);
      if (rtl)
        x = SB_W - x - POSTER_W;
      unsigned long long lk = lift_key(&G, G.view[i]);
      float lift = lift_begin(lk, pass, pass ? hp : 0, x, y, POSTER_W, POSTER_H, CARD_R);
      const Item *it = at(i);
      static Item own;
      const Item *known = library_item(i, &own);
      CardPrep prep;
      if (known)
        card_prep(&prep, it, 0, NULL); /* the picture stays the one its own id gives */
      card_draw_prep(known ? known : it, known ? &prep : NULL, x, y, POSTER_W, POSTER_H, 0, 0,
                     abs(row - G.idx / COLS) <= 2);
      if (pass && hp > 0)
        hold_trace_draw(x, y, POSTER_W, POSTER_H, CARD_R, ease_apply(EASE_IN_OUT, hp));
      lift_end(lk, x, y, POSTER_W, POSTER_H, CARD_R);
      text_draw(it->name, rtl ? x + POSTER_W : x, y + POSTER_H + 12 + 16 * lift, 23, pass ? 650 : 500,
                WHITE_A(pass ? 255 : 207), 0, POSTER_W, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
      hit_add(x, y, POSTER_W, POSTER_H + 56, cat_focus, NULL, i, 0);
    }
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
}

static float mirrored(float x, float w) {
  return app_rtl() ? SB_W - x - w : x;
}

static void button(const char *label, float x, float y, float w, float h, int focus, int blue) {
  noir_pill(x, y, w, h, h / 2, focus, 0);
  /* Centre the label and the remote hint together, with the dot on the leading edge. */
  int dir = blue ? (app_rtl() ? -1 : 1) : 0;
  float cx = x + w / 2 + dir * 12;
  float width = text_draw(label, cx, y + h / 2 - 14, 25, 650, focus ? NOIR_INK : WHITE_A(232),
                          0, w - 24 - (blue ? 24 : 0), ALIGN_CENTER);
  if (blue) {
    float dx = cx - dir * (width / 2 + 17), dy = y + h / 2;
    gfx_circle(dx, dy, 10.5f, RGBA(68, 145, 255, focus ? 62 : 78));
    gfx_circle(dx, dy, 6.5f, RGB(68, 145, 255));
  }
}

static void draw_header(void) {
  int rtl = app_rtl();
  const char *title = G.p.discover ? T("TMDB Discover") : G.p.title;
  text_draw(title, rtl ? SB_W - GRID_EDGE : GRID_EDGE, 120, 44, TEXT_DISPLAY, WHITE_A(255), -0.8f, SB_W - 595,
            rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  char shown[16], loaded[16], count[16];
  snprintf(shown, sizeof shown, "%d", G.nview);
  snprintf(loaded, sizeof loaded, "%d", G.items.n);
  const char *scope = G.resolve ? T("Opening title…")
                    : G.p.discover ? (G.active.query.tv ? T("TV Shows") : T("Movies"))
                                 : T2("{shown} of {loaded} loaded titles", "shown", shown, "loaded", loaded);
  char channelCount[200];
  if (catgrid_is_channels()) {
    char clock[24] = "";
    time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local))
      sb_fmt_clock(&local, !strcmp(i18n_lang(), "en"), clock, sizeof clock);
    snprintf(channelCount, sizeof channelCount, "%d / %s%s   ·   %s%s%s", G.nview ? G.idx + 1 : 0, shown,
             G.more ? "+" : "", clock, G.guideLoading ? "   ·   " : "", G.guideLoading ? T("Loading…") : "");
    scope = channelCount;
  }
  text_draw(scope, rtl ? SB_W - GRID_EDGE : GRID_EDGE, 175, 24, TEXT_READING, WHITE_A(185), 0, SB_W - 595,
            rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  const DiscoverQuery *q = &G.active.query;
  int active;
  if (G.p.discover)
    active = (q->genre != 0) + (q->year != 0) + (q->minScore != 0) + (q->minVotes != 0) +
             (q->minRuntime != 0) + (q->maxRuntime != 0) + (q->order != CAT_ORDER_POPULARITY);
  else {
    active = (G.active.floor != 0) + (G.active.order != CAT_ORDER_ORIGINAL);
    if (strcmp(G.p.def.extra, G.active.extra))
      active++;
  }
  snprintf(count, sizeof count, "%d", active);
  const char *filter = active ? T1("Filters ({count})", "count", count) : T("Filters");
  float w = 218, moreX = SB_W - GRID_EDGE - w, filterX = more_button() ? moreX - w - 16 : moreX;
  float x = mirrored(filterX, w);
  int hf = !topNav.active && app_overlay != &filterSheet;
  button(filter, x, 127, w, 56, hf && (G.header == HEADER_FILTERS || (!G.nview && G.header < 0)), 1);
  hit_add(x, 127, w, 56, header_focus, header_act, HEADER_FILTERS, 0);
  if (more_button()) {
    x = mirrored(moreX, w);
    const char *label = G.failed ? T("Retry") : G.paging ? T("Loading…") : T("Load more");
    button(label, x, 127, w, 56, hf && G.header == HEADER_MORE, 0);
    hit_add(x, 127, w, 56, header_focus, header_act, HEADER_MORE, 0);
  }
  noir_divider(GRID_EDGE, 212, SB_W - GRID_EDGE * 2, catgrid_is_channels() ? 0.50f : 0.75f);
}

static const char *field_label(int field, const ProviderField *p) {
  switch (field) {
  case FIELD_TYPE:
    return T("Media type");
  case FIELD_GENRE:
    return T("Genre");
  case FIELD_YEAR:
    return G.draft.query.tv ? T("First aired year") : T("Release year");
  case FIELD_SORT:
    return T("Sort by");
  case FIELD_SCORE_SOURCE:
    return T("Score source");
  case FIELD_SCORE:
    return G.p.discover || G.draft.score == CAT_ORDER_TMDB ? T("Minimum TMDB score") : T("Minimum IMDb score");
  case FIELD_VOTES:
    return T("Minimum vote count");
  case FIELD_RUNTIME_MIN:
    return G.draft.query.tv ? T("Shortest episode (min)") : T("Shortest film (min)");
  case FIELD_RUNTIME_MAX:
    return G.draft.query.tv ? T("Longest episode (min)") : T("Longest film (min)");
  case FIELD_UNRATED:
    return T("Include unrated");
  case FIELD_PROVIDER:
    return provider_label(p->name);
  }
  return "";
}

static const char *field_value(int field, const ProviderField *p, char *scratch, size_t cap) {
  if (field == FIELD_PROVIDER) {
    int selected = G.draft.option[p - G.provider];
    return selected >= 0 ? p->options[selected] : p->required ? T("Catalog default") : T("Any");
  }
  int value = field_get(field);
  if (field == FIELD_YEAR) {
    if (!value)
      return T("Any");
    snprintf(scratch, cap, "%d", value);
    return scratch;
  }
  int vals[32];
  const char *labels[32];
  int n = choices(field, vals, labels);
  for (int i = 0; i < n; i++) {
    if (vals[i] != value)
      continue;
    if (labels[i])
      return labels[i];
    snprintf(scratch, cap, "%d", value);
    return scratch;
  }
  return T("Catalog default");
}

static void edit_draw(void) {
  int rtl = app_rtl();
  int rows[MAX_PROVIDER_FIELDS + 8], providers[MAX_PROVIDER_FIELDS + 8];
  int n = controls(rows, providers);
  const float w = 780, h = 250 + 69 * (n < SHEET_ROWS ? n : SHEET_ROWS), y = (SB_H - h) / 2, inset = 30;
  float x = mirrored(SB_W - 88 - w, w), edge = rtl ? x + w - inset : x + inset;
  int align = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float t = G.slide.on ? ease_apply(EASE_FOCUS, timer_x(&G.slide)) : 1;
  noir_scrim(0.75f * t);
  hit_shield(0, 0, SB_W, SB_H);
  gfx_offset_push((rtl ? -56 : 56) * (1 - t), 0);
  gfx_opacity_push(t);
  noir_card_frame(&filterGlass, x, y, w, h, 32);
  text_draw(T("Filters"), edge, y + 27, 40, TEXT_DISPLAY, WHITE_A(255), -0.6f, w - inset * 2, align);
  char loaded[16];
  snprintf(loaded, sizeof loaded, "%d", G.items.n);
  const char *scope = G.p.discover ? T("TMDB catalog") :
                      G.nprovider ? T("Provider filters · Sort and score apply to loaded titles") :
                                    T1("Loaded titles ({count})", "count", loaded);
  char channels[128];
  if (catgrid_is_channels()) {
    snprintf(channels, sizeof channels, "%s (%s)", T("Channels"), loaded);
    scope = channels;
  }
  text_draw(scope, edge, y + 79, 22, 450, WHITE_A(188), 0, w - inset * 2, align);
  noir_divider(x + inset, y + 112, w - inset * 2, 0.85f);
  int start = G.editScroll, end = start + SHEET_ROWS < n ? start + SHEET_ROWS : n;
  for (int i = start; i < end; i++) {
    const ProviderField *p = rows[i] == FIELD_PROVIDER ? &G.provider[providers[i]] : NULL;
    int chosen = G.editRow == i;
    float fy = y + 122 + (i - start) * 69;
    char scratch[24];
    const char *label = field_label(rows[i], p);
    const char *value = field_value(rows[i], p, scratch, sizeof scratch);
    uint32_t fg = chosen ? NOIR_INK : WHITE_A(240), dim = chosen ? NOIR_INK_SUB : WHITE_A(196);
    noir_pill(x + inset, fy, w - inset * 2, 57, 16, chosen, 0);
    text_draw(label, rtl ? edge - 17 : edge + 17, fy + 13, 25, chosen ? 650 : 600, fg, 0, 305, align);
    float tx = rtl ? x + inset + 58 : x + w - inset - 58;
    text_draw(value, tx, fy + 13, 24, 500, chosen ? NOIR_INK : WHITE_A(222), 0, 300, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
    text_draw(rtl ? "‹" : "›", rtl ? tx - 28 : tx + 28, fy + 10, 29, 600, dim, 0, 0, ALIGN_CENTER);
    hit_add(x + inset, fy, w - inset * 2, 57, edit_focus, edit_act, i, 1);
  }
  float fy = y + h - 84;
  noir_divider(x + inset, fy - 16, w - inset * 2, 0.85f);
  float applyX = rtl ? x + inset : x + w - inset - 222;
  float resetX = rtl ? applyX + 236 : applyX - 236;
  button(T("Apply"), applyX, fy, 222, 56, G.editRow == n, 0);
  hit_add(applyX, fy, 222, 56, edit_focus, edit_act, n, 0);
  button(T("Reset"), resetX, fy, 222, 56, G.editRow == n + 1, 0);
  hit_add(resetX, fy, 222, 56, edit_focus, edit_act, n + 1, 0);
  gfx_opacity_pop();
  gfx_offset_pop();
}

#ifndef SB_CHANNEL_NAV_TEST /* Keep the headless paging fixture independent of GL and network callbacks. */
static Screen filterSheet = { .key = edit_key, .draw = edit_draw, .instantClose = 1 };
Screen catScreen = {
  .enter = enter, .leave = tvguide_pause, .key = key, .tick = tick, .draw = draw, .focused = focused,
  .open = open_it, .origin = origin, .menu = card_menu
};
#endif
