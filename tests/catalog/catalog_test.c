#include "core/catalog.h"
#include "core/net.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char requested[1024];
static const unsigned char *reply;
static int status;
static ItemList *page;
static int hasMore;

/* Capture address and deliver only synthetic responses. The networking implementation is omitted. */
unsigned net_addon_get(const char *url, int timeout, int background, size_t maxBody, NetCb cb, void *ud) {
  (void)timeout;
  (void)background;
  assert(maxBody == 4u * 1024 * 1024);
  snprintf(requested, sizeof requested, "%s", url);
  cb(status, reply, strlen((const char *)reply), ud);
  return 1;
}

cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}

void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}

int app_anime_on(void) {
  return 0;
}

int anime_map_alid(const char *id) {
  (void)id;
  return 0;
}

static void on_page(ItemList *l, int more, void *ud) {
  (void)ud;
  page = l;
  hasMore = more;
}

static void test_query(void) {
  DiscoverQuery q = {
    .genre = 18, .year = 2018, .minScore = 7, .minVotes = 300, .minRuntime = 45, .maxRuntime = 120,
    .order = CAT_ORDER_YEAR
  };
  char path[384];
  assert(discover_path(path, sizeof path, &q, "pt-BR", 2));
  assert(!strcmp(path, "/discover/movie?include_adult=false&sort_by=primary_release_date.desc&language=pt-BR&page=2"
                       "&with_genres=18&primary_release_year=2018&vote_average.gte=7&vote_count.gte=300"
                       "&with_runtime.gte=45&with_runtime.lte=120"));
  cJSON *preset = discover_preset(&q);
  DiscoverQuery loaded = discover_restore(preset, 0);
  char restored[384];
  assert(discover_path(restored, sizeof restored, &loaded, "pt-BR", 2) && !strcmp(path, restored));
  cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(preset, "min"), 150);
  assert(discover_restore(preset, 0).order == CAT_ORDER_POPULARITY);
  cJSON_Delete(preset);
  assert(discover_restore(NULL, 1).tv == 1 && !discover_restore(NULL, 1).genre);
  q.tv = 1;
  assert(discover_path(path, sizeof path, &q, "en&include_adult=true", 1));
  assert(!strcmp(path, "/discover/tv?include_adult=false&sort_by=first_air_date.desc&language=en&page=1"
                       "&with_genres=18&first_air_date_year=2018&vote_average.gte=7&vote_count.gte=300"
                       "&with_runtime.gte=45&with_runtime.lte=120"));
  q.genre = 28;
  assert(!discover_path(path, sizeof path, &q, "en", 1)); /* movie action is not a TV genre */
  q.genre = 10759;
  q.order = CAT_ORDER_RUNTIME;
  assert(discover_path(path, sizeof path, &q, "en", 500));
  assert(strstr(path, "&sort_by=popularity.desc&"));
  assert(!discover_path(path, sizeof path, &q, "en", 501));
  q.order = CAT_ORDER_TMDB;
  assert(discover_path(path, sizeof path, &q, "en", 1));
  assert(strstr(path, "&sort_by=vote_average.desc&"));
  q.order = CAT_ORDER_VOTES;
  assert(discover_path(path, sizeof path, &q, "en", 1));
  assert(strstr(path, "&sort_by=vote_count.desc&"));
  assert(!discover_path(path, 20, &q, "en", 1));
  q.maxRuntime = 30;
  assert(!discover_path(path, sizeof path, &q, "en", 1));
}

static void test_native_results(void) {
  cJSON *body = cJSON_Parse("{\"page\":1,\"total_pages\":920,\"results\":["
                           "{\"id\":41,\"name\":\"Synthetic\",\"first_air_date\":\"2019-09-12\","
                           "\"poster_path\":\"/fake.jpg\",\"vote_count\":11,\"vote_average\":8.5},"
                           "{\"id\":42,\"name\":\"Unrated\",\"vote_count\":0,\"vote_average\":8},"
                           "{\"id\":13.1,\"name\":\"Invalid\"},"
                           "{\"id\":43,\"title\":\"A movie\"}]}");
  assert(body);
  int end;
  ItemList *l = discover_parse(body, 1, 1, &end);
  assert(l && l->total == 4 && l->n == 2 && end == 500);
  const Item *it = &l->items[0];
  assert(!strcmp(it->id, "tmdb:41") && !strcmp(it->type, "series"));
  assert(!strcmp(it->poster, "https://image.tmdb.org/t/p/w342/fake.jpg"));
  assert(it->catalog.year == 2019 && it->catalog.tmdbScore == 8.5f && it->catalog.votes == 11);
  assert(!l->items[1].catalog.tmdbScore && l->items[1].catalog.hasVotes);
  assert(!discover_parse(body, 1, 2, &end));
  itemlist_free(l);
  cJSON_Delete(body);
}

