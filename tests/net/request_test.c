#include "core/net.h"
#include "core/tmdb.h"
#include "core/tmdb_routes.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char *dataDir;
static unsigned frame;
static char validated[65];
static int optOut;
static int (*phone_save)(const char *);

const char *plat_device_name(void) { return "fixture"; }
const char *update_current(void) { return "0.0.0"; }
void plat_thread_background(int nice) { (void)nice; }
int plat_mem_total_mb(void) { return 1024; }
const char *i18n_lang(void) { return "fr"; }
unsigned store_scope_serial(void) { return 1; }
const char *store_data_dir(void) { return dataDir; }
const char *store_get(const char *key, const char *def) {
  if (!strcmp(key, "acctKind"))
    return "nuvio";
  if (!strcmp(key, "nvTmdbValidated") && validated[0])
    return validated;
  return !strcmp(key, "tmdbNoNuvio") && optOut ? "1" : def;
}
void store_set(const char *key, const char *value) {
  if (!strcmp(key, "nvTmdbValidated")) {
    assert(strlen(value) == 64 && strspn(value, "0123456789abcdef") == 64);
    strcpy(validated, value);
  } else {
    assert(!strcmp(key, "tmdbNoNuvio"));
    optOut = 1;
  }
}
void store_remove(const char *key) {
  if (!strcmp(key, "nvTmdbValidated"))
    validated[0] = 0;
  else if (!strcmp(key, "tmdbNoNuvio"))
    optOut = 0;
}
void httpd_set_key_handler(int (*fn)(const char *key)) { phone_save = fn; }
int app_anime_on(void) { return 0; }
int anime_map_alid(const char *id) { (void)id; return 0; }
int anime_map_ready(void) { return 1; }
unsigned app_frame(void) { return frame; }
double app_now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (double)ts.tv_sec + ts.tv_nsec / 1e9;
}
Uint32 SDL_GetTicks(void) { return (Uint32)(app_now() * 1000); }

