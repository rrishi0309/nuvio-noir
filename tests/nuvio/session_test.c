/* Drive the production account code against an in-memory transport. */
#include "core/net.h"
#include "core/json.h"
#include "core/movieguests.h"
#include "core/stprof.h"
#include "core/nuvio.h"
#include "core/nuvio_merge.h"
#include "core/store.h"
#include "core/stremio.h"
#include "core/tmdb.h"
#include "core/url.h"
#include "screens/player.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_REQUESTS 96
static struct {
  char url[700], headers[3000], body[1000];
  NetCb cb;
  void *ud;
} requests[MAX_REQUESTS];
static unsigned count;

unsigned net_account(const char *url, const char *headers, const char *body, int timeoutMs, NetCb cb, void *ud) {
  assert(count < sizeof requests / sizeof requests[0]);
  assert(timeoutMs > 0);
  snprintf(requests[count].url, sizeof requests[count].url, "%s", url);
  snprintf(requests[count].headers, sizeof requests[count].headers, "%s", headers);
  snprintf(requests[count].body, sizeof requests[count].body, "%s", body ? body : "");
  requests[count].cb = cb;
  requests[count].ud = ud;
  return ++count;
}

static int random_ok = 1;
int plat_random(void *buffer, int n) {
  assert(n == 20);
  memset(buffer, 0xa5, (size_t)n);
  return random_ok;
}
void lib_invalidate(void) {}
int sb_signed_in(void) { return acct_is_nuvio() ? nv_signed_in() : sb_auth_key() != NULL; }
static cJSON *movie_cache;
cJSON *sb_meta_cached(const char *type, const char *id) {
  return !strcmp(type, "movie") ? cJSON_GetObjectItemCaseSensitive(movie_cache, id) : NULL;
}
unsigned lib_version(void) { return 0; }
cJSON *lib_all(void) { return store_branch("lib", 0); }
void recs_account_changed(void) {}
int acct_is_nuvio(void) { return !strcmp(store_get("acctKind", ""), "nuvio"); }
void sb_account_moved(void) {}
const char *sb_auth_key(void) { return store_get("authKey", NULL); }
cJSON *sb_addons_account(void) { return store_node("addons"); }
void sync_home_changed(void) { assert(0); }
int nv_home_items_ok(const cJSON *items) { (void)items; return 0; }
int http_origin(const char *url, HttpOrigin *out) {
  (void)out;
  assert(!strcmp(url, "https://missing.invalid/manifest.json"));
  return 0;
}
void sb_manifest_health(const char *url, int st, int ok, double elapsed) {
  (void)url; (void)st; (void)ok; (void)elapsed;
}
unsigned net_get_bg(const char *url, int ms, NetCb cb, void *ud) {
  assert(!strcmp(url, "https://fixture.invalid/manifest.json") || !strcmp(url, "https://missing.invalid/manifest.json"));
  return net_account(url, "", NULL, ms, cb, ud);
}
/* The transport suite drives the real key validator. Here observe what each Nuvio session offers it. */
static int imported;
int tmdb_builtin(void) { return 0; }
int tmdb_has_key(void) { return imported; }
int tmdb_key_from_nuvio(void) { return imported; }
void tmdb_key_clear(void) { assert(0); }
void tmdb_key_drop_nuvio(void) { imported = 0; }
int tmdb_key_offer(const char *k, int fromNuvio) {
  assert(fromNuvio && !strcmp(k, "fixture_nuvio_key_12345"));
  imported = 1;
  return TKO_CHECKING;
}
const char *plat_device_name(void) { return "fixture"; }
void plat_thread_background(int nice) { (void)nice; }
#include <SDL2/SDL.h>
Uint64 SDL_GetPerformanceFrequency(void) { return 1000; }
static Uint64 ticks;
Uint64 SDL_GetPerformanceCounter(void) { return ticks; }
Uint32 SDL_GetTicks(void) { return (Uint32)ticks; }

static int playing, paused;
int player_open(void) { return playing; }
int player_paused(void) { return paused; }
cJSON *lib_get(const char *id) { return cJSON_GetObjectItemCaseSensitive(lib_all(), id); }
void lib_commit(void) { store_set_node("lib", lib_all()); }
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  cb(sb_meta_cached(type, id), ud);
}

