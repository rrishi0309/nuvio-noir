#include "core/guide_ai.h"
#include "core/json.h"
#include "core/store.h"
#include "core/tmdb.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static cJSON *profile;
static int posts, characters, failSave, cleanup, failedCopy, account, cleared;
int acct_is_nuvio(void) { return account; }
int nv_profile_current(void) { return 2; }
int sp_current(void) { return 3; }
void nv_scope(int id, char *name, size_t cap) { snprintf(name, cap, "nv-x-p%d", id); }
void sp_scope(int id, char *name, size_t cap) { snprintf(name, cap, "sp-x-p%d", id); }
int store_scope_remove(const char *scope, const char *key, int owner) {
  assert(owner == (!strcmp(scope, "stremio") ? 3 : 0));
  assert(!strcmp(key, "episodeGuide"));
  if (account)
    assert(!strcmp(scope, "nv-x-p2"));
  else
    assert(!strcmp(scope, "sp-x-p3") || !strcmp(scope, "stremio"));
  cleared++;
  return !failedCopy;
}
#define TEST_KEY "fixture_only_abcdef0123456789"
cJSON *store_node(const char *key) {
  assert(!strcmp(key, "episodeGuide"));
  return profile;
}
void store_remove(const char *key) {
  cJSON_Delete(store_node(key));
  profile = NULL;
}
int store_set_node(const char *key, cJSON *node) {
  if (node != profile)
    store_remove(key);
  profile = node;
  return 1;
}
int store_flush(void) { return !failSave; }
int store_forget_copies(void) { cleanup++; return 1; }
int sb_video_unreleased(const cJSON *v) { return js_bool(v, "future", 0); }
const char *i18n_lang(void) { return "pt-BR"; }
const char *T(const char *s) { return s; }
unsigned net_account(const char *url, const char *headers, const char *json, int timeout, NetCb cb, void *ud) {
  (void)cb;
  (void)ud;
  assert(!strcmp(url, "https://generativelanguage.googleapis.com/v1beta/models/gemini-3.5-flash-lite:generateContent"));
  assert(!strcmp(headers, "x-goog-api-key: " TEST_KEY));
  assert(!strstr(json, TEST_KEY) && !strstr(json, "PRIVATE") && !strstr(json, "FORBIDDEN") && timeout > 0);
  cJSON *j = cJSON_Parse(json);
  const cJSON *prompt = cJSON_GetArrayItem(js_arr(js_obj(j, "systemInstruction"), "parts"), 0);
  const char *instruction = js_str(prompt, "text", "");
  assert(strstr(instruction, "pt-BR") && strstr(instruction, "future episodes"));
  assert(!!strstr(instruction, "characters") == characters);
  const cJSON *u = cJSON_GetArrayItem(js_arr(j, "contents"), 0);
  const char *data = js_str(cJSON_GetArrayItem(js_arr(u, "parts"), 0), "text", "");
  assert(!strcmp(data, "First.\n\nSecond.\n\nLast \"quoted\"."));
  cJSON_Delete(j);
  return ++posts;
}
static void check_response(const char *json, const char *expected) {
  cJSON *j = cJSON_Parse(json);
  assert(j);
  const char *r = guide_answer(j);
  assert(expected ? r && !strcmp(r, expected) : !r);
  cJSON_Delete(j);
}
static void ai(void) {
  cJSON *v = cJSON_Parse("["
      "{\"season\":2,\"episode\":3,\"overview\":\"FORBIDDEN later episode\"},"
      "{\"season\":2,\"episode\":2,\"overview\":\"Last \\\"quoted\\\".\",\"id\":\"PRIVATE\",\"url\":\"https://PRIVATE\"},"
      "{\"season\":1,\"episode\":9,\"description\":\"First.\"},"
      "{\"season\":1,\"episode\":8,\"overview\":\"FORBIDDEN too old\"},"
      "{\"season\":2,\"number\":1,\"overview\":\"Second.\"},"
      "{\"season\":0,\"episode\":1,\"overview\":\"FORBIDDEN specials\"},"
      "{\"season\":1,\"episode\":10,\"overview\":\"FORBIDDEN unwatched\"},"
      "{\"season\":1,\"episode\":11,\"overview\":\"FORBIDDEN unreleased\",\"future\":true},"
      "{\"season\":1,\"episode\":12,\"overview\":\"https://PRIVATE/token\"},"
      "{\"season\":1,\"episode\":13,\"overview\":\"PRIVATE@example.org\"},"
      "{\"season\":1,\"episode\":14,\"overview\":\"PRIVATE.example.org\"}]");
  assert(v);
  const cJSON *selected = cJSON_GetArrayItem(v, 1);
  int seen[] = { 1,0,1,1,1,1,0,1,1,1,1 };
  GuideContext g;
  guide_context(&g, v, seen, selected);
  assert(g.count == 3 && g.source[0].episode == 1 && g.source[0].season == 2);
  guide_context(&g, v, NULL, selected);
  assert(!g.count);
  guide_context(&g, v, seen, cJSON_GetArrayItem(v, 5));
  assert(!g.count);
  seen[1] = 1;
  guide_context(&g, v, seen, selected);
  cJSON_Delete(v);
  assert(g.count == 3 && g.source[0].episode == 2);
  assert(!guide_enabled() && !guide_consent(1) && !guide_request(&g, GUIDE_RECAP, NULL, NULL));
  assert(!guide_save_key(TEST_KEY "\r\nInjected: x") && !guide_save_key("short"));
  assert(guide_save_key(TEST_KEY) && guide_has_key() && !guide_enabled());
  assert(!cleanup && !cleared); /* Adding the first key leaves recovery snapshots alone. */
  assert(guide_save_key(TEST_KEY "2") && cleanup == 1 && cleared == 2);
  assert(guide_save_key(TEST_KEY));
  assert(!guide_request(&g, GUIDE_RECAP, NULL, NULL));
  failSave = 1;
  assert(!guide_consent(1) && !guide_enabled());
  failSave = 0;
  assert(guide_consent(1) && guide_enabled() && !posts);
  assert(guide_request(&g, GUIDE_RECAP, NULL, NULL) == 1);
  characters = 1;
  assert(guide_request(&g, GUIDE_PEOPLE, NULL, NULL) == 2);
  cJSON *previous = profile;
  profile = NULL;
  assert(!guide_request(&g, GUIDE_RECAP, NULL, NULL));
  profile = previous;
  assert(guide_consent(0) && !guide_enabled() && guide_has_key());
  assert(!guide_request(&g, GUIDE_RECAP, NULL, NULL));
  assert(guide_consent(1));
  strcpy(g.source[0].overview, TEST_KEY);
  assert(!guide_request(&g, GUIDE_RECAP, NULL, NULL));
  assert(posts == 2);
  check_response("{\"error\":{\"message\":\"PRIVATE\"}}", NULL);
  check_response("{\"candidates\":[{\"finishReason\":\"SAFETY\",\"content\":{\"parts\":[{\"text\":\"blocked\"}]}}]}", NULL);
  check_response("{\"candidates\":[{\"finishReason\":\"STOP\",\"content\":{\"parts\":[{\"text\":\""
                 TEST_KEY "\"}]}}]}", NULL);
  check_response("{\"candidates\":[{\"finishReason\":\"STOP\",\"content\":{\"parts\":["
                 "{\"text\":\"thought\",\"thought\":true},{\"text\":\"ok\"}]}}]}", "ok");
  cleared = cleanup = 0;
  assert(guide_clear() && !profile && !guide_has_key() && !guide_enabled() && cleanup == 1 && cleared == 2);
  account = 1;
  assert(guide_save_key(TEST_KEY) && guide_consent(1));
  failedCopy = 1;
  assert(!guide_clear() && !guide_enabled());
  failedCopy = 0;
  assert(guide_clear() && cleared == 4);
}