static void test_extras(void) {
  cJSON *manifest = cJSON_Parse("{\"extraSupported\":[\"unknown\"],\"extra\":["
                                "{\"name\":\"genre\",\"isRequired\":true,\"options\":[\"Drama\",\"Action\"]},"
                                "{\"name\":\"sort\",\"optionsLimit\":2,\"options\":[\"Popular\"]}]}");
  const cJSON *opts;
  int required, limit;
  assert(manifest && addon_cat_extra(manifest, "genre", &required, &opts, &limit));
  assert(required && cJSON_GetArraySize(opts) == 2 && limit == 1);
  assert(addon_cat_extra(manifest, "sort", &required, &opts, &limit) && !required && limit == 2);
  assert(!addon_cat_extra(manifest, "unknown", NULL, NULL, NULL));
  char ex[CATALOG_EXTRA_CAP];
  assert(!addon_cat_default_extra(manifest, ex, sizeof ex) && !strcmp(ex, "genre=Drama"));
  assert(catalog_extra_replace(ex, "lang", "en") && catalog_extra_replace(ex, "sort", "Popular"));
  cJSON_Delete(manifest);
  assert(catalog_extra_replace(ex, "genre", "Sci-Fi & Fantasy"));
  assert(!strcmp(ex, "lang=en&sort=Popular&genre=Sci-Fi%20%26%20Fantasy"));
  assert(catalog_extra_selected(ex, "genre", "Sci-Fi & Fantasy"));
  assert(!catalog_extra_selected(ex, "genre", "Drama"));
  assert(catalog_extra_replace(ex, "genre", NULL));
  assert(!strcmp(ex, "lang=en&sort=Popular"));
  assert(!catalog_extra_replace(ex, "type&bad", "Extra"));
  char longValue[180];
  memset(longValue, ' ', sizeof longValue - 1);
  longValue[sizeof longValue - 1] = 0;
  assert(!catalog_extra_replace(ex, "genre", longValue));
  memset(longValue, 'a', sizeof longValue - 1);
  assert(!catalog_extra_replace(ex, "genre", longValue));
  assert(!strcmp(ex, "lang=en&sort=Popular"));
}

