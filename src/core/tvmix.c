#include "core/tvmix.h"
#include "core/json.h"
#include "core/upnext.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int series_type(const char *type) {
  return !strcmp(type, "series") || !strcmp(type, "anime");
}

int tvmix_saved(const cJSON *item, const char *type) {
  return cJSON_IsObject(item) && series_type(type) && !strcmp(js_str(item, "type", ""), type) &&
         !js_bool(item, "removed", 0) && !js_bool(item, "temp", 0);
}

int tvmix_read(const cJSON *node, TvMixTitle titles[TVMIX_TITLES]) {
  int n = 0;
  if (!cJSON_IsArray(node))
    return 0;
  const cJSON *entry;
  cJSON_ArrayForEach(entry, node) {
    if (n == TVMIX_TITLES)
      break;
    const char *type = js_str(entry, "type", ""), *id = js_str(entry, "id", ""), *mode = js_str(entry, "mode", "");
    TvMixMode value = TVMIX_OFF;
    if (!strcmp(mode, "sequential"))
      value = TVMIX_SEQUENTIAL;
    else if (!strcmp(mode, "shuffle"))
      value = TVMIX_SHUFFLE;
    if (value == TVMIX_OFF || !series_type(type) || !*id || strlen(id) >= sizeof titles[0].id)
      continue;
    int i = 0;
    while (i < n && strcmp(titles[i].id, id))
      i++;
    if (i < n)
      continue;
    snprintf(titles[n].type, sizeof titles[n].type, "%s", type);
    snprintf(titles[n].id, sizeof titles[n].id, "%s", id);
    titles[n++].mode = value;
  }
  return n;
}

cJSON *tvmix_write(const TvMixTitle *titles, int count) {
  cJSON *node = cJSON_CreateArray();
  if (!node)
    return NULL;
  for (int i = 0; i < count; i++) {
    const TvMixTitle *t = &titles[i];
    cJSON *entry = cJSON_CreateObject();
    if (!entry || !cJSON_AddStringToObject(entry, "type", t->type) ||
        !cJSON_AddStringToObject(entry, "id", t->id) ||
        !cJSON_AddStringToObject(entry, "mode", t->mode == TVMIX_SHUFFLE ? "shuffle" : "sequential") ||
        !cJSON_AddItemToArray(node, entry)) {
      cJSON_Delete(entry);
      cJSON_Delete(node);
      return NULL;
    }
  }
  return node;
}

static int contains(const TvMixVideo *videos, int count, const char *id) {
  for (int i = 0; i < count; i++)
    if (!strcmp(videos[i].vid, id))
      return 1;
  return 0;
}

static int playable(const cJSON *video, const char *title_id, time_t now) {
  const char *id = js_str(video, "id", "");
  time_t released;
  /* Like the episode picker, accept an addon's playable IDs when it supplies no date. */
  return *id && strlen(id) < sizeof ((TvMixVideo *)0)->vid && strcmp(id, title_id) &&
         js_num(video, "season", -1) != 0 && !sb_video_is_tba(video) &&
         (!sb_video_release_at(video, &released) || released <= now);
}

static const char *finished_video(const cJSON *item) {
  const cJSON *state = js_obj(item, "state");
  return sb_place_done(js_num(state, "timeOffset", 0), js_num(state, "duration", 0), 0) ? js_str(state, "video_id", "")
                                                                                        : "";
}

int tvmix_still_eligible(const TvMixTitle *title, const cJSON *item, const cJSON *videos, const char *id, time_t now) {
  if (!cJSON_IsArray(videos) || title->mode == TVMIX_OFF)
    return 0;
  int n = cJSON_GetArraySize(videos);
  int *watched = n > 0 ? calloc((size_t)n, sizeof *watched) : NULL;
  if (!watched)
    return 0;
  sb_watched_map(item, videos, watched);
  const cJSON *state = js_obj(item, "state");
  const char *finished = finished_video(item);
  int i = 0, eligible = 0;
  const cJSON *video;
  cJSON_ArrayForEach(video, videos) {
    if (!strcmp(js_str(video, "id", ""), id) && playable(video, title->id, now)) {
      int seen = watched[i] || nv_local_watched_entry(state, id) || !strcmp(finished, id);
      eligible = seen == (title->mode == TVMIX_SHUFFLE);
      break;
    }
    i++;
  }
  free(watched);
  return eligible;
}