static NetCb pending;
static void *data;
static unsigned gen = 1;
static int haveKey;
static double now;
static char path[128];
double app_now(void) { return now; }
int tmdb_has_key(void) { return haveKey; }
unsigned tmdb_generation(void) { return gen; }
cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }
unsigned tmdb_request(const char *p, NetCb cb, void *ud) {
  assert(!pending);
  pending = cb;
  data = ud;
  snprintf(path, sizeof path, "%s", p);
  return 1;
}
static void reply(int status, const char *s) {
  NetCb cb = pending;
  pending = NULL;
  assert(cb);
  cb(status, (const unsigned char *)s, strlen(s), data);
}
static void keywords(const char *id, const char *json, int flags) {
  assert(tmdb_stingers(id) == -1 && pending);
  reply(200, "{\"movie_results\":[{\"id\":12}]}");
  assert(!strcmp(path, "/movie/12/keywords"));
  reply(200, json);
  assert(tmdb_stingers(id) == flags && !pending);
  assert(!!*tmdb_stinger_label(flags) == (flags > 0));
}
static void stingers(void) {
  assert(tmdb_stingers("tt12345") == -1 && !pending);
  haveKey = 1;
  assert(tmdb_stingers("tt12345?PRIVATE") == -1 && !pending);
  assert(tmdb_stingers("tt12345") == -1 && tmdb_stingers("tt12345") == -1);
  assert(!strcmp(path, "/find/tt12345?external_source=imdb_id"));
  reply(503, "{}");
  assert(tmdb_stingers("tt12345") == -1 && !pending);
  now += 301;
  keywords("tt12345", "{\"keywords\":[{\"id\":179431}]}", TMDB_STINGER_MID);
  keywords("tt12346", "{\"keywords\":[{\"id\":179430}]}", TMDB_STINGER_POST);
  keywords("tt12347", "{\"keywords\":[{\"name\":\"AfterCreditsStinger\"},{\"name\":\"duringcreditsstinger\"}]}", 3);
  keywords("tt12348", "{\"keywords\":[{\"id\":45}]}", TMDB_STINGER_NONE);
  keywords("tt12349", "{\"keywords\":[]}", TMDB_STINGER_NONE);
  keywords("tt12350", "{}", TMDB_STINGER_UNKNOWN);
  keywords("tt12351", "{\"keywords\":[{}]}", TMDB_STINGER_UNKNOWN);
  keywords("tt12352", "{\"id\":13,\"keywords\":[{\"id\":179430}]}", TMDB_STINGER_UNKNOWN);
  assert(tmdb_stingers("tt12353") == -1);
  gen++;
  reply(200, "{\"movie_results\":[{\"id\":12}]}");
  assert(!pending);
  keywords("tt12345", "{\"keywords\":[]}", TMDB_STINGER_NONE);
}
int main(void) {
  ai();
  stingers();
  puts("Episode guide and credit scene tests passed");
  return 0;
}
