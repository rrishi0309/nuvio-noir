/* The original-language lookup (core/audiolang.c) with the store, TMDB and the ids' maps stood in for: which title an id
   is asked for, and that an anime id (Kitsu, MAL) is asked for only through the IMDb id its details gave. */
#include "core/anime_map.h"
#include "core/anime_addon.h"
#include "core/app.h"
#include "core/audiolang.h"
#include "core/net.h"
#include "core/nuvio.h"
#include "core/store.h"
#include "core/stprof.h"
#include "core/stremio.h"
#include "core/subs.h"
#include "core/tmdb.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c)                                                  \
  do {                                                            \
    if (!(c)) {                                                   \
      fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c);       \
      fails++;                                                    \
    }                                                             \
  } while (0)

/* ---- the stand-ins ---- */
static cJSON *root;
static unsigned scope = 1;
static int profile = 1;
static char lastPath[128];
static int asked;
static NetCb pendCb;
static void *pendUd;
static NetCb metaCb;
static void *metaUd;
static char metaKey[256], diskKey[256], diskBody[256];
unsigned store_stream_scope(void) {
  return scope;
}
const char *store_get(const char *key, const char *def) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(root, key);
  return cJSON_IsString(v) ? v->valuestring : def;
}
cJSON *store_node(const char *key) {
  return cJSON_GetObjectItemCaseSensitive(root, key);
}
int store_set_node(const char *key, cJSON *node) {
  if (cJSON_GetObjectItemCaseSensitive(root, key) == node)
    return 1;
  cJSON_DeleteItemFromObjectCaseSensitive(root, key);
  cJSON_AddItemToObject(root, key, node);
  return 1;
}
int sp_current(void) {
  return profile;
}
void sp_scope(int profile, char *out, size_t cap) {
  snprintf(out, cap, "profile-%d", profile);
}
int nv_profile_current(void) {
  return 0;
}
void nv_scope(int profile, char *out, size_t cap) {
  snprintf(out, cap, "nuvio-%d", profile);
}
cJSON *anime_addons_merge(cJSON *addons) {
  return addons;
}
int anime_addon_is_local(const cJSON *addon) {
  return 0;
}
int cache_known(const char *key, long age) {
  return !strcmp(key, diskKey);
}
int cache_file(const char *key, long age, char *path, size_t cap) {
  snprintf(metaKey, sizeof metaKey, "%s", key);
  if (!cache_known(key, age))
    return 0;
  snprintf(path, cap, "%s", key);
  return 1;
}
void cache_write(const char *key, const unsigned char *data, size_t len) {
  snprintf(diskKey, sizeof diskKey, "%s", key);
  snprintf(diskBody, sizeof diskBody, "%.*s", (int)len, (const char *)data);
}
unsigned net_file(const char *path, NetCb cb, void *ud) {
  CHECK(!strcmp(path, diskKey));
  metaCb = cb;
  metaUd = ud;
  return 1;
}
unsigned net_addon_get(const char *url, int timeout, int bg, size_t max, NetCb cb, void *ud) {
  CHECK(!strncmp(url, "https://fixture.invalid/meta/series/", 36));
  metaCb = cb;
  metaUd = ud;
  return 1;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *json) {
  cJSON_Delete(json);
}
double app_now(void) {
  return 1000;
}
const char *anime_map_imdb(int alid) {
  return alid == 16498 ? "tt2560140" : NULL;
}
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  snprintf(lastPath, sizeof lastPath, "%s", path);
  asked++;
  pendCb = cb;
  pendUd = ud;
  return 1;
}
static void answer(const char *json) {
  NetCb cb = pendCb;
  pendCb = NULL;
  cb(200, (const unsigned char *)json, strlen(json), pendUd);
}
static void set_setting(const char *k, const char *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(root, k);
  cJSON_AddStringToObject(root, k, v);
}

