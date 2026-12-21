/* See nuvio_merge.h. Every lookup goes through a small hash map: a library of a few thousand titles against a few
   thousand rows must stay linear on a TV's CPU. */
#include "core/nuvio_merge.h"
#include "core/json.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>
#include <time.h>

#define EP_PREFIX "__nuvio_episode__:"

/* ---- times ----------------------------------------------------------------------------------- */
double nm_now_ms(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return (double)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}
static double iso_ms(const char *s) {
  struct tm tm;
  memset(&tm, 0, sizeof tm);
  int n = 0;
  if (!s ||
      sscanf(s, "%d-%d-%dT%d:%d:%d%n", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec, &n) != 6)
    return 0;
  tm.tm_year -= 1900;
  tm.tm_mon--;
  double ms = (double)timegm(&tm) * 1000;
  const char *p = s + n;
  if (*p == '.') {
    double place = 100;
    while (*++p >= '0' && *p <= '9') {
      ms += (*p - '0') * place;
      place /= 10;
    }
  }
  int hours, minutes;
  if ((*p == '+' || *p == '-') && sscanf(p + 1, "%2d:%2d", &hours, &minutes) == 2)
    ms += (*p == '+' ? -1 : 1) * (hours * 60 + minutes) * 60000.0;
  return ms;
}
void nm_ms_iso(double ms, char *out, size_t cap) {
  time_t t = (time_t)(ms / 1000);
  struct tm tm;
  gmtime_r(&t, &tm);
  size_t n = strftime(out, cap, "%Y-%m-%dT%H:%M:%S", &tm);
  if (n)
    snprintf(out + n, cap - n, ".%03dZ", (int)(ms - (double)t * 1000));
}
double nm_row_ms(const cJSON *v) {
  if (cJSON_IsNumber(v))
    return v->valuedouble > 1e12 ? v->valuedouble : v->valuedouble * 1000.0;
  if (cJSON_IsString(v) && v->valuestring) {
    char *e;
    double d = strtod(v->valuestring, &e);
    if (e != v->valuestring && !*e)
      return d > 1e12 ? d : d * 1000.0;
    return iso_ms(v->valuestring);
  }
  return 0;
}
static const cJSON *fld(const cJSON *o, const char *k) {
  return cJSON_GetObjectItemCaseSensitive(o, k);
}
static double t_of(const cJSON *o, const char *k) {
  return nm_row_ms(fld(o, k));
}

/* ---- a string -> pointer map (the keys belong to the trees they came from) ---------------------- */
typedef struct {
  const char **k;
  void **v;
  unsigned cap, n;
} Map;
static unsigned hs(const char *s) {
  unsigned h = 2166136261u;
  while (*s)
    h = (h ^ (unsigned char)*s++) * 16777619u;
  return h;
}
static void map_init(Map *m, unsigned want) {
  unsigned c = 64;
  while (c < want * 2)
    c <<= 1;
  m->cap = c;
  m->n = 0;
  m->k = calloc(c, sizeof *m->k);
  m->v = calloc(c, sizeof *m->v);
}
static void map_free(Map *m) {
  free(m->k);
  free(m->v);
  memset(m, 0, sizeof *m);
}
static void map_grow(Map *m);
static void *map_get(const Map *m, const char *k) {
  if (!m->cap || !k)
    return NULL;
  unsigned i = hs(k) & (m->cap - 1);
  while (m->k[i]) {
    if (!strcmp(m->k[i], k))
      return m->v[i];
    i = (i + 1) & (m->cap - 1);
  }
  return NULL;
}
static void map_put(Map *m, const char *k, void *v) {
  if (!m->cap || !k)
    return;
  if ((m->n + 1) * 2 > m->cap)
    map_grow(m);
  unsigned i = hs(k) & (m->cap - 1);
  while (m->k[i]) {
    if (!strcmp(m->k[i], k)) {
      m->k[i] = k;
      m->v[i] = v;
      return;
    }
    i = (i + 1) & (m->cap - 1);
  }
  m->k[i] = k;
  m->v[i] = v;
  m->n++;
}
static void map_grow(Map *m) {
  Map o = *m;
  m->cap = o.cap * 2;
  m->n = 0;
  m->k = calloc(m->cap, sizeof *m->k);
  m->v = calloc(m->cap, sizeof *m->v);
  for (unsigned i = 0; i < o.cap; i++)
    if (o.k[i]) {
      unsigned j = hs(o.k[i]) & (m->cap - 1);
      while (m->k[j])
        j = (j + 1) & (m->cap - 1);
      m->k[j] = o.k[i];
      m->v[j] = o.v[i];
      m->n++;
    }
  free(o.k);
  free(o.v);
}
static void set_of(Map *m, const cJSON *arr) {
  const cJSON *e;
  if (cJSON_IsArray(arr))
    cJSON_ArrayForEach(e, arr)
      if (cJSON_IsString(e) && e->valuestring)
        map_put(m, e->valuestring, (void *)e);
}

static void keep_seen(NmOut *out, cJSON *keys, const cJSON *previous, const Map *present, int incomplete) {
  const cJSON *key;
  cJSON_ArrayForEach(key, previous)
    if (cJSON_IsString(key) && !map_get(present, key->valuestring)) {
      if (incomplete)
        cJSON_AddItemToArray(keys, cJSON_Duplicate(key, 1));
      else
        out->retired = 1;
    }
}

/* ---- item helpers ---------------------------------------------------------------------------- */
typedef struct {
  const NmIn *in;
  NmOut *out;
  Map items, chg;
  NmWrite **nextWrite;
  int cap;
} Cx;
static void mark(Cx *c, cJSON *it) {
  const char *id = js_str(it, "_id", NULL);
  if (!id || map_get(&c->chg, id))
    return;
  map_put(&c->chg, id, it);
  if (c->out->nChanged == c->cap) {
    int nc = c->cap ? c->cap * 2 : 256;
    cJSON **n = realloc(c->out->changed, sizeof *n * (size_t)nc);
    if (!n)
      return;
    c->out->changed = n;
    c->cap = nc;
  }
  c->out->changed[c->out->nChanged++] = it;
}
static void set_s(cJSON *o, const char *k, const char *v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddStringToObject(o, k, v ? v : "");
}
static void set_n(cJSON *o, const char *k, double v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddNumberToObject(o, k, v);
}
static void set_b(cJSON *o, const char *k, int v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddBoolToObject(o, k, v);
}
static cJSON *state_of(cJSON *it) {
  cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state");
  if (!s) {
    s = cJSON_CreateObject();
    cJSON_AddItemToObject(it, "state", s);
  }
  return s;
}
static double item_mtime(const cJSON *it) {
  return t_of(it, "_mtime");
}
/* a title this device did not have: kept out of the Library (removed + temp) until a row says it was saved */
static cJSON *ensure_item(Cx *c, const char *id, const char *type, const char *name) {
  cJSON *l = map_get(&c->items, id);
  if (l)
    return l;
  char iso[40];
  nm_ms_iso(c->in->now, iso, sizeof iso);
  l = cJSON_CreateObject();
  cJSON_AddStringToObject(l, "_id", id);
  cJSON_AddStringToObject(l, "name", name ? name : "");
  cJSON_AddStringToObject(l, "type", type && *type ? type : "movie");
  cJSON_AddStringToObject(l, "poster", "");
  cJSON_AddStringToObject(l, "posterShape", "poster");
  cJSON_AddStringToObject(l, "background", "");
  cJSON_AddStringToObject(l, "logo", "");
  cJSON_AddStringToObject(l, "year", "");
  cJSON_AddBoolToObject(l, "removed", 1);
  cJSON_AddBoolToObject(l, "temp", 1);
  cJSON_AddStringToObject(l, "_ctime", iso);
  cJSON_AddStringToObject(l, "_mtime", "1970-01-01T00:00:00.000Z");
  cJSON *s = cJSON_AddObjectToObject(l, "state");
  cJSON_AddStringToObject(s, "lastWatched", "1970-01-01T00:00:00.000Z");
  cJSON_AddNumberToObject(s, "timeOffset", 0);
  cJSON_AddNumberToObject(s, "duration", 0);
  cJSON_AddNumberToObject(s, "timesWatched", 0);
  cJSON_AddStringToObject(s, "video_id", "");
  cJSON_AddStringToObject(s, "watched", "");
  cJSON_AddItemToObject(c->in->lib, id, l);
  map_put(&c->items, js_str(l, "_id", ""), l);
  mark(c, l);
  return l;
}
/* "tt123:2:5" -> season 2, episode 5 */
static int vid_se(const char *id, const char *vid, int *se, int *ep) {
  size_t n = strlen(id);
  if (strncmp(vid, id, n) || vid[n] != ':')
    return 0;
  const char *start = vid + n + 1;
  char *end;
  long s = strtol(start, &end, 10);
  if (end == start || *end != ':' || s < 0 || s > INT_MAX)
    return 0;
  start = end + 1;
  long e = strtol(start, &end, 10);
  if (end == start || *end || e < 0 || e > INT_MAX)
    return 0;
  *se = (int)s;
  *ep = (int)e;
  return 1;
}