static void logout(int chosen, const char *expires) {
  store_set("nvAccess", "tv-session");
  store_set("nvRefresh", "tv-refresh");
  store_set("nvExp", expires);
  store_set("acctKind", "nuvio");
  if (chosen)
    store_set("nvProfile", "1");
  unsigned req = count;
  nv_logout();
  assert(!nv_signed_in());
  assert(count == req + 1);
  assert(!strcmp(requests[req].url, "https://account.invalid/auth/v1/logout?scope=local"));
  assert(!strcmp(requests[req].headers, "apikey: k\nAuthorization: Bearer tv-session\nAccept: application/json"));
  assert(!strcmp(requests[req].body, "{}"));
}

static void reply(unsigned req, int status, const char *json) {
  assert(req < count && requests[req].cb);
  NetCb cb = requests[req].cb;
  requests[req].cb = NULL;
  cb(status, (const unsigned char *)json, strlen(json), requests[req].ud);
}

static void done(int ok, const char *error, void *ud) {
  (void)error;
  *(int *)ud = ok;
}

static void late_refresh(int replace) {
  store_set("nvAccess", "old-session");
  store_set("nvRefresh", "old-refresh");
  store_set("nvExp", "0");
  unsigned refresh = count;
  int pin = -1;
  nv_profile_verify_pin(2, "1234", done, &pin);
  assert(count == refresh + 1 && strstr(requests[refresh].url, "grant_type=refresh_token"));
  assert(pin == -1);
  if (replace) {
    int login = -1;
    unsigned password = count;
    nv_login_email("viewer@example.invalid", "fixture", done, &login);
    reply(password, 200, "{\"access_token\":\"new-session\",\"refresh_token\":\"new-refresh\"}");
    assert(login == 1);
  } else
    nv_logout();
  unsigned after = count;
  reply(refresh, 200, "{\"access_token\":\"stale-session\",\"refresh_token\":\"stale-refresh\"}");
  assert(nv_signed_in() == replace);
  assert(!strcmp(store_get("nvAccess", ""), replace ? "new-session" : ""));
  assert(count == after && pin == 0);
  if (replace)
    nv_logout();
}

/* The other service is opened while the session is being renewed. The server has already retired the old refresh
   token, so the new one must be kept: coming back would otherwise end in a sign-out. */
static void renewal_across_services(void) {
  store_set("acctKind", "nuvio");
  store_set("nvAccess", "old-session");
  store_set("nvRefresh", "old-refresh");
  store_set("nvExp", "0");
  unsigned refresh = count;
  int pin = -1;
  nv_profile_verify_pin(2, "1234", done, &pin);
  assert(count == refresh + 1 && strstr(requests[refresh].url, "grant_type=refresh_token"));
  acct_begin_add();
  assert(!acct_is_nuvio() && pin == 0);
  unsigned after = count;
  reply(refresh, 200, "{\"access_token\":\"new-session\",\"refresh_token\":\"new-refresh\"}");
  assert(count == after && !acct_is_nuvio());
  assert(!strcmp(store_get("nvAccess", ""), "new-session") && !strcmp(store_get("nvRefresh", ""), "new-refresh"));
  nv_logout();
}

/* Signing out erases the profile's data from this TV, so only the account server may end a session: a proxy's or a
   firewall's error page is one more failed request. */
static void renewal_refused(void) {
  static const struct { int status, lost; const char *body; } cases[] = {
    { 403, 0, "<html><title>Attention required</title></html>" },
    { 401, 0, "{\"message\":\"Invalid API key\"}" },
    { 400, 0, "" },
    { 503, 0, "{\"msg\":\"unavailable\"}" },
    { 400, 1, "{\"error\":\"invalid_grant\",\"error_description\":\"Invalid Refresh Token\"}" },
    { 400, 1, "{\"code\":400,\"error_code\":\"refresh_token_already_used\",\"msg\":\"Invalid Refresh Token\"}" },
    { 403, 1, "{\"code\":\"session_not_found\",\"message\":\"Session not found\"}" },
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    store_set("acctKind", "nuvio");
    store_set("nvAccess", "old-session");
    store_set("nvRefresh", "old-refresh");
    store_set("nvExp", "0");
    unsigned refresh = count;
    int pin = -1;
    nv_profile_verify_pin(2, "1234", done, &pin);
    assert(count == refresh + 1);
    reply(refresh, cases[i].status, cases[i].body);
    assert(pin == 0);
    assert(nv_session_lost() == cases[i].lost && nv_signed_in() == !cases[i].lost);
    nv_logout();
  }
}

