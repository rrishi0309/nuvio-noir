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

static int playing;
Screen *app_overlay;
int player_open(void) { return playing; }
/* near the end the next page is asked for without a press, in Discover as in an addon's catalogue */
static void check_auto(int discover) {
  memset(&G, 0, sizeof G);
  G.p.discover = discover;
  G.header = -1;
  G.more = 1;
  G.nview = 40;
  assert(!wants_page()); /* far from the end */
  G.idx = 22;
  assert(wants_page());
  G.paging = 1;
  G.idx = 39;
  assert(!wants_page()); /* one at a time */
  past_end();
  assert(G.header == -1); /* it is on its way: the focus stays on the poster */
  G.paging = 0;
  playing = 1;
  assert(!wants_page());
  playing = 0;
  G.failed = 1;
  assert(!wants_page()); /* no asking again and again after a failure: Retry is a press */
  past_end();
  assert(G.header == HEADER_MORE);
  G.failed = 0;
  G.header = -1;
  G.more = 0;
  assert(!wants_page());
  past_end();
  assert(G.header == -1); /* the end */
  G.more = 1;
  G.active.floor = 70;
  assert(!wants_page());
  past_end();
  assert(G.header == HEADER_MORE); /* a local filter still pages by hand */
  memset(&G, 0, sizeof G);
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
  check_auto(0);
  check_auto(1);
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
  puts("Live grid restores channels across duplicate pages and respects navigation and paging limits");
}