static int episode_coords(const cJSON *row, const char *season, const char *episode, int *se, int *ep) {
  const cJSON *s = fld(row, season), *e = fld(row, episode);
  if (!cJSON_IsNumber(s) || !cJSON_IsNumber(e) || s->valueint != s->valuedouble || e->valueint != e->valuedouble ||
      s->valueint < 0 || e->valueint < 0)
    return 0;
  *se = s->valueint;
  *ep = e->valueint;
  return 1;
}

static int set_progress_identity(cJSON *state, const char *serverKey, int se, int ep) {
  int same = js_num(state, "nvSeason", -1) == se && js_num(state, "nvEpisode", -1) == ep &&
             !strcmp(js_str(state, "nvProgressKey", ""), serverKey);
  if (same)
    return 0;
  if (se >= 0 && ep >= 0) {
    set_n(state, "nvSeason", se);
    set_n(state, "nvEpisode", ep);
  } else {
    cJSON_DeleteItemFromObjectCaseSensitive(state, "nvSeason");
    cJSON_DeleteItemFromObjectCaseSensitive(state, "nvEpisode");
  }
  if (*serverKey)
    set_s(state, "nvProgressKey", serverKey);
  else
    cJSON_DeleteItemFromObjectCaseSensitive(state, "nvProgressKey");
  return 1;
}

int nm_progress_playback(cJSON *state, const char *id, const char *video, int season, int episode) {
  int oldSeason = -1, oldEpisode = -1;
  int old = episode_coords(state, "nvSeason", "nvEpisode", &oldSeason, &oldEpisode);
  const char *previous = js_str(state, "video_id", ""), *key = js_str(state, "nvProgressKey", "");
  if (!strcmp(previous, video) && old)
    return 0; /* keep the pulled coordinates and any opaque key for this video */
  if (season < 0 || episode < 0) {
    season = episode = -1;
    vid_se(id, video, &season, &episode);
  }
  if (!strcmp(previous, video) || (old && oldSeason == season && oldEpisode == episode)) {
    if (*key && !old && season >= 0)
      key = ""; /* the prior row had no episode coordinates */
  } else
    key = "";
  char preserved[260];
  snprintf(preserved, sizeof preserved, "%s", key);
  return set_progress_identity(state, preserved, season, episode);
}

static int eps_has(const cJSON *s, int se, int ep) {
  char k[24];
  snprintf(k, sizeof k, "%d:%d", se, ep);
  const cJSON *a = js_arr(s, "nvEps"), *e;
  if (a)
    cJSON_ArrayForEach(e, a)
      if (cJSON_IsString(e) && !strcmp(e->valuestring, k))
        return 1;
  return 0;
}
static void eps_set(cJSON *s, int se, int ep, int on) {
  char k[24];
  snprintf(k, sizeof k, "%d:%d", se, ep);
  cJSON *a = cJSON_GetObjectItemCaseSensitive(s, "nvEps");
  if (!cJSON_IsArray(a)) {
    cJSON_DeleteItemFromObjectCaseSensitive(s, "nvEps");
    a = cJSON_AddArrayToObject(s, "nvEps");
  }
  int i = 0;
  cJSON *e;
  cJSON_ArrayForEach(e, a) {
    if (cJSON_IsString(e) && !strcmp(e->valuestring, k)) {
      if (!on)
        cJSON_DeleteItemFromArray(a, i);
      return;
    }
    i++;
  }
  if (on)
    cJSON_AddItemToArray(a, cJSON_CreateString(k));
}
static char *body_of(cJSON *p) {
  char *s = cJSON_PrintUnformatted(p);
  cJSON_Delete(p);
  return s;
}
static cJSON *params(const NmIn *in) {
  cJSON *p = cJSON_CreateObject();
  cJSON_AddNumberToObject(p, "p_profile_id", in->profile);
  return p;
}
typedef struct {
  const char *rpc, *field, *param;
  int limit, count;
  cJSON *rows;
  NmEdit *edits;
} Writes;
static void free_edits(NmEdit *e) {
  while (e) {
    NmEdit *next = e->next;
    free(e->id);
    free(e->key);
    free(e->seenKey);
    free(e->serverKey);
    free(e);
    e = next;
  }
}
static void flush_writes(Cx *c, Writes *w) {
  if (!w->count) {
    cJSON_Delete(w->rows);
    w->rows = NULL;
    return;
  }
  cJSON *p = params(c->in);
  cJSON_AddStringToObject(p, "p_origin_client_id", c->in->client ? c->in->client : "");
  cJSON_AddItemToObject(p, w->param, w->rows);
  char *body = body_of(p);
  NmWrite *b = body ? calloc(1, sizeof *b) : NULL;
  if (b) {
    b->rpc = w->rpc;
    b->field = w->field;
    b->body = body;
    b->edits = w->edits;
    *c->nextWrite = b;
    c->nextWrite = &b->next;
  } else {
    free(body);
    free_edits(w->edits);
  }
  w->edits = NULL;
  w->rows = NULL;
  w->count = 0;
}
static void add_write(Cx *c, Writes *w, cJSON *row, const char *id, const char *key, double stamp,
                      const char *seen, const char *server) {
  if (!w->rows)
    w->rows = cJSON_CreateArray();
  NmEdit *e = calloc(1, sizeof *e);
  if (e) {
    e->id = strdup(id);
    e->key = key ? strdup(key) : NULL;
    e->seenKey = seen ? strdup(seen) : NULL;
    e->serverKey = server ? strdup(server) : NULL;
  }
  if (!e || !e->id || (key && !e->key) || (seen && !e->seenKey) || (server && !e->serverKey) ||
      !cJSON_AddItemToArray(w->rows, row)) {
    free_edits(e);
    cJSON_Delete(row);
    return;
  }
  e->stamp = stamp;
  e->next = w->edits;
  w->edits = e;
  if (++w->count == w->limit)
    flush_writes(c, w);
}
static const char *row_str2(const cJSON *r, const char *a, const char *b) {
  return js_str(r, a, js_str(r, b, ""));
}