static void save_kept_profiles(void) {
  store_set("acctKind", "nuvio");
  store_set("nvAccess", "tv-session");
  store_set("nvRefresh", "tv-refresh");
  store_set("nvExp", "4102444800");
  store_set("nvOwner", "test");
  store_set("nvProfile", "1");
  assert(store_set_node("nvProfiles", cJSON_Parse("[{\"i\":1,\"name\":\"Viewer\",\"pin\":false,\"pinVerified\":true},"
                                                   "{\"i\":2,\"name\":\"Locked\",\"pin\":true,\"pinVerified\":true}]")));
  store_flush();
}
static const char *credential = "[{\"provider\":\"tmdb\",\"credential_json\":{\"api_key\":\"fixture_nuvio_key_12345\"}}]";
static unsigned addon_pull(int profile, int expectCreds) {
  unsigned req = count;
  nv_sync_addons(NULL, NULL);
  assert(count == req + 2 + expectCreds);
  if (expectCreds) {
    assert(strstr(requests[req].url, "sync_pull_provider_credentials"));
    char body[64];
    snprintf(body, sizeof body, "{\"p_profile_id\":%d}", profile);
    assert(!strcmp(requests[req].body, body));
  }
  assert(strstr(requests[req + expectCreds].url, "sync_pull_home_catalog_settings"));
  reply(req + expectCreds, 200, "[]");
  reply(req + expectCreds + 1, 200, "[{\"enabled\":false}]");
  return req;
}
static void guest_library(void) {
  assert(store_set_node("lib", cJSON_Parse(
      "{\"movie1\":{\"_id\":\"movie1\",\"type\":\"movie\",\"removed\":false,\"genres\":[\"Comedy\",\"Comedy\",\"private\"]},"
      "\"movie2\":{\"_id\":\"movie2\",\"type\":\"movie\",\"removed\":false,\"genres\":[\"Drama\",\"Science Fiction\"]},"
      "\"movie3\":{\"_id\":\"movie3\",\"type\":\"movie\",\"removed\":false,\"genres\":[\"Drama\"]},"
      "\"movie4\":{\"_id\":\"movie4\",\"type\":\"movie\",\"removed\":true,\"genres\":[\"Horror\"]}}")));
}
static void local_guests(void) {
  MovieGuest g;
  store_set("authKey", "local-test");
  assert(sp_add("Guest", "Host") == 2);
  guest_library();
  assert(cJSON_AddItemToObject(lib_all(), "watched", cJSON_Parse(
      "{\"_id\":\"watched\",\"type\":\"movie\",\"removed\":false,\"state\":{\"timesWatched\":1}}")));
  movie_cache = cJSON_Parse("{\"watched\":{\"genres\":[\"Mystery\"]}}");
  assert(movie_cache);
  assert(!movie_sharing() && movie_can_share() && !movie_guests(&g, 1));
  unsigned req = count;
  assert(movie_share(1) && movie_sharing() && !movie_guests(&g, 1));
  sp_select(2);
  int ok = -1;
  movie_confirm_guests(done, &ok);
  assert(ok == 1 && count == req);
  assert(!movie_sharing() && movie_guests(&g, 1) == 1 && g.n == 4 && !strcmp(g.name, "Host"));
  assert(!strcmp(g.genres[0], "Drama") && !strcmp(g.genres[2], "Mystery") && !strcmp(g.genres[3], "Sci-Fi"));
  cJSON_Delete(movie_cache);
  movie_cache = NULL;
  sp_select(1);
  assert(movie_share(0) && !movie_sharing());
  sp_select(2);
  assert(!movie_guests(&g, 1));
  guest_library();
  assert(movie_share(1));
  sp_pin_set(2, "1234");
  assert(!movie_can_share() && !movie_sharing() && !movie_share(1));
  sp_select(1);
  assert(!movie_guests(&g, 1));
  sp_pin_set(2, "");
  assert(!movie_guests(&g, 1));
  sp_forget();
  store_remove("authKey");
  store_remove("lib");
}

