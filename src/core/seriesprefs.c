#include "core/seriesprefs.h"
#include "core/json.h"
#include "core/store.h"
#include "core/subs.h"
#include "core/trackorder.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

#define PREFS_KEY "seriesTrackPrefs"
#define KEEP_MAX 100

static int enabled(void) {
  return !strcmp(store_get("rememberSeriesTracks", "true"), "true");
}
static void language(char out[4], const char *lang) {
  /* Providers sometimes put arbitrary text (including actions) in their language field. */
  out[0] = 0;
  if (subs_lang_name(lang))
    subs_lang_canon(lang, out, 4);
}
static unsigned provider_id(const char *name) {
  /* The display name is supplied by the add-on. Keep only a tie-breaker, even if it contains a URL. */
  if (!name || !*name)
    return 0;
  unsigned h = 2166136261u;
  while (*name)
    h = (h ^ (unsigned char)*name++) * 16777619u;
  return h;
}
static cJSON *record(cJSON *list, const char *key) {
  if (!cJSON_IsArray(list))
    return NULL;
  cJSON *r;
  cJSON_ArrayForEach(r, list)
    if (!strcmp(js_str(r, "key", ""), key))
      return r;
  return NULL;
}
void seriesprefs_load(SeriesPrefs *p, const char *type, const char *id, const char *vid) {
  *p = (SeriesPrefs){ 0 };
  if (!type || (strcmp(type, "series") && strcmp(type, "anime")) || !id || !*id || strlen(id) >= 64 ||
      strpbrk(id, "/?#&=") || !vid || !*vid || !strcmp(id, vid) || !enabled())
    return;
  snprintf(p->key, sizeof p->key, "%s:%s", type, id);
  p->scope = store_scope_serial();
  const cJSON *r = record(store_node(PREFS_KEY), p->key);
  if (!r)
    return;
  double role = js_num(r, "role", SERIES_MAIN);
  if (role == SERIES_MAIN || role == SERIES_DESCRIPTION || role == SERIES_COMMENTARY) {
    language(p->audio, js_str(r, "audio", ""));
    p->role = (int)role;
  }
  double kind = js_num(r, "kind", SERIES_SUB_DEFAULT), flags = js_num(r, "flags", 0);
  if (kind == SERIES_SUB_OFF)
    p->kind = SERIES_SUB_OFF;
  else if (kind >= SERIES_SUB_EMBEDDED && kind <= SERIES_SUB_ADDON && kind == (int)kind && flags >= 0 &&
           flags <= (TRACK_FORCED | TRACK_SDH | SERIES_SUB_COMMENTARY) && flags == (int)flags) {
    language(p->sub, js_str(r, "sub", ""));
    if (*p->sub) {
      p->kind = (int)kind;
      p->flags = (int)flags;
      double provider = js_num(r, "provider", 0);
      if (provider > 0 && provider <= UINT_MAX)
        p->provider = (unsigned)provider;
    }
  }
}
static int can_save(const SeriesPrefs *p) {
  return p->key[0] && p->scope == store_scope_serial() && enabled();
}
static void save(const SeriesPrefs *p) {
  cJSON *list = store_node(PREFS_KEY), *old = record(list, p->key);
  if (!*p->audio && !p->kind) {
    if (old) {
      cJSON_Delete(cJSON_DetachItemViaPointer(list, old));
      store_set_node(PREFS_KEY, list);
    }
    return;
  }
  cJSON *r = cJSON_CreateObject();
  if (!r || !cJSON_AddStringToObject(r, "key", p->key) ||
      (*p->audio && (!cJSON_AddStringToObject(r, "audio", p->audio) || !cJSON_AddNumberToObject(r, "role", p->role))) ||
      (p->kind && !cJSON_AddNumberToObject(r, "kind", p->kind)) ||
      (*p->sub && (!cJSON_AddStringToObject(r, "sub", p->sub) || !cJSON_AddNumberToObject(r, "flags", p->flags))) ||
      (p->provider && !cJSON_AddNumberToObject(r, "provider", p->provider))) {
    cJSON_Delete(r);
    return;
  }
  list = store_branch(PREFS_KEY, 1);
  if (!list || !cJSON_InsertItemInArray(list, 0, r)) {
    cJSON_Delete(r);
    return;
  }
  if (old)
    cJSON_Delete(cJSON_DetachItemViaPointer(list, old));
  while (cJSON_GetArraySize(list) > KEEP_MAX)
    cJSON_DeleteItemFromArray(list, KEEP_MAX);
  store_set_node(PREFS_KEY, list);
}
void seriesprefs_audio(SeriesPrefs *p, const char *lang, int role) {
  if (!can_save(p))
    return;
  language(p->audio, lang);
  p->role = role;
  save(p);
}
void seriesprefs_sub(SeriesPrefs *p, int kind, const char *lang, int flags, const char *provider) {
  if (!can_save(p))
    return;
  language(p->sub, kind == SERIES_SUB_OFF ? "" : lang);
  p->kind = *p->sub || kind == SERIES_SUB_OFF ? kind : SERIES_SUB_DEFAULT;
  p->flags = *p->sub ? flags : 0;
  p->provider = p->kind == SERIES_SUB_ADDON ? provider_id(provider) : 0;
  save(p);
}
int seriesprefs_sub_rank(const SeriesPrefs *p, int kind, const char *lang, int flags, const char *provider) {
  if (!*p->sub || ((p->flags ^ flags) & (TRACK_FORCED | SERIES_SUB_COMMENTARY)))
    return 0;
  int exact = subs_lang_match(p->sub, lang);
  if (!exact && !subs_lang_match(subs_lang_fallback(p->sub), lang))
    return 0;
  int source = kind == p->kind;
  return 1 + 5 * exact + 2 * (flags == p->flags) + source +
         (source && (!p->provider || p->provider == provider_id(provider)));
}