/* ---- the Library: saved titles --------------------------------------------------------------- */
static void nullable_string(cJSON *row, const char *field, const char *value) {
  if (*value)
    cJSON_AddStringToObject(row, field, value);
  else
    cJSON_AddNullToObject(row, field);
}
static void lib_key(char *out, size_t cap, const char *id, const char *type) {
  snprintf(out, cap, "%s\n%s", type, id);
}

/* NuvioTVSmart 1.6.2 libraryStatusRules / savedLibrarySyncService.
   The status clock is independent of both added_at and the local record's _mtime. */
static const char *const statusWire[NM_STATUS_COUNT] = { "", "watching", "plantowatch", "hold", "completed", "dropped" };
static NmStatus parse_status(const char *s) {
  for (int i = NM_WATCHING; i < NM_STATUS_COUNT; i++)
    if (!strcasecmp(s, statusWire[i]))
      return (NmStatus)i;
  return NM_UNSET;
}
NmStatus nm_status(const cJSON *item) {
  NmStatus status = parse_status(js_str(item, NM_STATUS, ""));
  return status ? status : NM_PLAN;
}
int nm_status_allowed(const char *type, NmStatus status) {
  if (status <= NM_UNSET || status >= NM_STATUS_COUNT)
    return 0;
  if (!strcmp(type, "movie"))
    return status != NM_WATCHING && status != NM_HOLD;
  return !strcmp(type, "series") || !strcmp(type, "anime");
}
int nm_status_choose(cJSON *item, NmStatus status, double at) {
  if (!nm_status_allowed(js_str(item, "type", ""), status) || js_bool(item, "removed", 1) ||
      js_bool(item, "temp", 0) || !(at > 0))
    return 0;
  double prev = js_num(item, NM_STATUS_AT, 0);
  if (at <= prev)
    at = prev + 1;
  set_s(item, NM_STATUS, statusWire[status]);
  set_n(item, NM_STATUS_AT, at);
  set_n(item, NM_LIBRARY_EDIT, at);
  return 1;
}
int nm_status_activity(cJSON *item, double at, int finished) {
  NmStatus current = nm_status(item), next = finished ? NM_COMPLETED : NM_WATCHING;
  double prev = js_num(item, NM_STATUS_AT, 0);
  if (current == next || at < prev || (at == prev && !(current == NM_WATCHING && finished)))
    return 0;
  return nm_status_choose(item, next, at);
}

/* A status edit is a per-item upsert. Copy the current server metadata instead of
   replacing fields this client does not display with empty defaults. */
static cJSON *library_row(const cJSON *it, const cJSON *row, double edit) {
  cJSON *r = cJSON_CreateObject();
  const char *type = js_str(it, "type", "movie");
  cJSON_AddStringToObject(r, "content_id", js_str(it, "_id", ""));
  cJSON_AddStringToObject(r, "content_type", type);
  cJSON_AddStringToObject(r, "name", js_str(row, "name", js_str(it, "name", "")));
  nullable_string(r, "poster", js_str(row, "poster", js_str(it, "poster", "")));
  cJSON_AddStringToObject(r, "poster_shape", js_str(row, "poster_shape", !strcmp(type, "tv") ? "SQUARE" : "POSTER"));
  nullable_string(r, "background", js_str(row, "background", js_str(it, "background", "")));
  nullable_string(r, "description", js_str(row, "description", ""));
  nullable_string(r, "release_info", js_str(row, "release_info", js_str(it, "year", "")));
  double rating = js_numstr(row, "imdb_rating", js_numstr(it, "imdbRating", 0));
  if (rating > 0 && rating <= 10)
    cJSON_AddNumberToObject(r, "imdb_rating", rating);
  else
    cJSON_AddNullToObject(r, "imdb_rating");
  const cJSON *genres = js_arr(row, "genres");
  cJSON_AddItemToObject(r, "genres", genres ? cJSON_Duplicate(genres, 1) : cJSON_CreateArray());
  nullable_string(r, "addon_base_url", js_str(row, "addon_base_url", ""));
  double added = t_of(row, "added_at");
  cJSON_AddNumberToObject(r, "added_at", added > 0 ? added : js_num(it, "nvAddedAt", edit));
  NmStatus status = parse_status(js_str(it, NM_STATUS, ""));
  if (status) {
    cJSON_AddStringToObject(r, "status", statusWire[status]);
    cJSON_AddNumberToObject(r, "status_updated_at", js_num(it, NM_STATUS_AT, 0));
  }
  return r;
}
static void merge_lib(Cx *c, Map *remote, Map *prevIds) {
  const NmIn *in = c->in;
  NmOut *o = c->out;
  Writes deletes = { "sync_delete_library_items", NM_LIBRARY_EDIT, "p_keys", 500, 0, NULL, NULL };
  const cJSON *row;
  cJSON *it;
  Map present;
  map_init(&present, (unsigned)cJSON_GetArraySize(in->rLib));
  char seen[300];
  cJSON_ArrayForEach(row, in->rLib) {
    const char *id = js_str(row, "content_id", NULL);
    if (!id || !*id)
      continue;
    const char *type = js_str(row, "content_type", "movie");
    lib_key(seen, sizeof seen, id, type);
    if (!map_get(&present, seen)) {
      cJSON *key = cJSON_CreateString(seen);
      if (cJSON_AddItemToArray(o->libIds, key))
        map_put(&present, key->valuestring, key);
      else
        cJSON_Delete(key);
    }
    if (row != map_get(remote, id))
      continue;
    cJSON *l = map_get(&c->items, id);
    if (l && strcmp(type, js_str(l, "type", "movie")))
      continue; /* the local library has one record per ID; edits still belong to its exact type */
    double edit = js_num(l, NM_LIBRARY_EDIT, 0), added = t_of(row, "added_at");
    NmStatus status = parse_status(js_str(row, "status", ""));
    double remoteAt = status ? js_numstr(row, "status_updated_at", 0) : 0;
    if (edit < 0 && -edit > remoteAt && -edit > added && !strcmp(type, js_str(l, "type", ""))) {
      if (!in->libCapped) {
        cJSON *key = cJSON_CreateObject();
        cJSON_AddStringToObject(key, "content_id", id);
        cJSON_AddStringToObject(key, "content_type", type);
        add_write(c, &deletes, key, id, NULL, edit, seen, NULL);
      }
      continue;
    }
    if (!l)
      l = ensure_item(c, id, type, js_str(row, "name", ""));
    double localAt = js_num(l, NM_STATUS_AT, 0);
    if (status && (remoteAt > localAt || (remoteAt == localAt && !edit) || !parse_status(js_str(l, NM_STATUS, ""))) &&
        (status != nm_status(l) || remoteAt != localAt || !fld(l, NM_STATUS))) {
      set_s(l, NM_STATUS, statusWire[status]);
      set_n(l, NM_STATUS_AT, remoteAt);
      mark(c, l);
    }
    int pending = edit > 0 && localAt > 0 && (!status || localAt > remoteAt ||
                  (localAt == remoteAt && status != nm_status(l)));
    if (edit && !pending) {
      cJSON_DeleteItemFromObjectCaseSensitive(l, NM_LIBRARY_EDIT);
      mark(c, l);
    }
    if (js_bool(l, "removed", 1) || js_bool(l, "temp", 1)) {
      set_b(l, "removed", 0);
      set_b(l, "temp", 0);
      mark(c, l);
    }
    const char *k[] = { "name", "poster", "background", "logo" };
    for (unsigned i = 0; i < sizeof k / sizeof *k; i++) {
      const char *v = js_str(row, k[i], "");
      if (*v && !js_str(l, k[i], "")[0]) {
        set_s(l, k[i], v);
        mark(c, l);
      }
    }
    const cJSON *genres = js_arr(row, "genres");
    if (genres && genres->child && cJSON_GetArraySize(genres) <= 32 &&
        !cJSON_Compare(js_arr(l, "genres"), genres, 1)) {
      const cJSON *g;
      cJSON_ArrayForEach(g, genres)
        if (!cJSON_IsString(g) || strlen(g->valuestring) > 80)
          break;
      if (!g) {
        cJSON *copy = cJSON_Duplicate(genres, 1);
        if (copy) {
          int ok = fld(l, "genres") ? cJSON_ReplaceItemInObjectCaseSensitive(l, "genres", copy)
                                    : cJSON_AddItemToObject(l, "genres", copy);
          if (ok)
            mark(c, l);
          else
            cJSON_Delete(copy);
        }
      }
    }
    double rating = js_numstr(row, "imdb_rating", 0);
    if (rating > 0 && rating <= 10 && rating != js_numstr(l, "imdbRating", 0)) {
      set_n(l, "imdbRating", rating);
      mark(c, l);
    }
    if (added > 0 && js_num(l, "nvAddedAt", 0) != added) {
      set_n(l, "nvAddedAt", added);
      mark(c, l);
    }
    if (item_mtime(l) <= 0 && added > 0) {
      char iso[40];
      nm_ms_iso(added, iso, sizeof iso);
      set_s(l, "_mtime", iso);
      mark(c, l);
    }
  }
  if (!in->libCapped && cJSON_IsArray(in->rLib)) {
    cJSON_ArrayForEach(it, in->lib) {
      const char *id = js_str(it, "_id", ""), *type = js_str(it, "type", "movie");
      if (!*id)
        continue;
      double edit = js_num(it, NM_LIBRARY_EDIT, 0);
      lib_key(seen, sizeof seen, id, type);
      if (map_get(&present, seen))
        continue;
      int known = map_get(prevIds, seen) || map_get(prevIds, id); /* the older cache saved IDs without types */
      if (edit < 0 || (edit && known)) {
        cJSON_DeleteItemFromObjectCaseSensitive(it, NM_LIBRARY_EDIT);
        mark(c, it);
      }
      if (js_bool(it, "removed", 1) || js_bool(it, "temp", 0))
        continue;
      if (known) {
        set_b(it, "removed", 1);
        mark(c, it);
      }
    }
  }
  keep_seen(o, o->libIds, in->prevIds, &present, in->libCapped || !cJSON_IsArray(in->rLib));
  map_free(&present);
  flush_writes(c, &deletes);
}