static void assert_persisted_revocation(void) {
  char path[1400], contents[8192];
  snprintf(path, sizeof path, "%s/state.json", store_data_dir());
  FILE *file = fopen(path, "r");
  assert(file);
  size_t n = fread(contents, 1, sizeof contents, file);
  assert(feof(file));
  fclose(file);
  cJSON *saved = cJSON_ParseWithLength(contents, n);
  assert(saved);
  const cJSON *row = cJSON_GetArrayItem(js_arr(saved, "nvProfiles"), 0);
  assert(js_num(row, "i", 0) == 1 && js_bool(row, "pin", 0) && !js_arr(row, "movieGenres"));
  cJSON_Delete(saved);
}

static void profile_credentials(void) {
  local_guests();
  save_kept_profiles();
  store_set("nvHasTmdb", "1"); /* stale global hint from an older version */
  store_set("nvAvAt", "4102444800");
  assert(store_set_node("nvAvCat", cJSON_CreateObject()));
  unsigned req = count;
  nv_pull_profiles(NULL, NULL);
  reply(req, 200, "[]");
  reply(req + 1, 200, "[{\"profile_index\":1},{\"profile_index\":2}]");
  assert(!nv_has_tmdb_key());
  MovieGuest guest;
  guest_library();
  assert(movie_share(1) && movie_sharing());
  nv_profile_select(2);
  assert(movie_guests(&guest, 1) == 1 && guest.id == 1 && guest.n == 3);
  const char *rows = "[{\"profile_index\":1},{\"profile_index\":2}]";
  int ok = -1;
  req = count;
  nv_pull_profiles(NULL, NULL);
  assert(!movie_guests(&guest, 1));
  reply(req, 200, "[]");
  int abandoned = -1;
  movie_confirm_guests(done, &abandoned);
  movie_confirm_guests(done, &ok);
  assert(count == req + 2 && ok == -1 && abandoned == 0);
  reply(req + 1, 200, rows);
  assert(count == req + 4 && ok == -1 && !movie_guests(&guest, 1));
  assert(strstr(requests[req + 2].url, "sync_pull_profile_locks"));
  reply(req + 3, 200, rows);
  assert(ok == -1 && !movie_guests(&guest, 1));
  reply(req + 2, 200, "[]");
  assert(ok == 1 && movie_guests(&guest, 1) == 1);

  req = count;
  ok = -1;
  movie_confirm_guests(done, &ok);
  reply(req, 503, "[]");
  reply(req + 1, 200, rows);
  assert(ok == 0 && !movie_guests(&guest, 1) && nv_profile_can_open(2));

  req = count;
  ok = -1;
  movie_confirm_guests(done, &ok);
  reply(req, 200, "[{\"profile_index\":1,\"pin_enabled\":true}]");
  assert(ok == -1 && !nv_profile_can_open(1));
  assert_persisted_revocation();
  reply(req + 1, 503, "[]");
  assert(ok == 0 && !movie_guests(&guest, 1) && nv_profile_can_open(2));
  req = count;
  movie_confirm_guests(done, &ok);
  reply(req, 200, "[]");
  reply(req + 1, 200, rows);
  assert(ok == 1 && !movie_guests(&guest, 1));
  nv_profile_select(1);
  reply(addon_pull(1, 1), 200, credential);
  assert(nv_has_tmdb_key() && imported && !store_get("nvHasTmdb", NULL));
  addon_pull(1, 0);
  store_set("nvTmdbValidated", "profile-one");
  store_set_node("seriesTrackPrefs", cJSON_Parse("[{\"key\":\"series:tt1\",\"audio\":\"jpn\"}]"));
  store_set("rememberSeriesTracks", "false");
  store_set("releaseGroups", "+studio");
  store_set_node("tvMix", cJSON_Parse("[{}]"));
  store_set_node("episodeOrders", cJSON_Parse("{\"tt1\":\"air\"}"));
  store_set_node("historyHidden", cJSON_Parse("{\"tt1\":1}"));
  store_set("episodeGuide", "fixture");
  store_set("sceneMarks", "my scenes");
  store_set("homeRows", "my home");
  store_set("savedCollections", "my collections");
  store_set("remoteGreen", "sleep");
  store_set("liveRows", "my channels");
  store_set_node("recentChannels", cJSON_Parse("[{\"id\":\"tv:one\"}]"));
  store_set_node("tvReminders", cJSON_Parse("[{\"id\":\"tv:one\"}]"));
  unsigned stale = count;
  nv_use_tmdb_key();
  nv_profile_select(2);
  assert(!store_node("seriesTrackPrefs") && !store_node("rememberSeriesTracks"));
  assert(!store_node("episodeOrders") && !store_node("releaseGroups") && !store_node("tvMix"));
  assert(!store_node("savedCollections") && !store_node("remoteGreen") && !store_node("historyHidden"));
  assert(!store_node("episodeGuide") && !store_node("sceneMarks") && !store_node("homeRows") && !store_node("liveRows"));
  assert(!store_node("recentChannels") && !store_node("tvReminders"));
  assert(!nv_has_tmdb_key() && !imported && !store_get("nvTmdbValidated", NULL));
  req = addon_pull(2, 1); /* the new profile gets its own ten-minute throttle */
  reply(stale, 200, credential);
  assert(!nv_has_tmdb_key() && !imported);
  reply(req, 200, credential);
  assert(nv_has_tmdb_key() && imported);
  req = count;
  nv_use_tmdb_key();
  reply(req, 503, "[]");
  assert(nv_has_tmdb_key() && imported); /* an error is not an empty snapshot */
  stale = count;
  nv_use_tmdb_key();
  nv_use_tmdb_key();
  reply(stale + 1, 200, "[]");
  reply(stale, 200, credential);
  assert(!nv_has_tmdb_key() && !imported);
  nv_profile_select(1);
  assert(!strcmp(store_get("nvTmdbValidated", ""), "profile-one") && !imported);
  assert(cJSON_GetArraySize(store_node("seriesTrackPrefs")) == 1 && store_node("historyHidden"));
  assert(!strcmp(store_get("rememberSeriesTracks", ""), "false"));
  assert(cJSON_IsObject(store_node("episodeOrders")) && cJSON_IsArray(store_node("tvMix")));
  assert(!strcmp(store_get("releaseGroups", ""), "+studio"));
  assert(!strcmp(store_get("episodeGuide", ""), "fixture") && !strcmp(store_get("sceneMarks", ""), "my scenes"));
  assert(!strcmp(store_get("savedCollections", ""), "my collections") && !strcmp(store_get("remoteGreen", ""), "sleep"));
  assert(!strcmp(store_get("homeRows", ""), "my home") && !strcmp(store_get("liveRows", ""), "my channels"));
  assert(cJSON_GetArraySize(store_node("recentChannels")) == 1 && cJSON_GetArraySize(store_node("tvReminders")) == 1);
  reply(addon_pull(1, 1), 200, credential);
  assert(imported);
  acct_begin_add();
  assert(!acct_is_nuvio() && !imported && !nv_has_tmdb_key() && !store_get("nvTmdbValidated", NULL));
  assert(!store_node("episodeOrders") && !store_node("releaseGroups") && !store_node("tvMix"));
  assert(!store_node("recentChannels") && !store_node("tvReminders"));
  assert(acct_restore_kept() && !imported);
  assert(cJSON_IsObject(store_node("episodeOrders")) && cJSON_IsArray(store_node("tvMix")));
  assert(!strcmp(store_get("releaseGroups", ""), "+studio"));
  req = count;
  nv_pull_profiles(NULL, NULL);
  reply(req, 200, "[]");
  reply(req + 1, 200, "[{\"profile_index\":1}]");
  reply(addon_pull(1, 1), 200, credential);
  assert(imported);
  req = count;
  nv_use_tmdb_key();
  nv_logout();
  reply(req, 200, credential);
  assert(!store_node("episodeOrders") && !store_node("releaseGroups") && !store_node("tvMix"));
  assert(!store_node("recentChannels") && !store_node("tvReminders"));
  assert(!nv_has_tmdb_key() && !imported && !store_get("nvHasTmdb", NULL) && !store_get("nvTmdbValidated", NULL));
}
static void profile_locks(void) {
  const char *rows = "[{\"profile_index\":1,\"name\":\"Viewer\"},{\"profile_index\":2,\"name\":\"Locked\"}]";
  const char *locks = "[{\"profile_index\":2,\"pin_enabled\":true}]";
  /* A separate process wrote the previous lock state. Local history cannot authorize this launch. */
  assert(nv_signed_in() && nv_profile_current() == 1 && nv_profile_count() == 2);
  assert(!nv_profile_can_open(1) && !nv_profile_can_open(2));
  nv_sync_library(NULL, NULL);
  assert(count == 0);
  int ok = -1;
  unsigned req = count;
  nv_pull_profiles(NULL, NULL);
  nv_pull_profiles(done, &ok);
  assert(count == req + 2 && strstr(requests[req].url, "sync_pull_profile_locks"));
  reply(req + 1, 200, rows);
  assert(nv_profiles_loading() && ok == -1 && !nv_profile_can_open(1));
  nv_sync_library(NULL, NULL);
  assert(count == req + 2);
  reply(req, 200, "[{\"profile_index\":1,\"pin_enabled\":true},{\"profile_index\":2,\"pin_enabled\":true}]");
  assert(ok == 1 && nv_profile_locks_fresh() && !nv_profile_can_open(1));
  assert(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetArrayItem(store_node("nvProfiles"), 0), "pin")));

  req = count;
  nv_pull_profiles(done, &ok);
  reply(req, 200, locks);
  assert(!nv_profile_can_open(1)); /* only the complete pair authorizes entry */
  reply(req + 1, 200, rows);
  assert(ok == 1 && nv_profile_can_open(1) && !nv_profile_can_open(2));

  req = count;
  nv_use_tmdb_key();
  reply(req, 200, credential);
  assert(imported);
  req = count;
  nv_pull_profiles(done, &ok);
  reply(req, 200, "[{\"profile_index\":1,\"pin_enabled\":true}]");
  assert(nv_profiles_loading() && !nv_profile_can_open(nv_profile_current())); /* re-gate before the roster */
  assert(!imported && !nv_has_tmdb_key());
  reply(req + 1, 200, rows);
  assert(ok == 1 && !nv_profile_can_open(nv_profile_current()));

  req = count;
  nv_pull_profiles(done, &ok);
  reply(req + 1, 200, "[{\"profile_index\":1,\"name\":\"Renamed\"}]");
  reply(req, 403, "[]");
  NvProfile p;
  assert(ok == 0 && !nv_profiles_loading() && !nv_profile_locks_fresh());
  nv_sync_library(NULL, NULL);
  assert(count == req + 2);
  assert(nv_profile_count() == 2);
  assert(nv_profile_get(0, &p) && !strcmp(p.name, "Viewer") && p.pin);
  assert(nv_profile_get(1, &p) && p.pin); /* the formerly unlocked profile cannot get in either */
  assert(cJSON_IsTrue(cJSON_GetObjectItem(cJSON_GetArrayItem(store_node("nvProfiles"), 0), "pin")));
  nv_profile_select(2);
  assert(nv_profile_current() == 1);
  req = count;
  nv_profile_verify_pin(1, "1234", done, &ok);
  reply(req, 200, "true");
  assert(ok == 1 && nv_profile_can_open(1) && !nv_profile_can_open(2));
  nv_logout();
}

