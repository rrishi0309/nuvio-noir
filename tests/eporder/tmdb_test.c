/* Run the real TMDB episode-order loader with a fake transport and disposable data directory. */
#include "core/app.h"
#include "core/tmdb.h"
#include <assert.h>
#include <stdio.h>

static const char *dataDir;
static unsigned scope = 1;
static double now;
static unsigned count;
static struct {
  NetCb cb;
  void *ud;
  char path[128];
  int cancelled;
} requests[16];

const char *store_data_dir(void) { return dataDir; }
unsigned store_scope_serial(void) { return scope; }
const char *store_get(const char *name, const char *fallback) { return fallback; }
void store_set(const char *name, const char *value) { assert(0); }
void httpd_set_key_handler(int (*fn)(const char *)) { }
void plat_thread_background(int nice) { }
unsigned app_frame(void) { return 1; }
double app_now(void) { return now; }
const char *i18n_lang(void) { return "en"; }
void sbc_sha256(const void *data, size_t n, uint8_t digest[32]) { assert(0); }

unsigned char *net_fetch_sync_hdr(const char *url, const char *hdr, size_t *n, int *st, int timeout) {
  assert(0);
  return NULL;
}
unsigned net_get_cached_json(const char *url, const char *hdr, const char *cache, int timeout, NetCb cb, void *ud) {
  assert(count + 1 < sizeof requests / sizeof requests[0]);
  const char *path = strchr(cache, '/');
  assert(path && strlen(path) < sizeof requests[0].path);
  assert(strstr(url, path));
  unsigned i = ++count;
  requests[i].cb = cb;
  requests[i].ud = ud;
  snprintf(requests[i].path, sizeof requests[i].path, "%s", path);
  return i;
}
void net_cancel(unsigned id) {
  assert(id > 0 && id <= count);
  requests[id].cancelled = 1;
}
cJSON *net_json(const unsigned char *body) {
  return body ? cJSON_Parse((const char *)body) : NULL;
}
void net_json_free(cJSON *json) {
  cJSON_Delete(json);
}
static void reply(unsigned request, const char *path, int status, const char *body) {
  assert(request <= count && requests[request].cb && !strcmp(requests[request].path, path));
  requests[request].cb(status, (const unsigned char *)body, body ? strlen(body) : 0, requests[request].ud);
  requests[request].cb = NULL;
}
int main(int argc, char **argv) {
  assert(argc == 2);
  dataDir = argv[1];
  char path[1024];
  snprintf(path, sizeof path, "%s/tmdb.key", dataDir);
  FILE *fixture = fopen(path, "w");
  assert(fixture);
  fputs("fixture-fixture-fixture-fixture", fixture);
  assert(!fclose(fixture));

  const char *id = "tt1234567", *another = "tt7654321";
  const cJSON *list = NULL;
  assert(tmdb_episode_orders("kitsu:15", &list) == TMDB_OFF && !count);
  assert(tmdb_episode_group(id, "../dvd", &list) == TMDB_OFF && !count);
  assert(tmdb_episode_group(id, "dvd", &list) == TMDB_PENDING && count == 1);
  assert(tmdb_episode_group(id, "dvd", &list) == TMDB_PENDING && count == 1);
  reply(1, "/find/tt1234567?external_source=imdb_id", 200, "{\"tv_results\":[{\"id\":25}]}");
  reply(2, "/tv/25/episode_groups", 200, "{\"results\":[{\"id\":\"dvd\",\"type\":3},{\"id\":\"production\"}]}");
  assert(tmdb_episode_orders(id, &list) == TMDB_READY && cJSON_GetArraySize(list) == 2);
  assert(tmdb_episode_group(id, "unlisted", &list) == TMDB_NONE && count == 2);
  assert(tmdb_episode_group(id, "dvd", &list) == TMDB_PENDING && !list && count == 3);
  unsigned waiting = tmdb_episode_orders_revision();
  reply(3, "/tv/episode_group/dvd", 200, "{\"id\":\"dvd\",\"groups\":[{\"order\":5}]}");
  assert(tmdb_episode_orders_revision() != waiting);
  assert(tmdb_episode_group(id, "dvd", &list) == TMDB_READY && cJSON_GetArraySize(list) == 1 && count == 3);

  assert(tmdb_episode_group(id, "production", &list) == TMDB_PENDING && count == 4);
  reply(4, "/tv/episode_group/production", 200, "{\"id\":\"different\",\"groups\":[]}");
  assert(tmdb_episode_group(id, "production", &list) == TMDB_NONE && !list && count == 4);
  now += 301;
  assert(tmdb_episode_group(id, "production", &list) == TMDB_PENDING && count == 5);
  scope++;
  assert(tmdb_episode_orders(another, &list) == TMDB_PENDING && count == 6);
  assert(requests[5].cancelled);
  reply(5, "/tv/episode_group/production", -1, NULL);
  reply(6, "/find/tt7654321?external_source=imdb_id", 200, "{\"tv_results\":[],\"movie_results\":[{\"id\":3}]}");
  assert(tmdb_episode_orders(another, &list) == TMDB_NONE && !list && count == 6);
  puts("TMDB episode order requests passed");
  return 0;
}