typedef struct {
  int calls, status;
  size_t bytes;
  cJSON *json;
} Answer;
static void answer(int status, const unsigned char *body, size_t len, void *ud) {
  Answer *a = ud;
  assert(!a->calls++);
  a->status = status;
  a->bytes = len;
  if (status == 200)
    a->json = net_json(body);
}
static void pause_ms(long ms) {
  struct timespec delay = { ms / 1000, ms % 1000 * 1000000 };
  nanosleep(&delay, NULL);
}
static void tick(void) {
  pause_ms(5);
  frame++;
  net_pump();
}
static void wait_answer(Answer *a, int status) {
  double until = app_now() + 8;
  while (!a->calls && app_now() < until)
    tick();
  assert(a->calls == 1);
  assert(a->status == status);
}
static void check_addon(const char *base, const char *path, int timeout, int bg, size_t max, int status) {
  char url[256];
  snprintf(url, sizeof url, "%s%s", base, path);
  Answer a = { 0 };
  double start = app_now();
  assert(net_addon_get(url, timeout, bg, max, answer, &a));
  wait_answer(&a, status);
  assert(app_now() - start < timeout / 1000.0 + 1.0);
  if (status == 200) {
    assert(cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(a.json, "whole")));
    cJSON_Delete(a.json);
  } else if (!status)
    assert(!a.bytes);
}
static void check_tmdb(const char *path, int status, int valid) {
  Answer a = { 0 };
  assert(tmdb_request(path, answer, &a));
  assert(!a.calls); /* even a cache hit is delivered by the pump */
  wait_answer(&a, status);
  assert((a.json != NULL) == valid);
  cJSON_Delete(a.json);
}
static void wait_key(void) {
  double until = app_now() + 5;
  while (tmdb_key_check_state() == TK_CHECKING && app_now() < until)
    tick();
  assert(tmdb_key_check_state() == TK_KEPT);
  tick();
}
static void barrier(const char *base, const char *path) {
  char url[256];
  snprintf(url, sizeof url, "%s%s", base, path);
  size_t len;
  int status = 0;
  free(net_fetch_sync(url, &len, &status, 3000));
  assert(status == 200);
}
static void busy_catalogues(const char *base) {
  char url[256];
  Answer catalog[5] = { 0 }, listing = { 0 };
  snprintf(url, sizeof url, "%s/catalog/hold", base);
  for (int i = 0; i < 5; i++)
    assert(net_addon_get(url, 8000, 0, 0, answer, &catalog[i]));
  barrier(base, "/catalog/busy");
  snprintf(url, sizeof url, "%s/listing", base);
  unsigned id = net_addon_get(url, 5000, 0, 0, answer, &listing);
  assert(id);
  net_promote_queued(id);
  double until = app_now() + 2;
  while (!listing.calls && app_now() < until)
    tick();
  assert(listing.calls == 1 && listing.status == 200);
  cJSON_Delete(listing.json);
  barrier(base, "/catalog/release");
  for (int i = 0; i < 5; i++) {
    wait_answer(&catalog[i], 200);
    cJSON_Delete(catalog[i].json);
  }
}
static void nuvio_keys(const char *base) {
  const char *legacy = "fixture_legacy_key_12345", *fresh = "fixture_nuvio_key_12345";
  char path[1024];
  snprintf(path, sizeof path, "%s/tmdb.key", dataDir);
  assert(!tmdb_has_key() && !tmdb_key_from_nuvio() && access(path, F_OK) != 0);
  assert(tmdb_key_offer(legacy, 1) == TKO_SAME); /* only after the profile supplies the key again */
  assert(tmdb_key_from_nuvio() && tmdb_has_user_key());
  tmdb_key_drop_nuvio();
  assert(!optOut && !tmdb_has_key());
  assert(tmdb_key_offer("fixture_late_key_12345", 1) == TKO_CHECKING);
  barrier(base, "/wait-for-validation");
  tmdb_key_drop_nuvio();
  assert(!tmdb_has_key() && tmdb_key_check_state() == TK_NONE);
  assert(tmdb_key_offer(fresh, 1) == TKO_CHECKING);
  wait_key();
  barrier(base, "/release-validation");
  double until = app_now() + 5;
  while (net_pending() && app_now() < until)
    tick();
  assert(!net_pending() && tmdb_key_check_state() == TK_KEPT && tmdb_key_from_nuvio());
  assert(tmdb_key_offer(fresh, 1) == TKO_SAME && access(path, F_OK) != 0);
  tmdb_key_drop_nuvio();
  assert(!tmdb_has_key() && !optOut);
  assert(tmdb_key_offer(fresh, 1) == TKO_SAME); /* no second configuration lookup */
  assert(tmdb_has_key() && tmdb_key_from_nuvio());
  tmdb_key_clear();
  assert(!tmdb_has_key() && optOut && tmdb_key_offer(fresh, 1) == TKO_NOT_A_KEY);
  store_remove("tmdbNoNuvio");
  assert(tmdb_key_offer(fresh, 1) == TKO_CHECKING);
  wait_key();
  assert(tmdb_key_offer(fresh, 0) == TKO_CHECKING); /* explicitly pasted, even if identical */
  tmdb_key_drop_nuvio();
  wait_key();
  assert(tmdb_has_key() && !tmdb_key_from_nuvio() && !access(path, F_OK));
  assert(tmdb_key_offer(legacy, 1) == TKO_NOT_A_KEY);
  tmdb_key_clear();
  store_remove("tmdbNoNuvio");
  assert(tmdb_key_offer("fixture_racing_key_12345", 1) == TKO_CHECKING);
  assert(phone_save("fixture_phone_key_12345") == 1);
  /* The phone has committed its manual key, but the main thread has not drained it yet. */
  until = app_now() + 5;
  while (net_pending() && app_now() < until)
    tick();
  assert(!net_pending() && tmdb_has_key() && !tmdb_key_from_nuvio() && !validated[0]);
  tmdb_key_drop_nuvio();
  tick();
  assert(tmdb_has_key() && !tmdb_key_from_nuvio() && !optOut);
}

