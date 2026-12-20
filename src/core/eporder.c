#include "core/eporder.h"
#include "core/json.h"
#include "core/reltime.h"
#include "core/store.h"
#include "core/tmdb.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int valid_key(const char *key) {
  return key && (!*key || !strcmp(key, EPORDER_AIR) || (*key == 'g' && tmdb_episode_group_id(key + 1)));
}
const char *eporder_saved(const char *series) {
  if (!series || !*series)
    return "";
  const char *key = js_str(store_node("episodeOrders"), series, "");
  return valid_key(key) ? key : "";
}
int eporder_save(const char *series, const char *key) {
  if (!series || !*series || !valid_key(key))
    return 0;
  cJSON *old = store_node("episodeOrders");
  if (!*key && !cJSON_GetObjectItemCaseSensitive(old, series))
    return 1;
  cJSON *orders = cJSON_IsObject(old) ? cJSON_Duplicate(old, 1) : cJSON_CreateObject();
  if (!orders)
    return 0;
  cJSON_DeleteItemFromObjectCaseSensitive(orders, series);
  if (*key && !cJSON_AddStringToObject(orders, series, key)) {
    cJSON_Delete(orders);
    return 0;
  }
  return store_set_node("episodeOrders", orders);
}

typedef struct {
  int group, subgroup, episode, index;
} GroupRank;
typedef struct {
  const cJSON *video;
  int season, episode, index, bucket;
  GroupRank rank;
} RankedEpisode;

enum { MATCHED, UNMATCHED, SPECIAL };