static void pin_replies(void) {
  store_set("nvAccess", "tv-session");
  store_set("nvRefresh", "tv-refresh");
  store_set("nvExp", "4102444800");
  static const struct { int status, ok; const char *json; } cases[] = {
    { 200, 1, "[{\"unlocked\":true,\"retry_after_seconds\":0}]" },
    { 200, 0, "[{\"unlocked\":false,\"retry_after_seconds\":0}]" },
    { 200, 0, "[{\"unlocked\":\"true\",\"valid\":true}]" },
    { 200, 0, "[]" },
    { 200, 0, "invalid" },
    { 200, 1, "[true]" },
    { 200, 1, "{\"valid\":true}" },
    { 200, 1, "[{\"verify_profile_pin\":true}]" },
    { 500, 0, "[{\"unlocked\":true}]" },
    { 200, 0, "[{\"unlocked\":true,\"retry_after_seconds\":5}]" },
  };
  for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
    int ok = -1;
    unsigned req = count;
    nv_profile_verify_pin(1, "1234", done, &ok);
    assert(count == req + 1);
    reply(req, cases[i].status, cases[i].json);
    assert(ok == cases[i].ok);
  }
  assert(nv_profile_pin_wait(1) == 5 && nv_profile_pin_wait(2) == 0);
  unsigned req = count;
  int ok = -1;
  ticks = 4999;
  nv_profile_verify_pin(1, "1234", done, &ok);
  assert(ok == 0 && count == req && nv_profile_pin_wait(1) == 1);
  ticks = 5000;
  nv_profile_verify_pin(1, "1234", done, &ok);
  assert(count == req + 1 && nv_profile_pin_wait(1) == 0);
  reply(req, 429, "{\"retry_after_seconds\":7}");
  assert(ok == 0 && nv_profile_pin_wait(1) == 7);
  nv_logout();
}