typedef struct {
  const char *id;
  double season, episode;
  int index;
} OrderedVideo;

static int sequential_order(const void *a, const void *b) {
  const OrderedVideo *x = a, *y = b;
  if (x->season != y->season)
    return x->season < y->season ? -1 : 1;
  if (x->episode != y->episode)
    return x->episode < y->episode ? -1 : 1;
  return x->index - y->index;
}

void tvmix_collect(TvMixPool *pool, const TvMixTitle *title, const cJSON *item, const cJSON *videos, time_t now,
                   unsigned (*random_value)(void)) {
  pool->count = 0;
  if (!cJSON_IsArray(videos) || !tvmix_saved(item, title->type) || title->mode == TVMIX_OFF)
    return;
  int n = cJSON_GetArraySize(videos);
  int *watched = n > 0 ? calloc((size_t)n, sizeof *watched) : NULL;
  if (!watched)
    return;
  int sequential = title->mode == TVMIX_SEQUENTIAL;
  OrderedVideo *ordered = sequential ? calloc((size_t)n, sizeof *ordered) : NULL;
  if (sequential && !ordered) {
    free(watched);
    return;
  }
  sb_watched_map(item, videos, watched);
  const cJSON *state = js_obj(item, "state");
  const char *finished = finished_video(item);
  int i = 0;
  unsigned eligible = 0;
  const cJSON *video;
  cJSON_ArrayForEach(video, videos) {
    const char *id = js_str(video, "id", "");
    int index = i++;
    int seen = watched[index] || nv_local_watched_entry(state, id) || !strcmp(finished, id);
    if (seen != (title->mode == TVMIX_SHUFFLE) || !playable(video, title->id, now) ||
        contains(pool->videos, pool->count, id))
      continue;
    if (sequential) {
      double season = js_num(video, "season", -1), episode = js_num(video, "episode", -1);
      /* Unnumbered entries follow numbered episodes in their original catalogue order. */
      if (!isfinite(season) || !isfinite(episode) || season < 1 || episode < 0)
        season = episode = INFINITY;
      ordered[eligible++] = (OrderedVideo){ .id = id, .season = season, .episode = episode, .index = index };
      continue;
    }
    eligible++;
    unsigned slot = (unsigned)pool->count;
    if (pool->count < TVMIX_EPISODES)
      pool->count++;
    else
      slot = random_value() % eligible; /* sample across the entire catalogue */
    if (slot < TVMIX_EPISODES)
      snprintf(pool->videos[slot].vid, sizeof pool->videos[slot].vid, "%s", id);
  }
  free(watched);
  if (sequential) {
    qsort(ordered, eligible, sizeof *ordered, sequential_order);
    for (unsigned i = 0; i < eligible && pool->count < TVMIX_EPISODES; i++) {
      const char *id = ordered[i].id;
      if (!contains(pool->videos, pool->count, id))
        snprintf(pool->videos[pool->count++].vid, sizeof pool->videos[0].vid, "%s", id);
    }
    free(ordered);
  } else
    for (int a = pool->count - 1; a > 0; a--) {
      unsigned b = random_value() % (unsigned)(a + 1);
      TvMixVideo tmp = pool->videos[a];
      pool->videos[a] = pool->videos[b];
      pool->videos[b] = tmp;
    }
}

void tvmix_interleave(TvMixQueue *queue, const TvMixTitle *titles, const TvMixPool *pools, int count) {
  queue->count = 0;
  memcpy(queue->titles, titles, (size_t)count * sizeof *titles);
  int at[TVMIX_TITLES] = { 0 }, added;
  TvMixVideo used[TVMIX_EPISODES];
  do {
    added = 0;
    for (int i = 0; i < count && queue->count < TVMIX_EPISODES; i++) {
      while (at[i] < pools[i].count && contains(used, queue->count, pools[i].videos[at[i]].vid))
        at[i]++;
      if (at[i] == pools[i].count)
        continue;
      TvMixVideo video = pools[i].videos[at[i]++];
      used[queue->count] = video;
      queue->entries[queue->count++] = (TvMixEntry){ .video = video, .title = i };
      added = 1;
    }
  } while (added && queue->count < TVMIX_EPISODES);
}