static void push_library(Cx *c, Map *remote) {
  if (c->in->libCapped || !cJSON_IsArray(c->in->rLib))
    return;
  Writes adds = { "sync_push_library_items", NM_LIBRARY_EDIT, "p_items", 500, 0, NULL, NULL };
  const cJSON *it;
  cJSON_ArrayForEach(it, c->in->lib) {
    double edit = js_num(it, NM_LIBRARY_EDIT, 0);
    if (edit <= 0 || js_bool(it, "removed", 1) || js_bool(it, "temp", 0))
      continue;
    const char *id = js_str(it, "_id", ""), *type = js_str(it, "type", "movie");
    if (!*id || !strcmp(type, "other"))
      continue;
    const cJSON *row = map_get(remote, id);
    if (row && strcmp(type, js_str(row, "content_type", "movie")))
      row = NULL;
    char seen[300];
    lib_key(seen, sizeof seen, id, type);
    add_write(c, &adds, library_row(it, row, edit), id, NULL, edit, row ? NULL : seen, NULL);
  }
  flush_writes(c, &adds);
}

/* ---- watch progress: the newest row of each title decides where it stands here ------------------ */
static double prog_t(const cJSON *r) {
  double t = t_of(r, "last_watched");
  return t ? t : t_of(r, "updated_at");
}
static void prog_key(const char *id, int isEp, int se, int ep, char *out, size_t cap) {
  if (isEp)
    snprintf(out, cap, "%s_s%de%d", id, se, ep);
  else
    snprintf(out, cap, "%s", id);
}
static double prog_conflict_t(const cJSON *row) {
  double watched = prog_t(row), updated = t_of(row, "updated_at");
  return watched > updated ? watched : updated;
}
static void prog_identity(const cJSON *row, char *key, size_t cap) {
  int se = -1, ep = -1;
  int isEp = episode_coords(row, "season", "episode", &se, &ep);
  prog_key(js_str(row, "content_id", ""), isEp, se, ep, key, cap);
}
/* A watched event may arrive before or after its progress clear. Compare the
   playback clocks, never the upload time, and match an episode by coordinates. */