static void abandoned_login(int exchanging) {
  int ok = -1;
  unsigned start = count;
  nv_qr_start(done, &ok);
  reply(start, 200, "{\"access_token\":\"anon\"}");
  assert(strstr(requests[start + 1].body, "\"p_device_nonce\":\"a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5\""));
  reply(start + 1, 200, "{\"device_code\":\"dc\",\"user_code\":\"user\",\"verification_uri_complete\":\"https://account.invalid\"}");
  assert(ok == 1);
  unsigned poll = count;
  ok = -1;
  nv_qr_poll(done, &ok);
  if (exchanging) {
    reply(poll, 200, "{\"status\":\"approved\"}");
    assert(count == poll + 2 && strstr(requests[poll + 1].url, "tv-logins-exchange"));
  }
  nv_login_cancel(); /* switching services abandons this login before the callback */
  unsigned after = count;
  if (exchanging)
    reply(poll + 1, 200, "{\"access_token\":\"stale-session\",\"refresh_token\":\"stale-refresh\"}");
  else
    reply(poll, 200, "{\"status\":\"approved\"}");
  assert(count == after && !nv_signed_in() && ok == -1);
}

static void qr_random_failure(void) {
  int ok = -1;
  unsigned before = count;
  random_ok = 0;
  nv_qr_start(done, &ok);
  random_ok = 1;
  assert(ok == 0 && count == before && !*nv_qr_code() && !*nv_qr_link());
}

