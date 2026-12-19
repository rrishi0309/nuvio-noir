/* Local playback against a fake store. No transport, real library mutation paths. */
#include "core/stremio.c"
#include <assert.h>

static int nv = 1, pushes;
static cJSON *library;
const char *store_get(const char *key, const char *def) {
  return !strcmp(key, "acctKind") && nv ? "nuvio" : def;
}
cJSON *store_node(const char *key) { return !strcmp(key, "lib") ? library : NULL; }
cJSON *store_branch(const char *key, int array) { assert(!array); return store_node(key); }
int store_set_node(const char *key, cJSON *node) { assert(!strcmp(key, "lib") && node == library); return 1; }
unsigned store_stream_scope(void) { return 1; }
int audiolang_uses_alias(const char *id) { (void)id; return 0; }
void audiolang_alias(const char *id, const char *imdb) { (void)id; (void)imdb; }
void nv_push_soon(void) { pushes++; }
int sp_local_only(void) { return 1; }
unsigned net_post_json(const char *url, const char *json, NetCb cb, void *ud) { assert(0); return 0; }
Uint32 SDL_GetTicks(void) { return 1000; }
double app_now(void) { return 20; }
int main(void) {
  library = cJSON_CreateObject();
  Item show = { .id = "a", .type = "series", .name = "Show" };
  cJSON *meta = cJSON_Parse("{\"status\":\"Ended\",\"videos\":["
                            "{\"id\":\"a:1:1\",\"season\":1,\"episode\":1},"
                            "{\"id\":\"a:1:2\",\"season\":1,\"episode\":2}]}");
  meta_put("series_a", show.id, meta, 0, store_stream_scope());
  lib_toggle(&show);
  cJSON *saved = lib_get("a");
  assert(pushes == 1 && nm_status(saved) == NM_PLAN && js_num(saved, NM_LIBRARY_EDIT, 0) > 0);
  cJSON_ReplaceItemInObject(saved, NM_STATUS_AT, cJSON_CreateNumber(100));
  lib_set_progress("a", &show, "a:1:1", 30000, 120000, 1, 1, 1);
  assert(nm_status(saved) == NM_WATCHING);
  const char *episodes[] = { "a:1:1", "a:1:2" };
  lib_set_eps_watched(saved, js_arr(meta, "videos"), episodes, 1, 1);
  assert(nm_status(saved) == NM_WATCHING);
  lib_set_eps_watched(saved, js_arr(meta, "videos"), episodes + 1, 1, 1);
  assert(nm_status(saved) == NM_COMPLETED);
  Item film = { .id = "b", .type = "movie", .name = "Film", .catalog = { .runtime = 95, .imdbScore = 7.5 } };
  lib_toggle(&film);
  cJSON *movie = lib_get("b");
  assert(js_num(movie, "runtime", 0) == 95 && js_num(movie, "imdbRating", 0) == 7.5);
  cJSON_ReplaceItemInObject(movie, NM_STATUS_AT, cJSON_CreateNumber(100));
  lib_set_progress("b", &film, "b", 5000, 120000, 1, -1, -1);
  assert(nm_status(movie) == NM_PLAN);
  lib_set_movie_watched(movie, 1);
  assert(nm_status(movie) == NM_COMPLETED);
  lib_toggle(&film);
  lib_set_progress("b", &film, "b", 12000, 120000, 1, -1, -1);
  assert(!lib_has("b") && js_num(movie, NM_LIBRARY_EDIT, 0) < 0);
  nv = 0;
  int before = pushes;
  Item other = { .id = "c", .type = "movie", .name = "Other service" };
  lib_toggle(&other);
  lib_set_movie_watched(lib_get("c"), 1);
  assert(!cJSON_GetObjectItem(lib_get("c"), NM_STATUS) && pushes == before);
  cJSON_Delete(library);
  cJSON_Delete(meta);
  puts("Local watch activity, final episode, removal and account isolation passed");
}