static double completed_at(Map *finished, const char *id, const char *key) {
  double root = t_of(map_get(finished, id), "watched_at");
  double episode = t_of(map_get(finished, key), "watched_at");
  return root > episode ? root : episode;
}
static void merge_prog(Cx *c, Map *saved) {
  const NmIn *in = c->in;
  Writes adds = { "sync_push_watch_progress", NM_PROGRESS_EDIT, "p_entries", NM_PROGRESS_WRITE_LIMIT, 0, NULL, NULL };
  Writes deletes = { "sync_delete_watch_progress", NM_PROGRESS_EDIT, "p_keys", NM_PROGRESS_WRITE_LIMIT, 0, NULL, NULL };
  const cJSON *row;
  cJSON *it, *keys = c->out->pKeys, *lookupKeys = cJSON_CreateArray();
  unsigned n = (unsigned)cJSON_GetArraySize(in->rProg);
  Map newest, logical, seen, server, deleted, finished, activity;
  map_init(&finished, (unsigned)cJSON_GetArraySize(in->rWat));
  map_init(&activity, (unsigned)cJSON_GetArraySize(in->rWat));
  cJSON_ArrayForEach(row, in->rWat) {
    const char *id = js_str(row, "content_id", "");
    double at = t_of(row, "watched_at");
    if (!*id || !(at > 0))
      continue;
    int se = -1, ep = -1;
    int isEp = episode_coords(row, "season", "episode", &se, &ep);
    char key[260], local[32];
    if (isEp)
      snprintf(local, sizeof local, "%d:%d", se, ep);
    else if (cJSON_IsNumber(fld(row, "season")) || cJSON_IsNumber(fld(row, "episode")))
      continue;
    else
      snprintf(local, sizeof local, "%s", NM_WATCHED_TITLE);
    const cJSON *l = map_get(&c->items, id);
    if (js_num(js_obj(l, NM_WATCHED_EDITS), local, 0) < -at)
      continue;
    prog_key(id, isEp, se, ep, key, sizeof key);
    if (at > t_of(map_get(&finished, key), "watched_at")) {
      cJSON *k = cJSON_CreateString(key);
      if (cJSON_AddItemToArray(lookupKeys, k))
        map_put(&finished, k->valuestring, (void *)row);
      else
        cJSON_Delete(k);
    }
    double last = t_of(map_get(&activity, id), "watched_at");
    if (at > last || (at == last && !isEp))
      map_put(&activity, id, (void *)row);
  }
  map_init(&newest, n);
  map_init(&logical, n);
  map_init(&server, n);
  map_init(&seen, (unsigned)cJSON_GetArraySize(in->prevP));
  set_of(&seen, in->prevP);
  map_init(&deleted, (unsigned)cJSON_GetArraySize(in->progDeleted));
  set_of(&deleted, in->progDeleted);
  cJSON_ArrayForEach(row, in->rProg) {
    const char *id = js_str(row, "content_id", "");
    if (!*id)
      continue;
    const cJSON *b = map_get(&newest, id);
    if (!b || prog_t(row) > prog_t(b))
      map_put(&newest, id, (void *)row);
    const char *serverKey = js_str(row, "progress_key", "");
    if (*serverKey) {
      const cJSON *prior = map_get(&server, serverKey);
      if (!prior || prog_conflict_t(row) > prog_conflict_t(prior))
        map_put(&server, serverKey, (void *)row);
    }
    char key[260];
    prog_identity(row, key, sizeof key);
    b = map_get(&logical, key);
    if (!b || prog_conflict_t(row) > prog_conflict_t(b)) {
      cJSON *k = cJSON_CreateString(key);
      if (!b)
        cJSON_AddItemToArray(keys, cJSON_CreateString(key));
      if (cJSON_AddItemToArray(lookupKeys, k))
        map_put(&logical, k->valuestring, (void *)row);
      else
        cJSON_Delete(k);
    }
  }
  cJSON_ArrayForEach(it, in->lib) {
    double stamp = js_num(it, NM_PROGRESS_EDIT, 0);
    cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state");
    const char *id = js_str(it, "_id", ""), *vid = js_str(s, "video_id", "");
    if (!*id || !*vid)
      continue;
    const char *storedKey = js_str(s, "nvProgressKey", "");
    int se = -1, ep = -1, isEp = episode_coords(s, "nvSeason", "nvEpisode", &se, &ep) ||
                                 vid_se(id, vid, &se, &ep);
    int isSeries = !strcmp(js_str(it, "type", ""), "series");
    if (isSeries && !isEp && !in->progCapped) {
      /* Older builds did not save the coordinates of opaque videos. Recover a unique exact match from the pull. */
      int season = -1, episode = -1;
      cJSON_ArrayForEach(row, in->rProg) {
        int rs, re;
        if (strcmp(id, js_str(row, "content_id", "")) || strcmp(vid, js_str(row, "video_id", "")) ||
            !episode_coords(row, "season", "episode", &rs, &re))
          continue;
        if (season >= 0 && (rs != season || re != episode)) {
          season = episode = -1;
          break;
        }
        season = rs;
        episode = re;
      }
      isEp = season >= 0;
      se = season;
      ep = episode;
    }
    char key[260];
    prog_key(id, isEp, se, ep, key, sizeof key);
    const cJSON *remote = map_get(&logical, key);
    const cJSON *exact = *storedKey ? map_get(&server, storedKey) : NULL;
    if (exact && !strcmp(id, js_str(exact, "content_id", ""))) {
      char exactKey[260];
      prog_identity(exact, exactKey, sizeof exactKey);
      if (!strcmp(exactKey, key))
        remote = exact;
    }
    if (in->progDeltaIncomplete || !cJSON_IsArray(in->rProg))
      continue;
    int explicitlyDeleted = ((!isSeries || isEp) && map_get(&deleted, key)) ||
                            (*storedKey && map_get(&deleted, storedKey));
    if (!remote && in->progCapped && !explicitlyDeleted)
      continue; /* other absent keys may be on a page we did not reach */
    double done = completed_at(&finished, id, key);
    /* A late watch mark can arrive in the same pull as the disappearance
       of its old position. Once observed it must not mask later removals. */
    int marked = isEp && done > t_of(map_get(&finished, id), "watched_at")
                   ? eps_has(s, se, ep) : js_num(s, "timesWatched", 0) > 0;
    int rewatch = done > 0 && js_num(s, "timeOffset", 0) > 0 &&
                  (stamp > done || (!marked && !explicitlyDeleted && t_of(s, "lastWatched") > done));
    if (!remote && !rewatch && (explicitlyDeleted || ((!isSeries || isEp) && map_get(&seen, key)) ||
                    (*storedKey && map_get(&seen, storedKey)) || (!in->prevP && !stamp))) {
      if (stamp)
        cJSON_DeleteItemFromObjectCaseSensitive(it, NM_PROGRESS_EDIT);
      if (js_num(s, "timeOffset", 0) > 0) {
        set_n(s, "timeOffset", 0);
        set_n(s, "duration", 0);
        set_s(s, "video_id", "");
        set_s(s, "lastWatched", "");
        set_progress_identity(s, "", -1, -1);
        mark(c, it);
      } else if (stamp)
        mark(c, it);
      continue;
    }
    if (!stamp || (isSeries && !isEp))
      continue; /* a series video with no reliable coordinates stays local */
    double edit = stamp < 0 ? -stamp : stamp, dur = js_num(s, "duration", 0);
    if ((dur > 0 && dur < 60000) || (stamp < 0 && !remote) ||
        (stamp > 0 && done >= edit) || (remote && (stamp > 0 ? prog_t(remote) : prog_conflict_t(remote)) >= edit)) {
      cJSON_DeleteItemFromObjectCaseSensitive(it, NM_PROGRESS_EDIT);
      mark(c, it);
      continue;
    }
    const char *pk = js_str(remote, "progress_key", "");
    if (!*pk)
      pk = key;
    if (remote && set_progress_identity(s, pk, se, ep))
      mark(c, it);
    if (stamp < 0) {
      add_write(c, &deletes, cJSON_CreateString(pk), id, NULL, stamp, key, pk);
      continue;
    }
    cJSON *r = cJSON_CreateObject();
    cJSON_AddStringToObject(r, "content_id", id);
    cJSON_AddStringToObject(r, "content_type", js_str(it, "type", "movie"));
    cJSON_AddStringToObject(r, "video_id", vid);
    if (isEp) {
      cJSON_AddNumberToObject(r, "season", se);
      cJSON_AddNumberToObject(r, "episode", ep);
    } else {
      cJSON_AddNullToObject(r, "season");
      cJSON_AddNullToObject(r, "episode");
    }
    cJSON_AddNumberToObject(r, "position", (double)(long long)js_num(s, "timeOffset", 0));
    cJSON_AddNumberToObject(r, "duration", (double)(long long)dur);
    cJSON_AddNumberToObject(r, "last_watched", edit);
    cJSON_AddStringToObject(r, "progress_key", pk);
    add_write(c, &adds, r, id, NULL, stamp, remote ? NULL : key, NULL);
  }
  cJSON_ArrayForEach(row, in->rProg) {
    const char *id = js_str(row, "content_id", "");
    if (!*id || map_get(&newest, id) != row)
      continue;
    double t = prog_t(row);
    cJSON *l = ensure_item(c, id, js_str(row, "content_type", "movie"), NULL);
    cJSON *s = state_of(l);
    double previous = t_of(s, "lastWatched");
    if (js_num(l, NM_PROGRESS_EDIT, 0) || t < previous || t <= 0)
      continue;
    const char *vid = js_str(row, "video_id", "");
    char v[200];
    if (!strncmp(vid, EP_PREFIX, strlen(EP_PREFIX)))
      snprintf(v, sizeof v, "%s:%s", id, vid + strlen(EP_PREFIX));
    else if (*vid)
      snprintf(v, sizeof v, "%s", vid);
    else if (cJSON_IsNumber(fld(row, "season")))
      snprintf(v, sizeof v, "%s:%d:%d", id, (int)js_num(row, "season", 0), (int)js_num(row, "episode", 0));
    else
      snprintf(v, sizeof v, "%s", id);
    double pos = js_num(row, "position_ms", js_num(row, "position", 0)),
           dur = js_num(row, "duration_ms", js_num(row, "duration", 0));
    int se = -1, ep = -1;
    episode_coords(row, "season", "episode", &se, &ep);
    int identityChanged = set_progress_identity(s, js_str(row, "progress_key", ""), se, ep);
    if (identityChanged)
      mark(c, l);
    int moved = strcmp(v, js_str(s, "video_id", "")) || pos != js_num(s, "timeOffset", 0);
    if (t == previous && !moved && dur == js_num(s, "duration", 0))
      continue;
    /* Like local playback, a new position after removal can resume without saving the title.
       A replayed row or metadata update cannot undo the removal. The separate dismissal still applies. */
    double modified = item_mtime(l);
    if (pos > 0 && moved && t > previous && t > modified && js_bool(l, "removed", 0) && !js_bool(l, "temp", 0))
      set_b(l, "temp", 1);
    char iso[40];
    nm_ms_iso(t, iso, sizeof iso);
    set_s(s, "video_id", v);
    set_n(s, "timeOffset", pos);
    set_n(s, "duration", dur);
    set_s(s, "lastWatched", iso);
    if (modified < t)
      set_s(l, "_mtime", iso);
    mark(c, l);
  }
  cJSON_ArrayForEach(it, in->lib) {
    const char *id = js_str(it, "_id", "");
    cJSON *state = cJSON_GetObjectItemCaseSensitive(it, "state");
    const cJSON *watched = map_get(&activity, id);
    double last = t_of(state, "lastWatched"), at = t_of(watched, "watched_at");
    double pos = js_num(state, "timeOffset", 0), duration = js_num(state, "duration", 0);
    double root = t_of(map_get(&finished, id), "watched_at");
    if (root > 0 && root >= last && root >= js_num(it, NM_PROGRESS_EDIT, 0) && *js_str(state, "video_id", "")) {
      /* A whole-title completion must not seed an Up next recommendation. */
      char iso[40];
      nm_ms_iso(root, iso, sizeof iso);
      set_s(state, "lastWatched", iso);
      set_s(state, "video_id", "");
      set_progress_identity(state, "", -1, -1);
      set_n(state, "timeOffset", 0);
      mark(c, it);
      pos = 0;
    } else if (at && pos > 0 && at >= last) {
      int se = -1, ep = -1;
      int isEp = episode_coords(state, "nvSeason", "nvEpisode", &se, &ep) ||
                 vid_se(id, js_str(state, "video_id", ""), &se, &ep);
      char key[260];
      prog_key(id, isEp, se, ep, key, sizeof key);
      double done = completed_at(&finished, id, key);
      if (done > 0 && done >= last && done >= js_num(it, NM_PROGRESS_EDIT, 0)) {
        char iso[40];
        nm_ms_iso(done, iso, sizeof iso);
        set_n(state, "timeOffset", 0);
        set_s(state, "lastWatched", iso);
        mark(c, it);
        pos = 0;
      }
    }
    const cJSON *membership = map_get(saved, id);
    if (!membership || strcmp(js_str(membership, "content_type", "movie"), js_str(it, "type", "")) ||
        in->libCapped || in->progDeltaIncomplete || in->watCapped ||
        !cJSON_IsArray(in->rWat) || !cJSON_IsArray(in->rProg))
      continue;
    /* Only observed activity can create a write. A cached badge or a saved
       title by itself is never evidence of a new play. */
    if (pos > 0 && last > at && prog_t(map_get(&newest, id)) == last) {
      int movie = !strcmp(js_str(it, "type", ""), "movie");
      /* Match lib_progress: a last save during the finale's credits isn't a rewatch. */
      int nearEnd = duration > 0 && pos >= duration * 0.9;
      if ((movie || !nearEnd) && nm_status_activity(it, last, movie && nearEnd))
        mark(c, it);
    } else if (at > 0 && (pos <= 0 || at >= last) &&
               nm_status_activity(it, at, !cJSON_IsNumber(fld(watched, "episode"))))
      mark(c, it);
  }
  map_free(&activity);
  map_free(&finished);
  /* Retire authoritative deletes even when other absences remain ambiguous. */
  const cJSON *previous;
  cJSON_ArrayForEach(previous, in->prevP)
    if (cJSON_IsString(previous) && !map_get(&logical, previous->valuestring)) {
      int complete = !in->progDeltaIncomplete && cJSON_IsArray(in->rProg) &&
                     (!in->progCapped || map_get(&deleted, previous->valuestring));
      if (complete)
        c->out->retired = 1;
      else
        cJSON_AddItemToArray(keys, cJSON_Duplicate(previous, 1));
    }
  map_free(&deleted);
  map_free(&seen);
  map_free(&logical);
  map_free(&server);
  map_free(&newest);
  cJSON_Delete(lookupKeys);
  flush_writes(c, &deletes);
  flush_writes(c, &adds);
}