/* A retry for one offline addon must leave active stream requests for the other addons alone. */
static void addon_refresh(void) {
  const char *rows = "[{\"url\":\"https://fixture.invalid\"},{\"url\":\"https://missing.invalid\"}]";
  assert(store_set_node("addons", cJSON_Parse("[{\"transportUrl\":\"https://fixture.invalid/manifest.json\","
                                             "\"manifest\":{\"id\":\"test\"},\"nvAt\":4102444800}]")));
  unsigned scope = store_stream_scope();
  for (int i = 0; i < 3; i++) {
    unsigned req = count;
    if (i)
      nv_addons_force_next();
    nv_sync_addons(NULL, NULL);
    if (strstr(requests[req].url, "sync_pull_provider_credentials"))
      reply(req++, 200, "[]");
    assert(strstr(requests[req].url, "sync_pull_home_catalog_settings"));
    reply(req++, 200, "[]");
    reply(req++, 200, rows);
    unsigned serial = store_serial();
    if (i)
      reply(req++, 200, i == 1 ? "{\"id\":\"test\"}" : "{\"id\":\"new\"}");
    reply(req++, 0, "");
    assert(req == count && !nv_addons_pending());
    assert((store_stream_scope() != scope) == (i == 2));
    assert((store_serial() != serial) == (i != 0));
    if (i == 1) {
      double at = js_num(store_node("addons")->child, "nvAt", 0);
      assert(at > 0 && at != 4102444800.0);
    }
  }
}