static void test_local(void) {
  cJSON *meta = cJSON_Parse("{\"releaseInfo\":\"2020–2024\",\"runtime\":\"1 h 40 min\","
                           "\"imdbRating\":\"8.2\",\"tmdbRating\":7,\"popularity\":0,\"vote_count\":123}");
  Item items[4] = { 0 };
  catalog_metrics_read(&items[0].catalog, meta);
  assert(items[0].catalog.year == 2020 && items[0].catalog.runtime == 100);
  assert(items[0].catalog.imdbScore == 8.2f && items[0].catalog.hasPopularity);
  cJSON *slim = cJSON_CreateObject();
  catalog_metrics_write(slim, &items[0].catalog);
  catalog_metrics_read(&items[1].catalog, slim);
  assert(items[1].catalog.votes == 123 && items[1].catalog.imdbScore == 8.2f);
  cJSON_Delete(slim);
  cJSON_Delete(meta);
  meta = cJSON_Parse("{\"imdbRating\":\"9.3junk\",\"tmdbRating\":9,\"runtime\":\"5000000 h\","
                     "\"year\":\"2023 garbage\",\"vote_count\":2147483648}");
  catalog_metrics_read(&items[2].catalog, meta);
  assert(!items[2].catalog.imdbScore && !items[2].catalog.runtime && !items[2].catalog.hasVotes && !items[2].catalog.year);
  items[3].catalog.imdbScore = 9;
  int index[4];
  assert(catalog_index(items, 4, index, CAT_ORDER_IMDB, CAT_ORDER_IMDB, 8, 0) == 3);
  assert(index[0] == 3 && index[1] == 0 && index[2] == 1);
  strcpy(items[0].name, "Channel 10");
  strcpy(items[1].name, "Channel 100");
  strcpy(items[2].name, "Channel 2");
  strcpy(items[3].name, "CHANNEL 02");
  assert(catalog_index(items, 4, index, CAT_ORDER_NAME, CAT_ORDER_IMDB, 0, 0) == 4);
  assert(index[0] == 2 && index[1] == 3 && index[2] == 0 && index[3] == 1);
  assert(catalog_index(items, 4, index, CAT_ORDER_IMDB, CAT_ORDER_IMDB, 8, 1) == 4 && index[3] == 2);
  assert(catalog_index(items, 4, index, CAT_ORDER_ORIGINAL, CAT_ORDER_TMDB, 8, 0) == 1 && index[0] == 2);
  strcpy(items[0].name, "Studio");
  items[1].name[0] = 0;
  strcpy(items[2].name, "alpine");
  strcpy(items[3].name, "ALPINE");
  assert(catalog_index(items, 4, index, CAT_ORDER_NAME, CAT_ORDER_IMDB, 0, 0) == 4);
  assert(index[0] == 2 && index[1] == 3 && index[2] == 0 && index[3] == 1);
  assert(catalog_index(items, 4, index, CAT_ORDER_NAME, CAT_ORDER_IMDB, 8, 0) == 3);
  assert(index[0] == 3 && index[1] == 0 && index[2] == 1);
  cJSON_Delete(meta);
}

static void test_addon_page(void) {
  CatalogDef d = {
    .type = "movie", .path = "http://fixture.invalid/catalog/movie/list?test=fixture", .extra = "genre=Drama"
  };
  cJSON *j = cJSON_CreateObject(), *metas = cJSON_AddArrayToObject(j, "metas");
  for (int i = 0; i < 350; i++) {
    cJSON *m = cJSON_CreateObject();
    char id[24];
    snprintf(id, sizeof id, "fixture-%d", i);
    cJSON_AddStringToObject(m, "id", id);
    cJSON_AddNumberToObject(m, "imdbRating", 7);
    cJSON_AddItemToArray(metas, m);
  }
  cJSON_AddFalseToObject(j, "hasMore");
  char *body = cJSON_PrintUnformatted(j);
  status = 200;
  reply = (const unsigned char *)body;
  sb_catalog_grid_page(&d, 0, on_page, NULL);
  assert(!strcmp(requested, "http://fixture.invalid/catalog/movie/list/genre=Drama.json?test=fixture"));
  assert(page && page->n == 350 && page->total == 350 && hasMore == 0);
  assert(page->items[349].catalog.imdbScore == 7);
  ItemList items = { 0 };
  assert(catalog_append(&items, page) == 350);
  int skipped = page->total;
  itemlist_free(page);
  d.skip = 1;
  sb_catalog_grid_page(&d, skipped, on_page, NULL);
  assert(!strcmp(requested, "http://fixture.invalid/catalog/movie/list/genre=Drama&skip=350.json?test=fixture"));
  assert(catalog_append(&items, page) == 0);
  snprintf(page->items[0].type, sizeof page->items[0].type, "%s", "series");
  assert(catalog_append(&items, page) == 1);
  itemlist_free(page);
  itemlist_clear(&items);
  free(body);
  cJSON_Delete(j);
  reply = (const unsigned char *)"{\"error\":\"synthetic error\"}";
  sb_catalog_grid_page(&d, 350, on_page, NULL);
  assert(!page);
  strcpy(d.type, "tv");
  reply = (const unsigned char *)"{\"metasDetailed\":[{\"id\":\"channel-a\",\"name\":\"A\"},"
                                 "{\"id\":\"1234567890123456789012345678901234567890123456789012345678901234\"}]}";
  sb_catalog_grid_page(&d, 0, on_page, NULL);
  assert(page && page->n == 1 && page->total == 2 && !strcmp(page->items[0].id, "channel-a"));
  itemlist_free(page);
}

int main(void) {
  test_query();
  test_native_results();
  test_extras();
  test_local();
  test_addon_page();
  puts("catalog fixtures passed");
  return 0;
}