/* ---- watched: movies by timesWatched, episodes by state.nvEps ("S:E") ---------------------------- */
static cJSON *w_row(const char *id, const char *type, const char *title, int isEp, int se, int ep, double at) {
  cJSON *r = cJSON_CreateObject();
  cJSON_AddStringToObject(r, "content_id", id);
  if (type) {
    cJSON_AddStringToObject(r, "content_type", type);
    cJSON_AddStringToObject(r, "title", title);
    cJSON_AddNumberToObject(r, "watched_at", at);
  }
  if (isEp) {
    cJSON_AddNumberToObject(r, "season", se);
    cJSON_AddNumberToObject(r, "episode", ep);
  } else {
    cJSON_AddNullToObject(r, "season");
    cJSON_AddNullToObject(r, "episode");
  }
  return r;
}
static void w_key(char *out, size_t cap, const char *id, int isEp, int se, int ep) {
  if (isEp)
    snprintf(out, cap, "%s|%d|%d", id, se, ep);
  else
    snprintf(out, cap, "%s", id);
}
static void w_local_key(char *out, size_t cap, int isEp, int se, int ep) {
  if (isEp)
    snprintf(out, cap, "%d:%d", se, ep);
  else
    snprintf(out, cap, "%s", NM_WATCHED_TITLE);
}
static void w_set(Cx *c, cJSON *l, int isEp, int se, int ep, int on) {
  cJSON *s = state_of(l);
  int here = isEp ? eps_has(s, se, ep) : js_num(s, "timesWatched", 0) > 0;
  if (here == on)
    return;
  if (isEp)
    eps_set(s, se, ep, on);
  else
    set_n(s, "timesWatched", on);
  mark(c, l);
}
static void merge_watched(Cx *c) {
  const NmIn *in = c->in;
  cJSON *keys = c->out->wKeys, *lookupKeys = cJSON_CreateArray();
  Writes adds = { "sync_push_watched_items", NM_WATCHED_EDITS, "p_items", 500, 0, NULL, NULL };
  Writes deletes = { "sync_delete_watched_items", NM_WATCHED_EDITS, "p_keys", 500, 0, NULL, NULL };
  const cJSON *row;
  cJSON *it;
  char key[260], local[24];
  Map remote;
  map_init(&remote, (unsigned)cJSON_GetArraySize(in->rWat));
  cJSON_ArrayForEach(row, in->rWat) {
    const char *id = js_str(row, "content_id", "");
    if (!*id)
      continue;
    const cJSON *se = fld(row, "season"), *ep = fld(row, "episode");
    int isEp = cJSON_IsNumber(se) && cJSON_IsNumber(ep), sn = isEp ? se->valueint : 0, en = isEp ? ep->valueint : 0;
    w_key(key, sizeof key, id, isEp, sn, en);
    const cJSON *old = map_get(&remote, key);
    if (old && t_of(old, "watched_at") >= t_of(row, "watched_at"))
      continue;
    cJSON *k = cJSON_CreateString(key);
    cJSON_AddItemToArray(lookupKeys, k);
    map_put(&remote, k->valuestring, (void *)row);
  }
  cJSON_ArrayForEach(row, in->rWat) {
    const char *id = js_str(row, "content_id", "");
    if (!*id)
      continue;
    const cJSON *se = fld(row, "season"), *ep = fld(row, "episode");
    int isEp = cJSON_IsNumber(se) && cJSON_IsNumber(ep), sn = isEp ? se->valueint : 0, en = isEp ? ep->valueint : 0;
    w_key(key, sizeof key, id, isEp, sn, en);
    if (map_get(&remote, key) != row)
      continue;
    cJSON_AddItemToArray(keys, cJSON_CreateString(key));
    const char *type = js_str(row, "content_type", "movie");
    cJSON *l = ensure_item(c, id, type, row_str2(row, "title", "name"));
    cJSON *edits = cJSON_GetObjectItemCaseSensitive(l, NM_WATCHED_EDITS);
    w_local_key(local, sizeof local, isEp, sn, en);
    double stamp = js_num(edits, local, 0), watched = t_of(row, "watched_at");
    if (stamp && (in->watCapped || (stamp < 0 ? -stamp : stamp) > watched)) {
      if (!in->watCapped) {
        if (stamp < 0)
          add_write(c, &deletes, w_row(id, NULL, NULL, isEp, sn, en, 0), id, local, stamp, key, NULL);
        else
          add_write(c, &adds, w_row(id, type, row_str2(row, "title", "name"), isEp, sn, en, stamp),
                    id, local, stamp, NULL, NULL);
      }
      continue;
    }
    if (stamp) {
      cJSON_DeleteItemFromObjectCaseSensitive(edits, local);
      mark(c, l);
    }
    w_set(c, l, isEp, sn, en, 1);
    cJSON *state = state_of(l);
    if (watched > js_num(state, NM_SEEN_AT, 0)) {
      set_n(state, NM_SEEN_AT, watched);
      mark(c, l);
    }
  }
  cJSON_ArrayForEach(row, in->prevW) {
    if (!cJSON_IsString(row) || map_get(&remote, row->valuestring))
      continue;
    if (in->watCapped || !cJSON_IsArray(in->rWat)) {
      cJSON_AddItemToArray(keys, cJSON_Duplicate(row, 1));
      continue;
    }
    c->out->retired = 1;
    char id[200];
    int se = 0, ep = 0;
    snprintf(id, sizeof id, "%s", row->valuestring);
    char *bar = strchr(id, '|');
    int isEp = bar && sscanf(bar, "|%d|%d", &se, &ep) == 2;
    if (bar)
      *bar = 0;
    cJSON *l = map_get(&c->items, id);
    w_local_key(local, sizeof local, isEp, se, ep);
    if (l) {
      cJSON *edits = cJSON_GetObjectItemCaseSensitive(l, NM_WATCHED_EDITS);
      if (js_num(edits, local, 0)) {
        cJSON_DeleteItemFromObjectCaseSensitive(edits, local);
        mark(c, l);
      }
      w_set(c, l, isEp, se, ep, 0);
    }
  }
  cJSON_ArrayForEach(it, in->lib) {
    const char *id = js_str(it, "_id", ""), *type = js_str(it, "type", "movie");
    cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state");
    if (js_arr(s, "nvEps") && (js_str(s, "watched", "")[0] || js_arr(s, "watchedEpisodes"))) {
      /* Older builds also encoded the same flags in Stremio's bitfield, which cannot track a phone removal. */
      cJSON_DeleteItemFromObjectCaseSensitive(s, "watched");
      cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
      mark(c, it);
    }
    if (!*id || in->watCapped || !cJSON_IsArray(in->rWat))
      continue;
    cJSON *edits = cJSON_GetObjectItemCaseSensitive(it, NM_WATCHED_EDITS), *e = edits ? edits->child : NULL;
    while (e) {
      cJSON *next = e->next;
      int se = 0, ep = 0, isEp = sscanf(e->string, "%d:%d", &se, &ep) == 2;
      if (cJSON_IsNumber(e) && (isEp || !strcmp(e->string, NM_WATCHED_TITLE))) {
        double stamp = e->valuedouble;
        w_key(key, sizeof key, id, isEp, se, ep);
        if (!map_get(&remote, key)) {
          if (stamp < 0) {
            cJSON_Delete(cJSON_DetachItemViaPointer(edits, e));
            mark(c, it);
          } else if (stamp > 0) {
            add_write(c, &adds, w_row(id, isEp ? "series" : type, js_str(it, "name", ""), isEp, se, ep, stamp),
                      id, e->string, stamp, key, NULL);
          }
        }
      }
      e = next;
    }
  }
  map_free(&remote);
  cJSON_Delete(lookupKeys);
  flush_writes(c, &deletes);
  flush_writes(c, &adds);
}

