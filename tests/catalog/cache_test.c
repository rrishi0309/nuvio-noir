/* A catalogue's saved copy (core/stremio.c): when the addon is asked, and what is shown and kept. */
#include "core/net.h"
#include "core/store.h"
#include "core/stremio.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int asked, titles, maxAge;
static long clockSec = 1000000;
unsigned net_addon_get(const char *url, int timeout, int background, size_t maxBody, NetCb cb, void *ud) {
  static char body[64 * 1024];
  (void)url;
  (void)timeout;
  (void)background;
  (void)maxBody;
  asked++;
  int n = snprintf(body, sizeof body, "{\"cacheMaxAge\":%d,\"metas\":[", maxAge);
  for (int i = 0; i < titles; i++)
    n += snprintf(body + n, sizeof body - (size_t)n, "%s{\"id\":\"tt%07d\",\"type\":\"movie\",\"name\":\"Title %d\"}",
                  i ? "," : "", i + 1, i + 1);
  snprintf(body + n, sizeof body - (size_t)n, "]}");
  cb(200, (const unsigned char *)body, strlen(body), ud);
  return 1;
}
cJSON *net_json(const unsigned char *body) {
  return cJSON_Parse((const char *)body);
}
void net_json_free(cJSON *j) {
  cJSON_Delete(j);
}
int app_anime_on(void) {
  return 0;
}
int anime_map_alid(const char *id) {
  (void)id;
  return 0;
}
unsigned SDL_GetTicks(void) {
  return 0;
}

/* the disk: a few files, each with the time it was written */
static struct {
  char key[256];
  unsigned char *data;
  size_t len;
  long at;
} disk[8];
static int find(const char *key) {
  int i = 0;
  while (i < 7 && disk[i].key[0] && strcmp(disk[i].key, key))
    i++;
  return i;
}
void cache_write(const char *key, const unsigned char *data, size_t len) {
  int i = find(key);
  free(disk[i].data);
  snprintf(disk[i].key, sizeof disk[i].key, "%s", key);
  disk[i].data = malloc(len + 1);
  memcpy(disk[i].data, data, len);
  disk[i].data[len] = 0;
  disk[i].len = len;
  disk[i].at = clockSec;
}
int cache_file(const char *key, long age, char *path, size_t cap) {
  int i = find(key);
  (void)path;
  (void)cap;
  return disk[i].data && !(age > 0 && clockSec - disk[i].at > age);
}
unsigned char *cache_read(const char *key, long age, size_t *len) {
  int i = find(key);
  char p[8];
  if (!cache_file(key, age, p, sizeof p))
    return NULL;
  unsigned char *b = malloc(disk[i].len + 1);
  memcpy(b, disk[i].data, disk[i].len + 1);
  *len = disk[i].len;
  return b;
}

static int shown, answers;
static void on_list(ItemList *l, int cached, void *ud) {
  (void)cached;
  (void)ud;
  shown = l->n;
  answers++;
  itemlist_free(l);
}
static void want(const char *url, int n) {
  shown = answers = 0;
  sb_catalog_url(url, "movie", n, on_list, NULL);
}
int main(void) {
  /* Home, then Movies, then the Catalogue ask for the same row while the app starts: the addon hears it once */
  const char *row = "https://addon.invalid/catalog/movie/top.json";
  titles = 40;
  want(row, 16);
  assert(asked == 1 && shown == 16);
  clockSec += 5;
  want(row, 16);
  assert(asked == 1 && shown == 16 && answers == 1);
  clockSec += 540;
  want(row, 16);
  assert(asked == 1 && shown == 16);
  clockSec += 120; /* a while later it is asked again, as ever */
  want(row, 16);
  assert(asked == 2 && shown == 16);

  /* a collection holds more of the row than Home does: the whole of it, not Home's sixteen for the rest of the day */
  clockSec += 5;
  want(row, 60);
  assert(asked == 3 && shown == 40);
  clockSec += 5;
  want(row, 60);
  assert(asked == 3 && shown == 40 && answers == 1);
  want(row, 16); /* and Home still takes its sixteen from it */
  assert(asked == 3 && shown == 16);

  /* the addon's own word on how long it holds still counts */
  const char *slow = "https://addon.invalid/catalog/movie/slow.json";
  maxAge = 7200;
  want(slow, 16);
  clockSec += 7000;
  want(slow, 16);
  assert(asked == 4);
  clockSec += 1000;
  want(slow, 16);
  assert(asked == 5);

  /* the copy without anime is its own: a day-old one is renewed even when Home has just asked for the same row */
  maxAge = 0;
  sb_catalog_url_no_anime(row, "movie", 16, on_list, NULL);
  assert(asked == 6);
  clockSec += 90000;
  want(row, 16);
  assert(asked == 7);
  sb_catalog_url_no_anime(row, "movie", 16, on_list, NULL);
  assert(asked == 8);
  for (int i = 0; i < 8; i++)
    free(disk[i].data);
  puts("A catalogue asked by several pages is fetched once, and a longer list replaces a shorter copy: passed");
  return 0;
}
