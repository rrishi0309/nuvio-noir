/* Public movie keywords, queried only for a detail page or a playing movie.
   The find request is shared with TMDB translations and ratings by tmdb_request. */
#include "core/tmdb.h"
#include "core/app.h"
#include "core/i18n.h"
#include "core/json.h"
#include <stdio.h>
#include <strings.h>

typedef struct {
  char id[16];
  unsigned gen;
  int pending, flags, movie;
  double retry;
} Lookup;
static Lookup recent[16];
static unsigned next;

const char *tmdb_stinger_label(int flags) {
  switch (flags) {
  case TMDB_STINGER_MID: return T("Mid-credits scene");
  case TMDB_STINGER_POST: return T("Post-credits scene");
  case TMDB_STINGER_MID | TMDB_STINGER_POST: return T("Mid- and post-credits scenes");
  default: return "";
  }
}

static int positive_id(const cJSON *o) {
  double n = js_num(o, "id", 0);
  return n > 0 && n <= 2147483647 && n == (int)n ? (int)n : 0;
}

static int parse_keywords(const cJSON *j, int movie) {
  const cJSON *list = js_arr(j, "keywords"), *k;
  if (!list || (cJSON_HasObjectItem(j, "id") && positive_id(j) != movie))
    return TMDB_STINGER_UNKNOWN;
  int flags = 0;
  cJSON_ArrayForEach(k, list) {
    int id = positive_id(k);
    const char *name = js_str(k, "name", "");
    if (!id && !*name)
      return TMDB_STINGER_UNKNOWN;
    if (id == 179431 || !strcasecmp(name, "duringcreditsstinger"))
      flags |= TMDB_STINGER_MID;
    if (id == 179430 || !strcasecmp(name, "aftercreditsstinger"))
      flags |= TMDB_STINGER_POST;
  }
  return flags;
}

static void answer(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  Lookup *l = ud;
  l->pending = 0;
  if (l->gen != tmdb_generation())
    return;
  l->retry = app_now() + 300;
  if (status != 200 || !body)
    return;
  cJSON *j = net_json(body);
  if (l->movie)
    l->flags = parse_keywords(j, l->movie);
  else {
    const cJSON *matches = js_arr(j, "movie_results");
    if (cJSON_GetArraySize(matches) == 1)
      l->movie = positive_id(matches->child);
    if (l->movie) {
      char path[64];
      snprintf(path, sizeof path, "/movie/%d/keywords", l->movie);
      l->pending = !!tmdb_request(path, answer, l);
    }
  }
  net_json_free(j);
}

int tmdb_stingers(const char *id) {
  if (!tmdb_imdb_id(id) || !tmdb_has_key())
    return TMDB_STINGER_UNKNOWN;
  unsigned gen = tmdb_generation(), count = sizeof recent / sizeof recent[0];
  Lookup *slot = NULL;
  for (unsigned i = 0; i < count; i++) {
    Lookup *l = &recent[(next + i) % count];
    if (l->gen == gen && !strcmp(l->id, id)) {
      if (l->pending || l->flags >= 0 || l->retry > app_now())
        return l->flags;
      slot = l;
      break;
    }
    if (!slot && !l->pending)
      slot = l; /* callbacks retain their slots until completion */
  }
  if (!slot)
    return TMDB_STINGER_UNKNOWN;
  next = (unsigned)(slot - recent + 1) % count;
  *slot = (Lookup){ .gen = gen, .flags = TMDB_STINGER_UNKNOWN, .retry = app_now() + 300 };
  snprintf(slot->id, sizeof slot->id, "%s", id);
  char path[64];
  snprintf(path, sizeof path, "/find/%s?external_source=imdb_id", id);
  slot->pending = !!tmdb_request(path, answer, slot);
  return slot->flags;
}
