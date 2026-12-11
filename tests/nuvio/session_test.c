/* Drive the production account code against an in-memory transport. */
#include "core/net.h"
#include "core/nuvio.h"
#include "core/nuvio_merge.h"
#include "core/store.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_REQUESTS 64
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
unsigned lib_version(void) { return 0; }
cJSON *lib_all(void) { return store_branch("lib", 0); }
void recs_account_changed(void) {}
const char *plat_device_name(void) { return "fixture"; }
void plat_thread_background(int nice) { (void)nice; }
#include <SDL2/SDL.h>
Uint64 SDL_GetPerformanceFrequency(void) { return 1000; }
static Uint64 ticks;
Uint64 SDL_GetPerformanceCounter(void) { return ticks; }
Uint32 SDL_GetTicks(void) { return 0; }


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

static void save_kept_profiles(void) {
  store_set("nvAccess", "tv-session");
  store_set("nvRefresh", "tv-refresh");
  store_set("nvExp", "4102444800");
  store_set("nvOwner", "test");
  store_set("nvProfile", "1");
  assert(store_set_node("nvProfiles", cJSON_Parse("[{\"i\":1,\"name\":\"Viewer\",\"pin\":false,\"pinVerified\":true},"
                                                   "{\"i\":2,\"name\":\"Locked\",\"pin\":true,\"pinVerified\":true}]")));
  store_flush();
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
  nv_pull_profiles(done, &ok);
  reply(req, 200, "[{\"profile_index\":1,\"pin_enabled\":true}]");
  assert(nv_profiles_loading() && !nv_profile_can_open(nv_profile_current())); /* re-gate before the roster */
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
      puts("saved profile restart, delayed lock and failed lock checks passed");
    }
    return 0;
  }
  logout(1, "4102444800"); /* Settings sign-out with a selected profile */
  logout(0, "0"); /* Back from the sign-in profile chooser, even when the token needs renewal */
  late_refresh(0);
  late_refresh(1);
  pin_replies();
  abandoned_login(0);
  abandoned_login(1);
  qr_random_failure();
  full_progress_snapshot();
  puts("account session and profile tests passed");
}