static int field(const cJSON *obj, const char *name) {
  double n = js_num(obj, name, -1);
  return n >= 0 && n <= INT_MAX && n == (int)n ? (int)n : -1;
}
static int air_day(const char *date) {
  /* The date as listed by the provider, including when delivered with a timestamp. */
  char iso[64] = { 0 };
  size_t n = date ? strlen(date) : 0;
  if (n < 10 || n >= sizeof iso - 3)
    return -1;
  memcpy(iso, date, n);
  if (n == 10)
    memcpy(iso + 10, "T00:00", 6);
  else if (iso[10] == ' ')
    iso[10] = 'T';
  time_t validated;
  if (!sb_parse_programme_time(iso, &validated))
    return -1;
  return atoi(iso) * 10000 + atoi(iso + 5) * 100 + atoi(iso + 8);
}
static int air_rank(const cJSON *video) {
  int day = air_day(js_str(video, "firstAired", NULL));
  return day >= 0 ? day : air_day(js_str(video, "released", NULL));
}
static int compare_int(int a, int b) {
  return (a > b) - (a < b);
}
static int compare_number(const void *a, const void *b) {
  const RankedEpisode *x = a, *y = b;
  int s = compare_int(x->season, y->season);
  return s ? s : compare_int(x->episode, y->episode);
}
static int compare_rank(GroupRank x, GroupRank y) {
  if (x.group != y.group)
    return compare_int(x.group, y.group);
  if (x.subgroup != y.subgroup)
    return compare_int(x.subgroup, y.subgroup);
  if (x.episode != y.episode)
    return compare_int(x.episode, y.episode);
  return compare_int(x.index, y.index);
}
static int compare_final(const void *a, const void *b) {
  const RankedEpisode *x = a, *y = b;
  if (x->bucket != y->bucket)
    return compare_int(x->bucket, y->bucket);
  if (x->bucket == MATCHED) {
    int order = compare_rank(x->rank, y->rank);
    if (order)
      return order;
  }
  int number = compare_number(a, b);
  return number ? number : compare_int(x->index, y->index);
}
static void rank_group(RankedEpisode *items, int count, const cJSON *groups) {
  int groupIndex = 0;
  const cJSON *group;
  qsort(items, (size_t)count, sizeof *items, compare_number);
  cJSON_ArrayForEach(group, groups) {
    int groupOrder = field(group, "order"), episodeIndex = 0;
    int subgroup = groupIndex++;
    if (groupOrder < 0)
      continue;
    const cJSON *episode;
    cJSON_ArrayForEach(episode, js_arr(group, "episodes")) {
      GroupRank rank = { groupOrder, subgroup, field(episode, "order"), episodeIndex++ };
      RankedEpisode key = { .season = field(episode, "season_number"), .episode = field(episode, "episode_number") };
      if (rank.episode < 0 || key.season <= 0 || key.episode <= 0)
        continue;
      RankedEpisode *match = bsearch(&key, items, (size_t)count, sizeof *items, compare_number);
      if (!match || !*js_str(match->video, "id", ""))
        continue;
      /* A split or ambiguous episode number cannot identify a source video. */
      if ((match > items && !compare_number(&key, match - 1)) ||
          (match + 1 < items + count && !compare_number(&key, match + 1)))
        continue;
      if (match->bucket == UNMATCHED || compare_rank(rank, match->rank) < 0) {
        match->rank = rank;
        match->bucket = MATCHED;
      }
    }
  }
}
EpisodeOrder eporder_arrange(const cJSON *videos, const cJSON *groups) {
  EpisodeOrder out = { 0 };
  int count = cJSON_IsArray(videos) ? cJSON_GetArraySize(videos) : 0;
  if (!count)
    return out;
  RankedEpisode *items = calloc((size_t)count, sizeof *items);
  if (!items)
    return out;
  int index = 0;
  const cJSON *video;
  cJSON_ArrayForEach(video, videos) {
    int season = field(video, "season"), episode = field(video, "episode");
    RankedEpisode *item = &items[index];
    *item = (RankedEpisode){ .video = video, .season = season, .episode = episode >= 0 ? episode : field(video, "number"),
                             .index = index, .bucket = season == 0 ? SPECIAL : UNMATCHED };
    if (!groups && item->bucket != SPECIAL && *js_str(video, "id", "")) {
      int day = air_rank(video);
      if (day >= 0) {
        item->bucket = MATCHED;
        item->rank.group = day;
      }
    }
    index++;
  }
  if (groups)
    rank_group(items, count, groups);
  for (int i = 0; i < count; i++) {
    out.matched += items[i].bucket == MATCHED;
    out.regular += items[i].bucket != SPECIAL;
  }
  if (out.matched)
    out.videos = malloc((size_t)count * sizeof *out.videos);
  if (out.videos) {
    qsort(items, (size_t)count, sizeof *items, compare_final);
    out.count = count;
    for (int i = 0; i < count; i++)
      out.videos[i] = items[i].video;
  } else
    out = (EpisodeOrder){ 0 };
  free(items);
  return out;
}
EpisodeOrder eporder_resolve(const char *series, const cJSON *videos, const char *key, int *pending) {
  const cJSON *groups = NULL;
  *pending = 0;
  if (!valid_key(key) || !*key)
    return (EpisodeOrder){ 0 };
  if (*key == 'g') {
    int st = tmdb_episode_group(series, key + 1, &groups);
    *pending = st == TMDB_PENDING;
    if (st != TMDB_READY || !groups)
      return (EpisodeOrder){ 0 };
  }
  return eporder_arrange(videos, groups);
}
EpisodeNext eporder_next(const char *series, const cJSON *videos, const char *current, const cJSON **next) {
  if (!series || !current || !*current || !next)
    return EPORDER_NEXT_ORIGINAL;
  int pending;
  const char *key = eporder_saved(series);
  EpisodeOrder order = eporder_resolve(series, videos, key, &pending);
  if (pending) {
    fprintf(stderr, "[episodes] order=group next=pending\n");
    return EPORDER_NEXT_PENDING;
  }
  int found = 0, limit = order.count;
  for (int i = 0; i < limit; i++) {
    const cJSON *video = order.videos[i];
    const char *id = js_str(video, "id", "");
    if (found && i < order.regular && *id && strcmp(id, current)) {
      *next = video;
      break;
    }
    if (!strcmp(id, current)) {
      *next = NULL;
      found = 1;
      /* The detail page puts unmatched episodes on a separate rail. Do
         not jump back into an earlier season at the end of a partial group. */
      limit = i < order.matched ? order.matched : order.regular;
    }
  }
  if (*key)
    fprintf(stderr, "[episodes] order=%s matched=%d regular=%d next=%s\n", *key == 'g' ? "group" : "air",
            order.matched, order.regular, !found ? "original" : *next ? "selected" : "end");
  free(order.videos);
  return found ? EPORDER_NEXT_ORDERED : EPORDER_NEXT_ORIGINAL;
}