static void sync_key(NmCollection collection, const cJSON *row, int forServer, char *out, size_t cap) {
  const char *id = js_str(row, "content_id", "");
  if (collection == NM_LIBRARY) {
    lib_key(out, cap, id, js_str(row, "content_type", "movie"));
  } else if (collection == NM_PROGRESS) {
    const char *key = js_str(row, "progress_key", "");
    if (*key && (forServer || !*id))
      snprintf(out, cap, "%s", key);
    else
      prog_identity(row, out, cap);
  } else {
    const cJSON *se = fld(row, "season"), *ep = fld(row, "episode");
    int episode = cJSON_IsNumber(se) && cJSON_IsNumber(ep);
    w_key(out, cap, id, episode, episode ? se->valueint : 0, episode ? ep->valueint : 0);
  }
}

static int remember(cJSON *history, Map *seen, const char *key) {
  if (map_get(seen, key))
    return 1;
  cJSON *value = cJSON_CreateString(key);
  if (!cJSON_AddItemToArray(history, value)) {
    cJSON_Delete(value);
    return 0;
  }
  map_put(seen, value->valuestring, value);
  return 1;
}

/* Library events from older servers can lack the new fields. Keep the
   snapshot's metadata for the next status upsert, and use the freshest clock. */
static cJSON *library_delta(const cJSON *snapshot, const cJSON *event) {
  cJSON *merged = cJSON_Duplicate(event, 1);
  if (!merged)
    return NULL;
  int keep = parse_status(js_str(snapshot, "status", "")) &&
             (!parse_status(js_str(event, "status", "")) ||
              js_numstr(snapshot, "status_updated_at", 0) > js_numstr(event, "status_updated_at", 0));
  if (keep) {
    cJSON_DeleteItemFromObjectCaseSensitive(merged, "status");
    cJSON_DeleteItemFromObjectCaseSensitive(merged, "status_updated_at");
  }
  const cJSON *field;
  cJSON_ArrayForEach(field, snapshot) {
    if (!field->string || fld(merged, field->string))
      continue;
    cJSON *copy = cJSON_Duplicate(field, 1);
    if (!cJSON_AddItemToObject(merged, field->string, copy)) {
      cJSON_Delete(copy);
      cJSON_Delete(merged);
      return NULL;
    }
  }
  return merged;
}

