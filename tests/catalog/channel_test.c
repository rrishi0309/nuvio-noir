/* The live grid restores a shelf's selected channel across delayed pages. */
#define SB_CHANNEL_NAV_TEST 1
#include "../../src/screens/catgrid.c"
#include <assert.h>

unsigned store_scope_serial(void) { return 1; }
unsigned store_stream_scope(void) { return 1; }
const cJSON *sb_catalog_manifest(const CatalogDef *d) { assert(0); return NULL; }
void topnav_leave(void) {}
void itemlist_free(ItemList *list) {
  if (!list)
    return;
  free(list->items);
  free(list);
}

void tvguide_reset(void) {}
static double clock_;
static int asked;
static struct { char path[96]; NetCb cb; void *ud; } sent[64];
static cJSON *library;
double app_now(void) { return clock_; }
void net_cancel(unsigned id) {}
cJSON *net_json(const unsigned char *body) { return cJSON_Parse((const char *)body); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
cJSON *lib_get(const char *id) { return cJSON_GetObjectItemCaseSensitive(library, id); }
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  assert(asked < 64);
  snprintf(sent[asked].path, sizeof sent[asked].path, "%s", path);
  sent[asked].cb = cb;
  sent[asked].ud = ud;
  return (unsigned)++asked;
}
static void answer(int i, int status, const char *body) {
  sent[i].cb(status, (const unsigned char *)body, strlen(body), sent[i].ud);
}
/* a Discover poster finds its library entry by the IMDb id, asked for quietly */
static void check_ids(void) {
  static Item list[40];
  Item own;
  memset(&G, 0, sizeof G);
  G.p.discover = 1;
  G.gen = 7;
  G.items.items = list;
  G.items.n = G.nview = 40;
  for (int i = 0; i < 40; i++) {
    G.view[i] = 39 - i; /* sorted: a place on screen is not the place in the list */
    snprintf(list[i].id, sizeof list[i].id, "tmdb:%d", 100 + i);
    strcpy(list[i].type, i == 38 ? "series" : "movie");
  }
  library = cJSON_Parse("{\"tt0000001\":{}}");
  clock_ = 10;
  G.idx = 1;
  ids_ahead();
  assert(!asked); /* the focus has only just arrived */
  clock_ = 11;
  ids_ahead();
  ids_ahead();
  assert(asked == 3 && !strcmp(sent[0].path, "/movie/139/external_ids") &&
         !strcmp(sent[1].path, "/tv/138/external_ids"));
  assert(!library_item(0, &own));
  answer(0, 200, "{\"imdb_id\":\"tt0000001\"}");
  assert(library_item(0, &own) == &own && !strcmp(own.id, "tt0000001") && !strcmp(at(0)->id, "tmdb:139"));
  answer(1, 200, "{\"imdb_id\":\"tt0000002\"}");
  assert(!library_item(1, &own)); /* not in the library */
  answer(2, 200, "{\"imdb_id\":null}");
  ids_ahead();
  assert(asked == 6); /* the next three; the one without an id isn't asked again */
  answer(3, 0, "");
  answer(4, 404, "");
  ids_ahead();
  assert(asked == 6); /* a failure rests them all */
  clock_ = 40;
  ids_ahead();
  assert(asked == 8 && !strcmp(sent[6].path, sent[3].path));
  for (int i = 0; i < 100; i++) { /* only the rows on screen are ever asked for */
    for (int k = 0; k < asked; k++)
      answer(k, 200, "{\"imdb_id\":\"tt0000003\"}");
    ids_ahead();
  }
  assert(asked == 19 && G.idFly == 0);
  G.idx = 30;
  ids_ahead();
  clock_ = 50;
  ids_ahead();
  assert(asked == 22);
  cancel_requests();
  answer(19, 200, "{\"imdb_id\":\"tt0000001\"}"); /* late, for a list that has gone */
  assert(!G.idFly && !library_item(30, &own) && !library_item(0, &own));
  cJSON_Delete(library);
  library = NULL;
  memset(&G, 0, sizeof G);
}

static void page(const char *ids) {
  ItemList *items = calloc(1, sizeof *items);
  assert(items);
  items->total = items->n = (int)strlen(ids);
  if (items->n) {
    items->items = calloc((size_t)items->n, sizeof *items->items);
    assert(items->items);
  }
  for (int i = 0; i < items->n; i++) {
    items->items[i].id[0] = ids[i];
    strcpy(items->items[i].type, "tv");
  }
  on_page(items, 0, (void *)(uintptr_t)G.gen);
}

static void start(void) {
  free(G.items.items);
  memset(&G, 0, sizeof G);
  G.gen = G.profile = G.scope = 1;
  G.header = -1;
  G.p.def.skip = G.more = 1;
  strcpy(G.p.def.type, "tv");
  strcpy(G.restore.type, "tv");
  strcpy(G.restore.id, "C");
  page("AAB");
  assert(G.nview == 2 && G.skipAt == 3 && !strcmp(G.restore.id, "C"));
}

int main(void) {
  G.gen = G.profile = G.scope = 1;
  G.header = -1;
  G.p.def.skip = G.more = G.loading = 1;
  strcpy(G.p.def.type, "tv");
  on_page(NULL, 0, (void *)(uintptr_t)G.gen);
  assert(G.failed && !G.loading && G.header == HEADER_MORE);
  G.failed = 0;
  page("C");
  assert(G.nview == 1 && G.header == -1);

  start();
  page("C");
  assert(G.nview == 3 && !strcmp(at(G.idx)->id, "C") && !*G.restore.id);

  start();
  cat_focus(1, 0);
  page("C");
  assert(!strcmp(at(G.idx)->id, "B") && !*G.restore.id);

  start();
  page("AB");
  page("A");
  assert(G.more && !strcmp(G.restore.id, "C"));
  page("BB");
  assert(!G.more && !*G.restore.id && G.skipAt == 8);

  start();
  page("");
  assert(!G.more && !*G.restore.id);
  free(G.items.items);
  check_ids();
  puts("Live grid restores channels across duplicate pages and respects navigation and paging limits");
}
