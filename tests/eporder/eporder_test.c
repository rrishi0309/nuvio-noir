#include "core/eporder.h"
#include "core/json.h"
#include "core/stprof.h"
#include "core/store.h"
#include "core/tmdb.h"
#include <assert.h>
#include <stdio.h>

static const char *series = "tt1234567", *other = "tt7654321";
static int groupState = TMDB_OFF;
static cJSON *groups;

void plat_thread_background(int nice) {
  (void)nice;
}
int tmdb_episode_group_id(const char *id) {
  return id && !strcmp(id, "dvd-id");
}
int tmdb_episode_group(const char *imdb, const char *group, const cJSON **out) {
  assert(!strcmp(imdb, series));
  assert(!strcmp(group, "dvd-id"));
  *out = groupState == TMDB_READY ? groups : NULL;
  return groupState;
}

static cJSON *fixture_videos(void) {
  cJSON *videos = cJSON_Parse(
      "[{\"id\":\"special\",\"season\":0,\"episode\":1,\"released\":\"2019-01-02\"},"
      "{\"id\":\"three\",\"season\":2,\"episode\":7,\"firstAired\":\"2021-01-02T20:45:00-08:00\"},"
      "{\"id\":\"one\",\"season\":1,\"episode\":1,\"title\":\"Original title\",\"released\":\"2021-01-03\"},"
      "{\"id\":\"two\",\"season\":1,\"episode\":2,\"firstAired\":\"2021-01-02T10:00:00Z\"},"
      "{\"id\":\"bad-date\",\"season\":2,\"episode\":8,\"released\":\"2020-02-30\"},"
      "{\"id\":\"missing-date\",\"season\":3,\"episode\":1,\"released\":\"2020-01-01bad\"},"
      "{\"id\":\"split-A\",\"season\":5,\"number\":2},"
      "{\"id\":\"split-B\",\"season\":5,\"episode\":2},"
      "{\"id\":\"unknown-season\",\"number\":9,\"released\":\"2021-00-01\"},"
      "{\"id\":\"invalid-coordinate\",\"season\":1,\"episode\":0.5},"
      "{\"id\":\"bad-clock\",\"released\":\"2020-01-01T12:34:\"}]");
  assert(videos);
  return videos;
}
static cJSON *fixture_groups(void) {
  cJSON *value = cJSON_Parse(
      "[{\"order\":3,\"episodes\":[{\"season_number\":1,\"episode_number\":1,\"order\":0},"
      "{\"season_number\":1,\"episode_number\":2,\"order\":2}]},"
      "{\"order\":0,\"episodes\":[{\"season_number\":1,\"episode_number\":2,\"order\":2},"
      "{\"season_number\":42,\"episode_number\":7,\"order\":1},"
      "{\"season_number\":5,\"episode_number\":2,\"order\":0},"
      "{\"season_number\":2,\"episode_number\":7,\"order\":0},"
      "{\"season_number\":0,\"episode_number\":1,\"order\":0},"
      "{\"season_number\":2,\"episode_number\":8,\"order\":-4},"
      "{\"season_number\":2,\"episode_number\":8,\"order\":0.5}]},"
      "{\"order\":-1,\"episodes\":[{\"season_number\":2,\"episode_number\":8,\"order\":1}]}]");
  assert(value);
  return value;
}
static void verify(EpisodeOrder order, cJSON *videos, int matched, const char **ids) {
  assert(order.count == cJSON_GetArraySize(videos));
  assert(order.regular == order.count - 1);
  assert(order.matched == matched);
  for (int i = 0; i < order.count; i++) {
    const cJSON *v = order.videos[i], *original;
    assert(!strcmp(js_str(v, "id", ""), ids[i]));
    int occurrences = 0;
    cJSON_ArrayForEach(original, videos)
      occurrences += v == original;
    assert(occurrences == 1);
    for (int j = 0; j < i; j++)
      assert(order.videos[j] != v);
  }
  assert(!strcmp(js_str(cJSON_GetArrayItem(videos, 2), "title", ""), "Original title"));
  free(order.videos);
}
static void ordering(void) {
  cJSON *videos = fixture_videos();
  groups = fixture_groups();
  const char *air[] = { "two", "three", "one", "bad-clock", "unknown-season", "invalid-coordinate",
                        "bad-date", "missing-date", "split-A", "split-B", "special" };
  const char *dvd[] = { "three", "two", "one", "bad-clock", "unknown-season", "invalid-coordinate",
                        "bad-date", "missing-date", "split-A", "split-B", "special" };
  verify(eporder_arrange(videos, NULL), videos, 3, air);
  verify(eporder_arrange(videos, groups), videos, 3, dvd);

  int pending = 0;
  assert(!eporder_resolve(series, videos, "", &pending).videos && !pending);
  assert(!eporder_resolve(series, videos, "g../../bad", &pending).videos && !pending);
  const cJSON *next = cJSON_GetArrayItem(videos, 3);
  assert(!eporder_next(series, videos, "one", &next) && next == cJSON_GetArrayItem(videos, 3));
  assert(eporder_save(series, "gdvd-id"));
  groupState = TMDB_PENDING;
  assert(!eporder_resolve(series, videos, "gdvd-id", &pending).videos && pending);
  assert(eporder_next(series, videos, "one", &next) == EPORDER_NEXT_PENDING && next == cJSON_GetArrayItem(videos, 3));
  groupState = TMDB_NONE;
  assert(!eporder_next(series, videos, "one", &next) && next == cJSON_GetArrayItem(videos, 3));
  assert(!eporder_resolve(series, videos, "gdvd-id", &pending).videos && !pending);
  groupState = TMDB_READY;
  assert(eporder_next(series, videos, "three", &next) && next == cJSON_GetArrayItem(videos, 3));
  assert(eporder_next(series, videos, "one", &next) == EPORDER_NEXT_ORDERED && !next);
  assert(eporder_next(series, videos, "bad-clock", &next) && !strcmp(js_str(next, "id", ""), "unknown-season"));
  assert(eporder_next(series, videos, "split-B", &next) && !next);
  assert(eporder_next(series, videos, "special", &next) && !next);
  assert(!eporder_next(series, videos, "not-in-meta", &next) && !next);
  cJSON_Delete(groups);
  groups = cJSON_Parse("[{\"order\":0,\"episodes\":[]}]");
  assert(!eporder_resolve(series, videos, "gdvd-id", &pending).videos && !pending);
  cJSON_Delete(groups);
  groups = NULL;
  cJSON_Delete(videos);

  videos = cJSON_Parse("[{\"released\":\"2021-09-08\"},{\"id\":\"bad\",\"released\":\"2023-02-29\"}]");
  assert(!eporder_arrange(videos, NULL).videos);
  cJSON_Delete(videos);
}

