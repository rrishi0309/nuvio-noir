/* Which addons a search asks and how, and what is read from IMDb's names. Made-up addons, no network. */
#include "core/net.h"
#include "core/recent.h"
#include "core/searchrank.h"
#include "core/store.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static cJSON *addons;
static char off[64], requested[1024];
static const char *reply;
cJSON *store_node(const char *key) {
  return !strcmp(key, "addons") ? addons : NULL;
}
const char *store_get(const char *key, const char *fallback) {
  return *off && !strcmp(key, off) ? "false" : fallback;
}
cJSON *anime_addons_merge(cJSON *raw) {
  return raw;
}
int anime_addon_is_local(const cJSON *a) {
  (void)a;
  return 0;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
unsigned net_get_timeout(const char *url, int ms, NetCb cb, void *ud) {
  (void)ms;
  snprintf(requested, sizeof requested, "%s", url);
  cb(reply ? 200 : -1, (const unsigned char *)reply, reply ? strlen(reply) : 0, ud);
  return 1;
}

/* An addon with that many catalogues that search, and one that does not */
static void add(const char *url, const char *id, int catalogues) {
  cJSON *a = cJSON_CreateObject(), *m = cJSON_AddObjectToObject(a, "manifest");
  cJSON_AddStringToObject(a, "transportUrl", url);
  cJSON_AddStringToObject(m, "id", id);
  cJSON *cats = cJSON_AddArrayToObject(m, "catalogs");
  for (int i = 0; i <= catalogues; i++) {
    cJSON *c = cJSON_CreateObject(), *extra = cJSON_AddArrayToObject(c, "extra"), *e = cJSON_CreateObject();
    char name[16];
    snprintf(name, sizeof name, "c%d", i);
    cJSON_AddStringToObject(c, "type", i % 2 ? "movie" : "series");
    cJSON_AddStringToObject(c, "id", name);
    cJSON_AddStringToObject(e, "name", i ? "search" : "genre");
    cJSON_AddBoolToObject(e, "isRequired", 1);
    cJSON_AddItemToArray(extra, e);
    cJSON_AddItemToArray(cats, c);
  }
  cJSON_AddItemToArray(addons, a);
}

static void test_addons_take_turns(void) {
  static CatalogDef d[64];
  addons = cJSON_CreateArray();
  add("https://one.invalid/manifest.json", "one", 20);
  add("https://two.invalid/key/manifest.json", "two", 2);
  add("https://three.invalid/manifest.json", "three", 1);
  add("https://none.invalid/manifest.json", "none", 0);
  assert(sb_search_defs("f1", d, 5) == 5);
  assert(!strcmp(d[0].url, "https://one.invalid/catalog/movie/c1/search=f1.json"));
  assert(!strcmp(d[1].url, "https://two.invalid/key/catalog/movie/c1/search=f1.json"));
  assert(!strcmp(d[2].url, "https://three.invalid/catalog/movie/c1/search=f1.json")); /* it was never asked before */
  assert(!strcmp(d[3].url, "https://one.invalid/catalog/series/c2/search=f1.json"));
  assert(!strcmp(d[4].url, "https://two.invalid/key/catalog/series/c2/search=f1.json"));
  assert(sb_search_defs("f1", d, 64) == 23);
  /* the same address twice is asked once, and one that is switched off is not asked */
  add("https://two.invalid/key/manifest.json", "two-again", 2);
  assert(sb_search_defs("f1", d, 64) == 23);
  snprintf(off, sizeof off, "adOn_one");
  assert(sb_search_defs("f1", d, 64) == 3 && !strncmp(d[0].url, "https://two.invalid/", 20));
  off[0] = 0;
  assert(sb_search_defs("f1", d, 1) == 1);
  /* the longest query the box holds, in letters of two bytes, arrives whole */
  char q[QUERY_CAP] = "";
  for (int i = 0; i < 31; i++)
    strcat(q, "я");
  sb_search_defs(q, d, 1);
  const char *at = strstr(d[0].url, "/search=");
  assert(at && strlen(at) == 8 + 31 * 6 + 5 && !strcmp(at + strlen(at) - 11, "%D1%8F.json"));
  cJSON_Delete(addons);
  addons = NULL;
  assert(!sb_search_defs("f1", d, 64));
}

static int answers, failed;
static ItemList *got;
static void on_names(ItemList *l, char names[6][128], int n, void *ud) {
  assert(ud == &answers);
  answers++;
  failed = !l || l->total < 0;
  got = l;
  if (n)
    assert(!strcmp(names[0], l->items[0].name));
}
static void drop(void) {
  free(got->items);
  free(got);
}
static void test_imdb(void) {
  reply = "{\"d\":[{\"id\":\"tt1\",\"l\":\"Dune\",\"qid\":\"movie\",\"y\":1984,\"rank\":1600},"
          "{\"id\":\"nm1\",\"l\":\"A Person\",\"rank\":1},{\"id\":\"tt2\",\"l\":\"Dune: Part One\",\"qid\":\"movie\","
          "\"y\":2021,\"rank\":100},{\"id\":\"tt3\",\"l\":\"Dune: Prophecy\",\"qid\":\"tvSeries\",\"y\":2024}]}";
  sb_suggest("Dune 2021", on_names, &answers);
  assert(answers == 1 && !failed && got->n == 3 && strstr(requested, "/suggestion/d/dune%202021.json"));
  assert(got->items[0].catalog.hasPopularity && !got->items[2].catalog.hasPopularity);
  assert(got->items[1].catalog.popularity > got->items[0].catalog.popularity && search_year(&got->items[1]) == 2021);
  assert(!strcmp(got->items[2].type, "series"));
  drop();
  reply = NULL; /* no answer, or one that was cancelled */
  sb_suggest("dune", on_names, &answers);
  assert(answers == 2 && failed);
  drop();
}

int main(void) {
  test_addons_take_turns();
  test_imdb();
  puts("Search addon turns, limits, addresses and IMDb names passed");
  return 0;
}