static void finish_meta(const char *json) {
  CHECK(metaCb != NULL);
  if (metaCb) {
    NetCb cb = metaCb;
    metaCb = NULL;
    cb(200, (const unsigned char *)json, strlen(json), metaUd);
  }
}
static void got_meta(cJSON *m, void *ud) {
  int *result = ud;
  *result = m != NULL;
}
static void test_metadata(void) {
  const char *id = "mal:123";
  const char *meta = "{\"cacheMaxAge\":60,\"meta\":{\"id\":\"kitsu:789\",\"imdb_id\":\"tt2560140\"}}";
  store_set_node("addons", cJSON_Parse(
      "[{\"transportUrl\":\"https://fixture.invalid/manifest.json\","
      "\"manifest\":{\"id\":\"test\",\"resources\":[\"meta\"],\"types\":[\"series\"]}}]"));

  int result = -1;
  sb_meta("series", id, got_meta, &result);
  char firstKey[256];
  snprintf(firstKey, sizeof firstKey, "%s", metaKey);
  finish_meta(meta);
  CHECK(result == 1);
  CHECK(!strcmp(audiolang_original("series", "mal:123:1"), "jpn"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:789:1"), "jpn"));
  CHECK(!strcmp(firstKey, diskKey));

  scope++;
  profile = 2;
  CHECK(sb_meta_cached("series", id) == NULL);
  CHECK(!strcmp(audiolang_original("series", id), "-"));
  result = -1;
  sb_meta("series", id, got_meta, &result);
  CHECK(result == -1 && strcmp(metaKey, firstKey));
  scope++;
  profile = 3;
  finish_meta(meta);
  CHECK(result == 0 && !strcmp(firstKey, diskKey));
  CHECK(!strcmp(audiolang_original("series", id), "-"));

  /* Returning to a profile can re-learn its alias from its own disk cache. */
  scope++;
  profile = 1;
  result = -1;
  sb_meta("series", id, got_meta, &result);
  CHECK(result == -1 && !strcmp(metaKey, firstKey));
  finish_meta(diskBody);
  CHECK(result == 1);
  CHECK(!strcmp(audiolang_original("series", "mal:123:1"), "jpn"));
  CHECK(metaCb == NULL);
  /* An addon can identify the original language without supplying an IMDb ID.
     Do not infer it from the translated title or the dubbed language. */
  set_setting("forceOrigAudio", "true");
  int prior = asked;
  char primary[4], fallback[4];
  sb_meta("series", "kitsu:900", got_meta, &result);
  finish_meta("{\"meta\":{\"id\":\"kitsu:900\",\"language\":\"en\",\"original_language\":\"ja\"}}");
  audiolang_for("series", "kitsu:900:2", primary, fallback);
  CHECK(!strcmp(primary, "jpn") && !strcmp(fallback, "eng") && asked == prior);
  scope++;
  audiolang_for("series", "kitsu:900:2", primary, fallback);
  CHECK(!strcmp(primary, "eng") && !fallback[0]);
}

int main(void) {
  root = cJSON_CreateObject();
  char pri[4], fb[4];
  CHECK(audiolang_auto() && audiolang_force());
  audiolang_for("movie", "tt100", pri, fb);
  CHECK(asked == 1 && !strcmp(pri, "eng"));
  CHECK(audiolang_pending("movie", "tt100") && !audiolang_pending("series", "tt101"));
  if (pendCb)
    answer("{\"movie_results\":[{\"original_language\":\"ko\"}]}");
  audiolang_for("movie", "tt100", pri, fb);
  CHECK(!audiolang_pending("movie", "tt100") && !strcmp(pri, "kor") && !strcmp(fb, "eng"));
  set_setting("defaultAudioTrack", "spa");
  audiolang_for("movie", "tt100", pri, fb);
  CHECK(!strcmp(pri, "kor") && !strcmp(fb, "spa"));
  set_setting("defaultAudioTrack", "eng");
  audiolang_for("series", "tt101:1:1", pri, fb);
  if (pendCb)
    answer("{\"tv_results\":[{\"original_language\":\"is\"}]}");
  audiolang_for("series", "tt101:1:2", pri, fb);
  CHECK(!strcmp(pri, "ice") && !strcmp(fb, "eng"));
  asked = 0;
  audiolang_prefetch("tv", "tt999");
  audiolang_for("tv", "tt999", pri, fb);
  CHECK(!asked && !strcmp(pri, "eng"));

  /* an IMDb id is asked for as it is, an episode's id cut to the title's */
  CHECK(!strcmp(audiolang_original("series", "tt0944947:1:2"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt0944947?external_source=imdb_id"));
  answer("{\"tv_results\":[{\"original_language\":\"en\"}]}");
  CHECK(!strcmp(audiolang_original("series", "tt0944947"), "eng"));

  /* a Kitsu or MAL id has no lookup, whatever its type, while its details have not said which IMDb title it is */
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), "-"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:1"), "-"));
  CHECK(!strcmp(audiolang_original("series", "mal:16498"), "-"));
  CHECK(asked == 0);
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "eng") && !fb[0]);

  /* the details of the title say it: the title and its episodes are asked for through the IMDb id */
  audiolang_alias("kitsu:7442", "tt2560140");
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt2560140?external_source=imdb_id"));
  answer("{\"tv_results\":[{\"original_language\":\"ja\"}]}");
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442"), "jpn"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:25"), "jpn"));
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "jpn") && !strcmp(fb, "eng"));
  audiolang_for("anime", "tt2560140:1:2", pri, fb);
  CHECK(!strcmp(pri, "jpn") && !strcmp(fb, "eng"));
  set_setting("enableDefaultAudioTrack", "false");
  audiolang_for("series", "tt2560140:1:2", pri, fb);
  CHECK(!*pri && !*fb);
  set_setting("enableDefaultAudioTrack", "true");
  CHECK(asked == 1); /* (kept: no second request) */

  /* another title whose id only starts the same way is not that title */
  CHECK(!strcmp(audiolang_original("series", "kitsu:74421"), "-"));
  CHECK(!strcmp(audiolang_original("series", "kitsu:744"), "-"));
  CHECK(!strcmp(audiolang_original("series", "mal:7442"), "-"));
  audiolang_alias("mal:16498", "tt2560140");
  CHECK(!strcmp(audiolang_original("series", "mal:16498:3"), "jpn"));
  audiolang_alias("custom:collection", "tt0944947");
  audiolang_alias("custom:collection:title", "tt2560140");
  CHECK(!strcmp(audiolang_original("series", "custom:collection:title:1:2"), "jpn"));
  CHECK(!strcmp(audiolang_original("series", "custom:collection:1:2"), "eng"));

  unsigned version = audiolang_version();
  audiolang_alias("mal:16498", "tt2560140");
  CHECK(audiolang_version() == version);
  scope++;
  CHECK(audiolang_version() != version);
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:25"), "-"));
  CHECK(!strcmp(audiolang_original("series", "mal:16498:3"), "-"));
  CHECK(!strcmp(audiolang_original("series", "tt2560140"), "jpn"));
  audiolang_alias("kitsu:7442", "tt0944947");
  CHECK(!strcmp(audiolang_original("series", "kitsu:7442:25"), "eng"));
  CHECK(asked == 1);

  /* ids that are not an IMDb title's (nothing, a word, digits only) are not taken, nor one that names itself an IMDb id */
  audiolang_alias("kitsu:1", "");
  audiolang_alias("kitsu:1", "nm123");
  audiolang_alias("kitsu:1", "tt");
  audiolang_alias("kitsu:1", "tt12x");
  audiolang_alias("kitsu:1", "tt12:1");
  audiolang_alias("", "tt1");
  audiolang_alias("tt5", "tt6");
  audiolang_alias("tmdb:5", "tt6");
  audiolang_alias("anilist:16498", "tt6");
  CHECK(!strcmp(audiolang_original("series", "kitsu:1"), "-"));
  CHECK(!strcmp(audiolang_original("series", "tt5"), "")); /* (its own id: asked as ever) */
  CHECK(!strcmp(lastPath, "/find/tt5?external_source=imdb_id"));
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "anilist:16498"), "jpn")); /* (through the AniList map, not the alias) */
  CHECK(asked == 0);

  /* the table keeps the last 32: the oldest goes, a repeated id is changed in place */
  char id[32], im[32];
  for (int i = 0; i < 40; i++) {
    snprintf(id, sizeof id, "kitsu:%d", 1000 + i);
    snprintf(im, sizeof im, "tt%d", 9000 + i);
    audiolang_alias(id, im);
  }
  CHECK(!strcmp(audiolang_original("series", "kitsu:1000"), "-")); /* gone */
  asked = 0;
  CHECK(!strcmp(audiolang_original("series", "kitsu:1039"), ""));
  CHECK(asked == 1 && !strcmp(lastPath, "/find/tt9039?external_source=imdb_id"));
  audiolang_alias("kitsu:1039", "tt777");
  answer("{\"tv_results\":[{\"original_language\":\"ko\"}]}");
  CHECK(!strcmp(audiolang_original("series", "kitsu:1039"), "")); /* the IMDb id changed: asked for again */
  CHECK(!strcmp(lastPath, "/find/tt777?external_source=imdb_id"));

  /* Force original language off: nothing is asked, the default stands */
  set_setting("forceOrigAudio", "false");
  asked = 0;
  audiolang_prefetch("series", "kitsu:1038");
  CHECK(asked == 0);
  audiolang_alias("kitsu:7442", "tt2560140");
  audiolang_for("series", "kitsu:7442:1", pri, fb);
  CHECK(!strcmp(pri, "eng") && !fb[0]);

  test_metadata();
  cJSON_Delete(root);
  if (fails) {
    fprintf(stderr, "%d FAILED\n", fails);
    return 1;
  }
  printf("audiolang: ok\n");
  return 0;
}