int main(int argc, char **argv) {
  assert(argc == 3);
  store_init(argv[1]);
  if (!strcmp(argv[2], "seed")) {
    ordering();
    assert(!eporder_save(series, "unknown-order"));
    assert(!strcmp(eporder_saved(series), "gdvd-id"));
    assert(eporder_save(other, EPORDER_AIR));
    store_set_node("user", cJSON_Parse("{\"_id\":\"eporder-fixture\"}"));
    int child = sp_add("Child", "Adult");
    assert(child > SP_MAIN);
    sp_select(child);
    assert(!*eporder_saved(series) && !*eporder_saved(other));
    assert(eporder_save(series, EPORDER_AIR));
    sp_select(SP_MAIN);
    assert(!strcmp(eporder_saved(series), "gdvd-id") && !strcmp(eporder_saved(other), EPORDER_AIR));
    assert(eporder_save(other, "") && !*eporder_saved(other));
    assert(store_flush());
  } else {
    assert(!strcmp(eporder_saved(series), "gdvd-id") && !*eporder_saved(other));
    sp_select(SP_MAIN + 1);
    assert(!strcmp(eporder_saved(series), EPORDER_AIR));
    assert(eporder_save(series, "") && !*eporder_saved(series));
    sp_select(SP_MAIN);
    assert(!strcmp(eporder_saved(series), "gdvd-id"));
    puts("Episode ordering and profiles passed");
  }
  return 0;
}