/* Start real library jobs against the fake transport, stopping before the threaded merge. */
static void playback_sync(void) {
  unsigned req = count;
  playing = 1;
  cJSON *row = cJSON_AddObjectToObject(lib_all(), "movie");
  cJSON_AddNumberToObject(row, NM_PROGRESS_EDIT, 123);
  lib_commit();
  nv_push_soon();
  ticks += 4999;
  nv_tick();
  assert(count == req);
  ticks += 1;
  nv_tick();
  assert(count == req);
  ticks += 174999;
  nv_push_soon();
  nv_tick();
  assert(count == req);
  ticks += 1; /* the previous job finished exactly 180 seconds ago */
  nv_tick();
#if SB_WEBOS
  ticks += 240000;
  nv_tick();
  assert(count == req && !nv_sync_status().busy && nv_sync_status().pending == 1);
  paused = 1;
  nv_tick();
#endif
  assert(count == req + 1 && nv_sync_status().busy && strstr(requests[req].url, "sync_pull_library"));
  paused = 0;
  nv_push_soon(); /* a further save during the job must survive */
  ticks += 5000;
  nv_tick();
  assert(count == req + 1);
  reply(req++, 200, "[]");
  assert(count == req + 1 && strstr(requests[req].url, "sync_pull_watch_progress"));
  reply(req++, 503, "[]");
  nv_tick();
  assert(count == req);
  playing = 0;
  nv_tick();
  assert(count == req + 1 && nv_sync_status().busy);
  reply(req++, 503, "[]");
  playing = 1;
  nv_push_soon();
  ticks += 5000;
  nv_tick();
  assert(count == req);
  nv_sync_library(NULL, NULL); /* an explicit sync goes straight through */
  assert(count == req + 1);
  reply(req++, 503, "[]");
  playing = 0;
  nv_tick();
  assert(count == req && nv_sync_status().pending == 1);
}

static void full_progress_snapshot(void) {
  store_set("nvAccess", "tv-session");
  store_set("nvRefresh", "tv-refresh");
  store_set("nvExp", "4102444800");
  store_set("nvOwner", "test");
  store_set("nvProfile", "1");
  unsigned req = count;
  nv_pull_profiles(NULL, NULL);
  reply(req, 200, "[]");
  reply(req + 1, 200, "[{\"profile_index\":1}]");
  assert(nv_profile_can_open(1));
  addon_refresh();
  store_set_node("nvSyncState", cJSON_Parse("{\"cursor\":[0,0,0]}"));
  cJSON *full = cJSON_CreateArray();
  for (int i = 0; i < NM_PROGRESS_PULL_LIMIT; i++) {
    char id[24];
    snprintf(id, sizeof id, "row%d", i);
    cJSON *row = cJSON_CreateObject();
    cJSON_AddStringToObject(row, "content_id", id);
    cJSON_AddStringToObject(row, "progress_key", id);
    cJSON_AddItemToArray(full, row);
  }
  char *rows = cJSON_PrintUnformatted(full);
  assert(rows);
  cJSON_Delete(full);

  req = count;
  nv_sync_library(NULL, NULL);
  assert(nv_sync_status().busy);
  assert(strstr(requests[req].url, "sync_pull_library"));
  reply(req++, 200, "[]");
  assert(strstr(requests[req].url, "sync_pull_watch_progress") && strstr(requests[req].body, "\"p_limit\":200}"));
  reply(req++, 200, rows);
  assert(strstr(requests[req].url, "limit=200&offset=0") && strstr(requests[req].body, "\"p_limit\":2001}"));
  reply(req++, 200, rows);
  assert(strstr(requests[req].url, "limit=200&offset=200"));
  reply(req++, 200, "[]");
  assert(strstr(requests[req].url, "sync_pull_watched_items"));
  reply(req++, 503, "[]"); /* stop the fixture after proving the bounded follow-up read */
  assert(req == count);
  NvSyncStatus sync = nv_sync_status();
  assert(!sync.busy && !sync.last && sync.error == NV_SYNC_ERROR_READ);
  free(rows);
  playback_sync();
  nv_logout();
}

int main(int argc, char **argv) {
  assert(argc == 2 || argc == 3);
  assert(!setenv("SB_NV_URL", "https://account.invalid", 1));
  assert(!setenv("SB_NV_KEY", "k", 1));
  unsetenv("SB_NV_URL2");
  store_init(argv[1]);
  if (argc == 3) {
    if (!strcmp(argv[2], "save"))
      save_kept_profiles();
    else {
      assert(!strcmp(argv[2], "restart"));
      profile_locks();
      profile_credentials();
      puts("saved profile restart, lock checks and profile credentials passed");
    }
    return 0;
  }
  logout(1, "4102444800"); /* Settings sign-out with a selected profile */
  logout(0, "0"); /* Back from the sign-in profile chooser, even when the token needs renewal */
  late_refresh(0);
  late_refresh(1);
  renewal_across_services();
  renewal_refused();
  pin_replies();
  abandoned_login(0);
  abandoned_login(1);
  qr_random_failure();
  full_progress_snapshot();
  puts("account session and profile tests passed");
}
