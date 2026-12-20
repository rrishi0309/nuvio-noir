#include "core/tvmix.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned random_zero(void) { return 0; }

static cJSON *parse(const char *text) {
  cJSON *node = cJSON_Parse(text);
  assert(node);
  return node;
}

int main(void) {
  cJSON *settings = parse("[{\"type\":\"movie\",\"id\":\"movie\",\"mode\":\"shuffle\"},"
                          "{\"type\":\"series\",\"id\":\"tt1\",\"mode\":\"sequential\"},"
                          "{\"type\":\"series\",\"id\":\"tt1\",\"mode\":\"shuffle\"},"
                          "{\"type\":\"series\",\"id\":\"invalid\",\"mode\":\"off\"},"
                          "{\"type\":\"anime\",\"id\":\"anime:1\",\"mode\":\"shuffle\"}]");
  TvMixTitle titles[TVMIX_TITLES];
  assert(tvmix_read(settings, titles) == 2);
  assert(titles[0].mode == TVMIX_SEQUENTIAL && titles[1].mode == TVMIX_SHUFFLE);
  cJSON *written = tvmix_write(titles, 2);
  assert(written && tvmix_read(written, titles) == 2);
  assert(!strcmp(titles[0].id, "tt1") && !strcmp(titles[1].id, "anime:1"));
  cJSON_Delete(settings);
  cJSON_Delete(written);

  cJSON *series = parse("{\"type\":\"series\",\"state\":{\"nvEps\":[\"1:2\"],"
                        "\"video_id\":\"tt1:1:4\",\"timeOffset\":98,\"duration\":100}}");
  cJSON *anime = parse("{\"type\":\"anime\",\"state\":{"
                       "\"watchedEpisodes\":[\"anime:1:1\",\"shared-id\",\"anime:1:future\"]}}");
  cJSON *videos = parse("[{\"id\":\"tt1:0:1\",\"season\":0},{\"id\":\"tt1:1:1\",\"season\":1,\"episode\":1},"
                        "{\"id\":\"tt1:1:2\",\"season\":1,\"episode\":2},"
                        "{\"id\":\"tt1:1:3\",\"name\":\"TBA\"},{\"id\":\"tt1:1:4\"},"
                        "{\"id\":\"tt1:1:5\",\"released\":\"1970-01-01\",\"firstAired\":\"2099-01-01\"},"
                        "{\"id\":\"tt1\",\"name\":\"Series container\"},{\"id\":\"shared-id\"},"
                        "{\"id\":\"tt1:1:1\"},{\"id\":\"tt1:1:6\"}]");
  cJSON *anime_videos = parse("[{\"id\":\"anime:1:1\"},{\"id\":\"anime:1:2\"},{\"id\":\"shared-id\"},"
                              "{\"id\":\"anime:1:future\",\"released\":\"2099-01-01\"}]");
  const time_t now = 1735689600;
  TvMixPool pools[TVMIX_TITLES];
  tvmix_collect(&pools[0], &titles[0], series, videos, now, random_zero);
  tvmix_collect(&pools[1], &titles[1], anime, anime_videos, now, random_zero);
  assert(pools[0].count == 3 && pools[1].count == 2);
  assert(!strcmp(pools[0].videos[0].vid, "tt1:1:1"));
  assert(!strcmp(pools[0].videos[1].vid, "shared-id"));
  assert(!strcmp(pools[0].videos[2].vid, "tt1:1:6"));
  assert(!strcmp(pools[1].videos[0].vid, "shared-id"));
  assert(!strcmp(pools[1].videos[1].vid, "anime:1:1"));
  assert(!tvmix_still_eligible(&titles[0], series, videos, "tt1:1:2", now));
  assert(!tvmix_still_eligible(&titles[1], anime, anime_videos, "anime:1:future", now));
  assert(tvmix_still_eligible(&titles[1], anime, anime_videos, "anime:1:1", now));
  assert(!tvmix_still_eligible(&titles[1], anime, anime_videos, "anime:1:2", now));
  TvMixQueue queue;
  tvmix_interleave(&queue, titles, pools, 2);
  assert(queue.count == 4);
  assert(queue.entries[0].title == 0 && !strcmp(queue.entries[0].video.vid, "tt1:1:1"));
  assert(queue.entries[1].title == 1 && !strcmp(queue.entries[1].video.vid, "shared-id"));
  assert(queue.entries[2].title == 0 && !strcmp(queue.entries[2].video.vid, "tt1:1:6"));
  assert(queue.entries[3].title == 1 && !strcmp(queue.entries[3].video.vid, "anime:1:1"));

  cJSON_AddTrueToObject(anime, "removed");
  tvmix_collect(&pools[1], &titles[1], anime, anime_videos, now, random_zero);
  assert(!pools[1].count);
  tvmix_interleave(&queue, titles, pools, 2);
  assert(queue.count == 3 && queue.entries[2].title == 0);

  cJSON *large = cJSON_CreateArray();
  for (int i = 0; i < TVMIX_EPISODES + 5; i++) {
    cJSON *video = cJSON_CreateObject();
    char id[24];
    snprintf(id, sizeof id, "video:%d", i);
    cJSON_AddStringToObject(video, "id", id);
    cJSON_AddItemToArray(large, video);
  }
  tvmix_collect(&pools[0], &titles[0], series, large, now, random_zero);
  assert(pools[0].count == TVMIX_EPISODES);
  tvmix_interleave(&queue, titles, pools, 2);
  assert(queue.count == TVMIX_EPISODES);
  assert(!strcmp(queue.entries[0].video.vid, "video:0"));

  cJSON_Delete(large);
  cJSON_Delete(anime_videos);
  cJSON_Delete(videos);
  cJSON_Delete(anime);
  cJSON_Delete(series);
  puts("TV Mix queue: saved modes, progress, real IDs, releases, interleaving and limits passed");
  return 0;
}