cJSON *nm_reconcile_delta(NmCollection collection, const cJSON *snapshot, const cJSON *events, cJSON *history,
                          cJSON *acknowledgedDeletes, cJSON *deleted) {
  Map latest, seen, acknowledged;
  map_init(&latest, (unsigned)cJSON_GetArraySize(events));
  map_init(&seen, (unsigned)cJSON_GetArraySize(history));
  set_of(&seen, history);
  map_init(&acknowledged, (unsigned)cJSON_GetArraySize(acknowledgedDeletes));
  set_of(&acknowledged, acknowledgedDeletes);
  cJSON *keys = cJSON_CreateArray(), *rows = cJSON_CreateArray();
  const cJSON *row;
  char key[300];
  cJSON_ArrayForEach(row, events) {
    sync_key(collection, row, 1, key, sizeof key);
    const char *op = js_str(row, "operation", "");
    if ((!js_str(row, "content_id", "")[0] && (collection != NM_PROGRESS || strcmp(op, "delete"))) ||
        (collection == NM_PROGRESS && !js_str(row, "progress_key", "")[0]) ||
        (collection == NM_LIBRARY && !js_str(row, "content_type", "")[0]) ||
        (strcmp(op, "upsert") && strcmp(op, "delete")))
      goto fail;
    cJSON *k = cJSON_CreateString(key);
    if (!cJSON_AddItemToArray(keys, k)) {
      cJSON_Delete(k);
      goto fail;
    }
    const cJSON *previous = map_get(&latest, key);
    if (!previous || js_num(row, "event_id", 0) > js_num(previous, "event_id", 0))
      map_put(&latest, k->valuestring, (void *)row);
    if (!strcmp(op, "upsert"))
      map_put(&acknowledged, k->valuestring, NULL); /* a subsequent server incarnation can be deleted again */
  }
  cJSON_ArrayForEach(row, events) {
    sync_key(collection, row, 1, key, sizeof key);
    if (map_get(&acknowledged, key))
      continue; /* the TV already applied this removal when its write was acknowledged */
    int removed = deleted && map_get(&latest, key) == row && !strcmp(js_str(row, "operation", ""), "delete");
    if (removed)
      cJSON_AddItemToArray(deleted, cJSON_CreateString(key));
    char serverKey[300];
    snprintf(serverKey, sizeof serverKey, "%s", key);
    sync_key(collection, row, 0, key, sizeof key);
    if (removed && strcmp(serverKey, key))
      cJSON_AddItemToArray(deleted, cJSON_CreateString(key));
    if (!remember(history, &seen, key))
      goto fail;
  }
  cJSON_ArrayForEach(row, snapshot) {
    sync_key(collection, row, 1, key, sizeof key);
    if (map_get(&latest, key)) {
      if (map_get(&acknowledged, key))
        continue;
      const cJSON *event = map_get(&latest, key);
      int upsert = !strcmp(js_str(event, "operation", ""), "upsert");
      if (upsert && collection == NM_LIBRARY) {
        cJSON *merged = library_delta(row, event);
        if (!cJSON_AddItemToArray(rows, merged)) {
          cJSON_Delete(merged);
          goto fail;
        }
        /* Keep the existing key storage alive and suppress the sparse copy. */
        cJSON *k = cJSON_CreateString(key);
        if (!cJSON_AddItemToArray(keys, k)) {
          cJSON_Delete(k);
          goto fail;
        }
        map_put(&latest, k->valuestring, merged);
      }
      int removed = deleted && !upsert;
      sync_key(collection, row, 0, key, sizeof key);
      if (removed)
        cJSON_AddItemToArray(deleted, cJSON_CreateString(key));
      if (!remember(history, &seen, key))
        goto fail;
    } else {
      cJSON *copy = cJSON_Duplicate(row, 1);
      if (!cJSON_AddItemToArray(rows, copy)) {
        cJSON_Delete(copy);
        goto fail;
      }
    }
  }
  cJSON_ArrayForEach(row, events) {
    sync_key(collection, row, 1, key, sizeof key);
    if (map_get(&latest, key) == row && !strcmp(js_str(row, "operation", ""), "upsert")) {
      cJSON *copy = cJSON_Duplicate(row, 1);
      if (!cJSON_AddItemToArray(rows, copy)) {
        cJSON_Delete(copy);
        goto fail;
      }
    }
  }
  /* Carry acknowledgements through a partial delta, except where a server upsert superseded them. */
  if (acknowledgedDeletes) {
    cJSON *ack = acknowledgedDeletes->child;
    while (ack) {
      cJSON *next = ack->next;
      if (cJSON_IsString(ack) && !map_get(&acknowledged, ack->valuestring))
        cJSON_Delete(cJSON_DetachItemViaPointer(acknowledgedDeletes, ack));
      ack = next;
    }
  }
  goto done;
fail:
  cJSON_Delete(rows);
  rows = NULL;
done:
  cJSON_Delete(keys);
  map_free(&seen);
  map_free(&latest);
  map_free(&acknowledged);
  return rows;
}

void nm_merge(const NmIn *in, NmOut *o) {
  memset(o, 0, sizeof *o);
  o->libIds = cJSON_CreateArray();
  o->wKeys = cJSON_CreateArray();
  o->pKeys = cJSON_CreateArray();
  Cx c;
  memset(&c, 0, sizeof c);
  c.in = in;
  c.out = o;
  c.nextWrite = &o->writes;
  unsigned nl = (unsigned)cJSON_GetArraySize(in->lib);
  map_init(&c.items, nl + 256);
  map_init(&c.chg, 256);
  cJSON *it;
  cJSON_ArrayForEach(it, in->lib) {
    const char *id = js_str(it, "_id", NULL);
    if (id)
      map_put(&c.items, id, it);
  }
  Map remote, prevIds;
  const cJSON *row;
  map_init(&remote, in->rLib ? (unsigned)cJSON_GetArraySize(in->rLib) : 8);
  cJSON_ArrayForEach(row, in->rLib) {
    const char *id = js_str(row, "content_id", NULL);
    if (id && *id) {
      const cJSON *local = map_get(&c.items, id);
      const cJSON *old = map_get(&remote, id);
      if (!old || !strcmp(js_str(local, "type", ""), js_str(row, "content_type", "movie")))
        map_put(&remote, id, (void *)row);
    }
  }
  map_init(&prevIds, in->prevIds ? (unsigned)cJSON_GetArraySize(in->prevIds) : 8);
  set_of(&prevIds, in->prevIds);
  merge_lib(&c, &remote, &prevIds);
  merge_prog(&c, &remote);
  merge_watched(&c);
  push_library(&c, &remote);
  map_free(&remote);
  map_free(&prevIds);
  map_free(&c.items);
  map_free(&c.chg);
}
void nm_out_free(NmOut *o) {
  free(o->changed);
  while (o->writes) {
    NmWrite *w = o->writes;
    o->writes = w->next;
    free(w->body);
    free_edits(w->edits);
    free(w);
  }
  cJSON_Delete(o->libIds);
  cJSON_Delete(o->wKeys);
  cJSON_Delete(o->pKeys);
  memset(o, 0, sizeof *o);
}