int main(int argc, char **argv) {
  assert(tmdb_route("/3/tv/24/season/2?language=fr") == TR_SEASON);
  assert(tmdb_route("/movie/46/external_ids") == TR_IDS);
  assert(tmdb_route("/3/movie/121?append_to_response=external_ids") == TR_DETAILS);
  assert(tmdb_route("/3/discover/tv?sort_by=popularity.desc") == TR_DISCOVER);
  assert(tmdb_route("/search/movie?query=/external_ids") == TR_SEARCH);
  assert(tmdb_route(NULL) == TR_OTHER);
  assert((argc == 3 || argc == 4) && net_init(NULL));
  dataDir = argv[2];
  if (argc == 4) {
    nuvio_keys(argv[1]);
    return 0;
  }
  busy_catalogues(argv[1]);
  check_addon(argv[1], "/addon/reset", 3000, 0, 0, 200);
  check_addon(argv[1], "/addon/stall", 6000, 0, 0, 200);
  check_addon(argv[1], "/addon/short", 3000, 1, 0, 200);
  check_addon(argv[1], "/addon/short-always", 3000, 0, 0, 0);
  check_addon(argv[1], "/addon/partial-stall", 500, 0, 0, 0);
  check_addon(argv[1], "/addon/rate-limit", 3000, 0, 0, 429);
  check_addon(argv[1], "/addon/large", 3000, 1, 4, 0);
  check_addon(argv[1], "/addon/oversize", 5000, 0, 0, 0);
  char cache[1024];
  snprintf(cache, sizeof cache, "%s/cache/sample", dataDir);
  Answer disk = { 0 };
  assert(net_file(cache, answer, &disk));
  wait_answer(&disk, 404);
  assert(!disk.bytes);
  FILE *f = fopen(cache, "wb");
  assert(f && fputs("{}", f) >= 0 && !fclose(f));
  disk = (Answer){ 0 };
  assert(net_file(cache, answer, &disk));
  wait_answer(&disk, 200);
  assert(disk.bytes == 2 && cJSON_IsObject(disk.json));
  cJSON_Delete(disk.json);
  for (int i = 0; i < 8; i++)
    check_addon(argv[1], "/addon/keep-alive", 3000, 0, 0, 200);
  char url[256];
  snprintf(url, sizeof url, "%s/account", argv[1]);
  Answer account = { 0 };
  assert(net_account(url, NULL, "{}", 3000, answer, &account));
  wait_answer(&account, 0);

  for (int i = 10010; i < 10032; i++) {
    char id[16];
    snprintf(id, sizeof id, "tt%d", i);
    assert(tmdb_peek(id) == NULL); /* speculative card art never schedules a lookup */
  }
  const char *id = "tt10001", *find = "/find/tt10001?external_source=imdb_id";
  Answer cancelled = { 0 }, first = { 0 }, second = { 0 };
  unsigned cancel = tmdb_request(find, answer, &cancelled);
  assert(cancel && tmdb_request(find, answer, &first) && tmdb_request(find, answer, &second));
  assert(tmdb_loc("movie", id, 1) == NULL);
  pause_ms(40);
  net_cancel(cancel);
  wait_answer(&cancelled, -1);
  wait_answer(&first, 200);
  wait_answer(&second, 200);
  assert(first.json && second.json && first.json != second.json);
  cJSON_DeleteItemFromObjectCaseSensitive(first.json, "movie_results");
  assert(cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(second.json, "movie_results")));
  cJSON_Delete(first.json);
  cJSON_Delete(second.json);
  check_tmdb(find, 200, 1);
  double until = app_now() + 5;
  while (!tmdb_peek(id) && app_now() < until)
    tick();
  const TmdbLoc *loc = tmdb_peek(id);
  assert(loc && !strcmp(loc->name, "Titre fixture"));
  check_tmdb("/find/tt10001?external_source=imdb_id&language=fr", 200, 1);
  check_tmdb("/errors", 503, 0);
  check_tmdb("/errors", 503, 0);
  check_tmdb("/malformed", 200, 1); /* callers still accept a JSON prefix; the cache requires the full response */
  check_tmdb("/malformed", 200, 1);
  check_tmdb("/large", 200, 1);
  check_tmdb("/large", 200, 1);

  const char *series = "tt10002";
  assert(tmdb_state("series", series, 1) == TMDB_PENDING);
  until = app_now() + 5;
  int state;
  do {
    tick();
    state = tmdb_state("series", series, 0);
  } while (state == TMDB_PENDING && app_now() < until);
  assert(state == TMDB_READY);
  const char *name;
  loc = tmdb_loc("series", series, 0);
  assert(loc && !loc->light && tmdb_episode(loc, 1, 1, &name, NULL) && !strcmp(name, "Pilote fixture"));

  /* A key change uses a different cache scope, and validation is an actual local request. */
  assert(tmdb_key_offer("fixture_alternate_key_12345", 0) == TKO_CHECKING);
  wait_key();
  tmdb_key_drop_nuvio();
  assert(tmdb_has_key() && !tmdb_key_from_nuvio());
  check_tmdb(find, 200, 1);
  tmdb_key_clear();
  tick();
  assert(!tmdb_request(find, answer, &first));
  assert(!net_pending());
}
