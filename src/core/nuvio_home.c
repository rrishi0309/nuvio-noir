#include "core/nuvio_home.h"
#include "core/json.h"
#include "core/stremio.h"
#include <limits.h>
#include <stdio.h>
#include <string.h>

static int home_str_ok(const cJSON *it, const char *k) {
  return cJSON_IsString(cJSON_GetObjectItemCaseSensitive(it, k));
}
static int home_opt_ok(const cJSON *it, const char *k, int (*is)(const cJSON *)) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(it, k);
  return !v || cJSON_IsNull(v) || is(v);
}
static int home_order_ok(const cJSON *v) {
  return cJSON_IsNumber(v) && v->valuedouble >= INT_MIN && v->valuedouble <= INT_MAX &&
         v->valuedouble == (double)(int)v->valuedouble;
}
int nv_home_items_ok(const cJSON *items) {
  const cJSON *it;
  if (!cJSON_IsArray(items))
    return 0;
  cJSON_ArrayForEach(it, items)
    if (!cJSON_IsObject(it) || !home_str_ok(it, "addon_id") || !home_str_ok(it, "type") ||
        !home_str_ok(it, "catalog_id") || !home_opt_ok(it, "enabled", cJSON_IsBool) ||
        !home_opt_ok(it, "is_collection", cJSON_IsBool) || !home_opt_ok(it, "custom_title", cJSON_IsString) ||
        !home_opt_ok(it, "order", home_order_ok))
      return 0;
  return 1;
}
/* Nuvio's Home settings for one catalogue: its entry in "nvHomeCats" (addon_id, type, catalog_id, enabled, order,
   custom_title), or NULL. Collections have their own entries and are left to the Collections */
const cJSON *nv_home_item(const cJSON *items, const cJSON *ad, const char *type, const char *id) {
  char key[300];
  const char *mid = js_str(js_obj(ad, "manifest"), "id", "");
  const cJSON *it;
  sb_addon_key(ad, key, sizeof key);
  cJSON_ArrayForEach(it, items) {
    const char *aid = js_str(it, "addon_id", "");
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "is_collection")) || !*aid)
      continue;
    if (!strcmp(js_str(it, "type", ""), type) && !strcmp(js_str(it, "catalog_id", ""), id) &&
        (!strcmp(aid, mid) || !strcmp(aid, key)))
      return it;
  }
  return NULL;
}
int nv_home_hidden(const cJSON *it) {
  return it && cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(it, "enabled"));
}
/* the ones Nuvio lists first, by its order (a whole 32-bit number; any other goes last), then the ones it does not
   list (a new addon), in addon order */
int nv_home_cmp(const CatRef *a, const CatRef *b) {
  if (a->listed != b->listed)
    return b->listed - a->listed;
  if (a->ord != b->ord)
    return a->ord < b->ord ? -1 : 1;
  return a->idx - b->idx;
}
/* what the settings say of one catalogue: 0 when Nuvio hid it */
int nv_home_ref(const cJSON *items, CatRef *r) {
  const cJSON *it = items ? nv_home_item(items, r->ad, js_str(r->cat, "type", ""), js_str(r->cat, "id", "")) : NULL;
  if (nv_home_hidden(it))
    return 0;
  const char *ct = it ? js_str(it, "custom_title", "") : "";
  const cJSON *o = it ? cJSON_GetObjectItemCaseSensitive(it, "order") : NULL;
  r->listed = it != NULL;
  r->ord = INT_MAX;
  if (cJSON_IsNumber(o) && o->valuedouble >= INT_MIN && o->valuedouble <= INT_MAX) {
    int order = (int)o->valuedouble;
    if (o->valuedouble == (double)order)
      r->ord = order;
  }
  r->title = *ct ? ct : NULL;
  return 1;
}

void nv_row_key(char out[20], char kind, const char *name, const char *type, const char *id) {
  const char *parts[] = { name, type, id };
  unsigned long long h = 1469598103934665603ULL;
  for (int i = 0; i < 3; i++) {
    const unsigned char *s = (const unsigned char *)parts[i];
    do {
      h = (h ^ *s) * 1099511628211ULL;
    } while (*s++);
  }
  snprintf(out, 20, "%c%016llx", kind, h);
}
void nv_home_key(const CatRef *r, char out[20]) {
  const char *url = js_str(r->ad, "transportUrl", js_str(js_obj(r->ad, "manifest"), "id", ""));
  nv_row_key(out, 'h', url, js_str(r->cat, "type", ""), js_str(r->cat, "id", ""));
}
/* Local moves put the explicitly ordered prefix first. Rows outside it still follow Nuvio's latest order, including
   new additions. A visibility change alone never snapshots the order. */
int nv_home_local(const cJSON *prefs, CatRef *r) {
  if (!cJSON_IsObject(prefs))
    return 1;
  char key[20];
  nv_home_key(r, key);
  const cJSON *entry;
  int i = 0;
  cJSON_ArrayForEach(entry, js_arr(prefs, "order")) {
    if (cJSON_IsString(entry) && !strcmp(entry->valuestring, key)) {
      r->listed = 2;
      r->ord = i;
      break;
    }
    i++;
  }
  return !js_bool(prefs, key, 0);
}
