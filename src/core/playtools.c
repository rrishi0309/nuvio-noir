#include "core/playtools.h"
#include "core/store.h"
#include "core/json.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

const char *play_key_name(int i) {
  static const char *const key[] = { "remoteRed", "remoteGreen", "remoteYellow", "remoteBlue" };
  return i >= 0 && i < 4 ? key[i] : "";
}
const char *play_key_default(int i) {
  static const char *const action[] = { "replay", "captions", "save", "sleep" };
  return i >= 0 && i < 4 ? action[i] : "none";
}

void sleep_set(SleepTimer *timer, int minutes, double now) {
  timer->minutes = minutes;
  timer->deadline = minutes > 0 ? now + minutes * 60.0 : 0;
}
int sleep_expired(const SleepTimer *timer, double now) {
  return timer->minutes > 0 && now >= timer->deadline;
}

/* One bounded newest-first list per profile. Index by the episode or film,
   independent of source. No provider text or URLs are copied to storage. */
#define KEEP_SCENES 100
#define SCENES_KEY "sceneMarks"
#define MAX_TIME (24 * 60 * 60)
static int stamp(const cJSON *row) {
  double t = js_num(row, "at", -1);
  return t >= 0 && t < MAX_TIME && t == (int)t ? (int)t : -1;
}
static void read_scenes(SceneList *s) {
  s->n = 0;
  const cJSON *row, *list = store_node(SCENES_KEY);
  if (!cJSON_IsArray(list))
    return;
  cJSON_ArrayForEach(row, list) {
    if (s->n == SCENE_MAX)
      break;
    int t = stamp(row);
    if (t < 0 || strcmp(s->key, js_str(row, "key", "")))
      continue;
    int j = s->n++;
    while (j && s->at[j - 1] > t) {
      s->at[j] = s->at[j - 1];
      j--;
    }
    s->at[j] = t;
  }
}
void scenes_open(SceneList *s, const char *type, const char *id, const char *vid) {
  *s = (SceneList){ .scope = store_scope_serial() };
  if (!type || !id || !vid || !*id || !*vid || !strcmp(type, "tv") || !strcmp(type, "other"))
    return;
  const char *parts[] = { type, id, vid };
  uint64_t h = UINT64_C(14695981039346656037);
  for (int i = 0; i < 3; i++) {
    const unsigned char *p = (const unsigned char *)parts[i];
    do {
      h = (h ^ *p) * UINT64_C(1099511628211);
    } while (*p++);
  }
  snprintf(s->key, sizeof s->key, "%016llx", (unsigned long long)h);
  read_scenes(s);
}
int scenes_near(const SceneList *s, int seconds) {
  for (int i = 0; i < s->n; i++)
    if (seconds >= s->at[i] - 2 && seconds <= s->at[i] + 2)
      return i;
  return -1;
}
static int add_stamp(cJSON *list, const char *key, int seconds) {
  cJSON *o = cJSON_CreateObject();
  if (o && cJSON_AddStringToObject(o, "key", key) && cJSON_AddNumberToObject(o, "at", seconds) &&
      cJSON_AddItemToArray(list, o))
    return 1;
  cJSON_Delete(o);
  return 0;
}
int scenes_change(SceneList *s, int seconds, int remove) {
  if (!*s->key || s->scope != store_scope_serial() || seconds < 0 || seconds >= MAX_TIME)
    return 0;
  int near = scenes_near(s, seconds);
  if (remove && near < 0)
    return 0;
  if (!remove && near >= 0)
    return 1;
  cJSON *next = cJSON_CreateArray();
  if (!next || (!remove && !add_stamp(next, s->key, seconds)))
    goto fail;
  int total = !remove, own = !remove;
  const cJSON *row, *list = store_node(SCENES_KEY);
  if (cJSON_IsArray(list))
    cJSON_ArrayForEach(row, list) {
      if (total == KEEP_SCENES)
        break;
      const char *key = js_str(row, "key", "");
      int at = stamp(row);
      if (at < 0 || strlen(key) != 16)
        continue;
      if (!strcmp(s->key, key)) {
        if ((remove && at == s->at[near]) || own == SCENE_MAX)
          continue;
        own++;
      }
      if (!add_stamp(next, key, at))
        goto fail;
      total++;
    }
  if (!store_set_node(SCENES_KEY, next))
    return 0;
  read_scenes(s);
  return 1;
fail:
  cJSON_Delete(next);
  return 0;
}
