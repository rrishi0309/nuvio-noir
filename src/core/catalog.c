#include "core/catalog.h"
#include "core/json.h"
#include "core/stremio.h"
#include <ctype.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const DiscoverGenre movieGenres[] = {
  {28, "Action"}, {12, "Adventure"}, {16, "Animation"}, {35, "Comedy"}, {80, "Crime"},
  {99, "Documentary"}, {18, "Drama"}, {10751, "Family"}, {14, "Fantasy"}, {36, "History"},
  {27, "Horror"}, {10402, "Music"}, {9648, "Mystery"}, {10749, "Romance"}, {878, "Science Fiction"},
  {10770, "TV Movie"}, {53, "Thriller"}, {10752, "War"}, {37, "Western"}
};
static const DiscoverGenre tvGenres[] = {
  {10759, "Action & Adventure"}, {16, "Animation"}, {35, "Comedy"}, {80, "Crime"}, {99, "Documentary"},
  {18, "Drama"}, {10751, "Family"}, {10762, "Kids"}, {9648, "Mystery"}, {10763, "News"}, {10764, "Reality"},
  {10765, "Sci-Fi & Fantasy"}, {10766, "Soap"}, {10767, "Talk"}, {10768, "War & Politics"}, {37, "Western"}
};

const DiscoverGenre *discover_genres(int tv, int *count) {
  *count = tv ? (int)(sizeof tvGenres / sizeof *tvGenres) : (int)(sizeof movieGenres / sizeof *movieGenres);
  return tv ? tvGenres : movieGenres;
}

int discover_path(char *out, size_t cap, const DiscoverQuery *q, const char *lang, int page) {
  const char *sort = "popularity.desc";
  switch (q->order) {
  case CAT_ORDER_TMDB:
    sort = "vote_average.desc";
    break;
  case CAT_ORDER_VOTES:
    sort = "vote_count.desc";
    break;
  case CAT_ORDER_YEAR:
    sort = q->tv ? "first_air_date.desc" : "primary_release_date.desc";
    break;
  default:
    break;
  }
  if (page < 1 || page > 500 || q->year < 0 || q->year > 9999 || q->minScore < 0 || q->minScore > 10 ||
      q->minVotes < 0 || q->minRuntime < 0 || q->maxRuntime < 0 ||
      (q->maxRuntime && q->minRuntime > q->maxRuntime))
    return 0;
  if (q->genre) {
    int count, i = 0;
    const DiscoverGenre *genres = discover_genres(q->tv, &count);
    while (i < count && genres[i].id != q->genre)
      i++;
    if (i == count)
      return 0;
  }
  if (!lang || !*lang || strlen(lang) > 15 ||
      lang[strspn(lang, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-0123456789")])
    lang = "en";
  int n = snprintf(out, cap, "/discover/%s?include_adult=false&sort_by=%s&language=%s&page=%d",
                   q->tv ? "tv" : "movie", sort, lang, page);
  if (n < 0 || (size_t)n >= cap)
    return 0;
  const char *names[] = { "with_genres", q->tv ? "first_air_date_year" : "primary_release_year",
                          "vote_average.gte", "vote_count.gte", "with_runtime.gte", "with_runtime.lte" };
  int vals[] = { q->genre, q->year, q->minScore, q->minVotes, q->minRuntime, q->maxRuntime };
  size_t used = (size_t)n;
  for (size_t i = 0; i < sizeof vals / sizeof *vals; i++) {
    if (!vals[i])
      continue;
    n = snprintf(out + used, cap - used, "&%s=%d", names[i], vals[i]);
    if (n < 0 || (size_t)n >= cap - used)
      return 0;
    used += (size_t)n;
  }
  return 1;
}

cJSON *discover_preset(const DiscoverQuery *q) {
  /* Runtime sorting requires supplied durations and is local to the loaded results. */
  int order = q->order == CAT_ORDER_RUNTIME ? CAT_ORDER_POPULARITY : q->order;
  cJSON *p = cJSON_CreateObject();
  if (!p || !cJSON_AddNumberToObject(p, "order", order) || !cJSON_AddNumberToObject(p, "genre", q->genre) ||
      !cJSON_AddNumberToObject(p, "year", q->year) || !cJSON_AddNumberToObject(p, "score", q->minScore) ||
      !cJSON_AddNumberToObject(p, "votes", q->minVotes) || !cJSON_AddNumberToObject(p, "min", q->minRuntime) ||
      !cJSON_AddNumberToObject(p, "max", q->maxRuntime)) {
    cJSON_Delete(p);
    return NULL;
  }
  return p;
}

DiscoverQuery discover_restore(const cJSON *preset, int tv) {
  const DiscoverQuery defaults = { .tv = tv, .order = CAT_ORDER_POPULARITY };
  DiscoverQuery q = defaults;
  const char *fields[] = { "order", "genre", "year", "score", "votes", "min", "max" };
  int order;
  int *values[] = { &order, &q.genre, &q.year, &q.minScore, &q.minVotes, &q.minRuntime, &q.maxRuntime };
  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(preset, fields[i]);
    if (!cJSON_IsNumber(v) || v->valueint != v->valuedouble || v->valueint < 0 || v->valueint > 9999)
      return defaults;
    *values[i] = v->valueint;
  }
  char path[384];
  if (order < CAT_ORDER_POPULARITY || order > CAT_ORDER_YEAR || !discover_path(path, sizeof path, &q, "en", 1))
    return defaults;
  q.order = (CatalogOrder)order;
  return q;
}

static double number(const cJSON *meta, const char *key, double min, double max, double fallback) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(meta, key);
  double d;
  if (cJSON_IsNumber(v))
    d = v->valuedouble;
  else if (cJSON_IsString(v) && isdigit((unsigned char)v->valuestring[0])) {
    const char *s = v->valuestring;
    size_t digits = strspn(s, "0123456789");
    if (s[digits] == '.' && isdigit((unsigned char)s[digits + 1]))
      digits += 1 + strspn(s + digits + 1, "0123456789");
    if (s[digits])
      return fallback;
    d = strtod(s, NULL);
  } else
    return fallback;
  return isfinite(d) && d >= min && d <= max ? d : fallback;
}

static int year_prefix(const char *s) {
  if (strspn(s, "0123456789") != 4)
    return 0;
  int year = atoi(s);
  if (year < 1800)
    return 0;
  const char *tail = s + 4;
  tail += strspn(tail, " ");
  if (!*tail)
    return year;
  if (*tail == '-')
    tail++;
  else if (!strncmp(tail, "–", strlen("–")))
    tail += strlen("–");
  else
    return 0;
  tail += strspn(tail, " ");
  size_t digits = strspn(tail, "0123456789");
  if (!*tail || (digits == 4 && !tail[4]))
    return year; /* an ongoing or a completed series */
  if (digits == 2 && tail[2] == '-' && strspn(tail + 3, "0123456789") == 2 && !tail[5])
    return year;
  return 0;
}

void catalog_metrics_read(CatalogMetrics *out, const cJSON *meta) {
  double votes = number(meta, "vote_count", 0, INT_MAX, -1);
  double popularity = number(meta, "popularity", 0, 1e12, -1);
  double year = number(meta, "year", 1800, 9999, 0);
  int runtime = (int)number(meta, "runtime", 1, 1440, 0);
  if (!runtime)
    runtime = sb_runtime_min(js_str(meta, "runtime", ""));
  if (!year)
    year = year_prefix(js_str(meta, "year", js_str(meta, "releaseInfo", "")));
  *out = (CatalogMetrics){
    .imdbScore = (float)number(meta, "imdbRating", 1, 10, 0),
    .tmdbScore = (float)number(meta, "tmdbRating", 0.1, 10, 0),
    .popularity = popularity >= 0 ? popularity : 0,
    .votes = votes >= 0 ? (int)votes : 0,
    .year = (short)year,
    .runtime = runtime <= 1440 ? (short)runtime : 0,
    .hasPopularity = popularity >= 0,
    .hasVotes = votes >= 0 && floor(votes) == votes
  };
}

void catalog_metrics_write(cJSON *meta, const CatalogMetrics *m) {
  if (m->imdbScore > 0)
    cJSON_AddNumberToObject(meta, "imdbRating", m->imdbScore);
  if (m->tmdbScore > 0)
    cJSON_AddNumberToObject(meta, "tmdbRating", m->tmdbScore);
  if (m->year)
    cJSON_AddNumberToObject(meta, "year", m->year);
  if (m->runtime)
    cJSON_AddNumberToObject(meta, "runtime", m->runtime);
  if (m->hasPopularity)
    cJSON_AddNumberToObject(meta, "popularity", m->popularity);
  if (m->hasVotes)
    cJSON_AddNumberToObject(meta, "vote_count", m->votes);
}

static void tmdb_art(char *out, size_t cap, const char *size, const char *path) {
  size_t len = strlen(path);
#if SB_PREVIEW
  const char *base = getenv("SB_TMDB");
  if (base && getenv("SB_CLEAN_SHOT") && !strncmp(base, "http://127.0.0.1:", 17) && path[0] == '/') {
    snprintf(out, cap, "%s%s", base, path);
    return;
  }
#endif
  if (len > 1 && len < 256 && *path == '/' &&
      strspn(path + 1, "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ._-") == len - 1)
    snprintf(out, cap, "https://image.tmdb.org/t/p/%s%s", size, path);
}

ItemList *discover_parse(const cJSON *body, int tv, int page, int *totalPages) {
  const cJSON *results = js_arr(body, "results"), *m;
  double pages = number(body, "total_pages", 0, INT_MAX, -1);
  if (!results || number(body, "page", 1, 500, 0) != page || pages < 0 || floor(pages) != pages)
    return NULL;
  *totalPages = pages > 500 ? 500 : (int)pages;
  ItemList *l = calloc(1, sizeof *l);
  if (!l)
    return NULL;
  l->total = cJSON_GetArraySize(results);
  int keep = l->total < CATALOG_GRID_LIMIT ? l->total : CATALOG_GRID_LIMIT;
  if (keep && !(l->items = calloc((size_t)keep, sizeof *l->items))) {
    free(l);
    return NULL;
  }
  cJSON_ArrayForEach(m, results) {
    if (l->n == keep)
      break;
    double id = number(m, "id", 1, INT_MAX, 0);
    const char *name = js_str(m, tv ? "name" : "title", js_str(m, tv ? "original_name" : "original_title", ""));
    if (!id || floor(id) != id || !*name)
      continue;
    Item *it = &l->items[l->n++];
    snprintf(it->id, sizeof it->id, "tmdb:%d", (int)id);
    snprintf(it->type, sizeof it->type, "%s", tv ? "series" : "movie");
    snprintf(it->name, sizeof it->name, "%s", name);
    snprintf(it->description, sizeof it->description, "%s", js_str(m, "overview", ""));
    tmdb_art(it->poster, sizeof it->poster, "w342", js_str(m, "poster_path", ""));
    tmdb_art(it->background, sizeof it->background, "w780", js_str(m, "backdrop_path", ""));
    catalog_metrics_read(&it->catalog, m);
    it->catalog.year = (short)year_prefix(js_str(m, tv ? "first_air_date" : "release_date", ""));
    it->catalog.tmdbScore = it->catalog.hasVotes && it->catalog.votes > 0
                            ? (float)number(m, "vote_average", 0.1, 10, 0) : 0;
    if (it->catalog.year)
      snprintf(it->metaLine, sizeof it->metaLine, "%d", it->catalog.year);
  }
  return l;
}

static double metric(const CatalogMetrics *m, CatalogOrder order) {
  switch (order) {
  case CAT_ORDER_POPULARITY:
    return m->hasPopularity ? m->popularity : -1;
  case CAT_ORDER_TMDB:
    return m->tmdbScore > 0 ? m->tmdbScore : -1;
  case CAT_ORDER_VOTES:
    return m->hasVotes ? m->votes : -1;
  case CAT_ORDER_YEAR:
    return m->year ? m->year : -1;
  case CAT_ORDER_RUNTIME:
    return m->runtime ? m->runtime : -1;
  case CAT_ORDER_IMDB:
    return m->imdbScore > 0 ? m->imdbScore : -1;
  default:
    return -1;
  }
}

int catalog_has_order(const CatalogMetrics *m, CatalogOrder order) {
  return metric(m, order) >= 0;
}

/* Keep numbered channels and sequels together. Compare digit runs by length
   first so even a long provider identifier cannot overflow a machine integer. */
static int compare_names(const char *a, const char *b) {
  while (*a && *b) {
    if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
      while (*a == '0')
        a++;
      while (*b == '0')
        b++;
      size_t na = strspn(a, "0123456789"), nb = strspn(b, "0123456789");
      if (na != nb)
        return na < nb ? -1 : 1;
      int d = memcmp(a, b, na);
      if (d)
        return d;
      a += na;
      b += nb;
    } else {
      int d = tolower((unsigned char)*a++) - tolower((unsigned char)*b++);
      if (d)
        return d;
    }
  }
  return (unsigned char)*a - (unsigned char)*b;
}

int catalog_index(const Item *items, int n, int *out, CatalogOrder order, CatalogOrder score, int floorScore,
                  int includeUnrated) {
  int count = 0;
  for (int i = 0; i < n; i++) {
    double rating = metric(&items[i].catalog, score);
    if (floorScore && rating < floorScore && !(rating < 0 && includeUnrated))
      continue;
    /* Keep provider order on ties. For a bounded grid, an index avoids moving poster-sized items. */
    int at = count++;
    if (order == CAT_ORDER_NAME && *items[i].name) {
      /* Find the insertion point after equal names. Unnamed channels stay at the end. */
      int lo = 0, hi = at;
      while (lo < hi) {
        int mid = (lo + hi) / 2;
        const char *name = items[out[mid]].name;
        if (!*name || compare_names(name, items[i].name) > 0)
          hi = mid;
        else
          lo = mid + 1;
      }
      memmove(out + lo + 1, out + lo, (size_t)(at - lo) * sizeof *out);
      out[lo] = i;
      continue;
    }
    double val = metric(&items[i].catalog, order);
    while (at > 0 && metric(&items[out[at - 1]].catalog, order) < val) {
      out[at] = out[at - 1];
      at--;
    }
    out[at] = i;
  }
  return count;
}

static int extra_pair(char *out, const char *name, const char *value) {
  if (!*name || name[strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-")])
    return 0;
  size_t len = strlen(name) + 1;
  for (const unsigned char *p = (const unsigned char *)value; *p; p++) {
    len += strchr("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.!~*'()", *p) ? 1 : 3;
    if (len >= CATALOG_EXTRA_CAP)
      return 0;
  }
  if (len >= CATALOG_EXTRA_CAP)
    return 0;
  out[0] = 0;
  addon_extra_add(out, CATALOG_EXTRA_CAP, name, value);
  return strlen(out) == len;
}

int catalog_extra_selected(const char *extra, const char *name, const char *value) {
  char pair[CATALOG_EXTRA_CAP];
  if (!extra_pair(pair, name, value))
    return 0;
  for (const char *p = extra; *p;) {
    size_t len = strcspn(p, "&");
    if (len == strlen(pair) && !strncmp(p, pair, len))
      return 1;
    p += len + (p[len] == '&');
  }
  return 0;
}

int catalog_extra_replace(char *extra, const char *name, const char *value) {
  char out[CATALOG_EXTRA_CAP] = "", pair[CATALOG_EXTRA_CAP];
  if (!extra_pair(pair, name, value ? value : ""))
    return 0;
  size_t nl = strlen(name), used = 0;
  for (const char *p = extra; *p;) {
    size_t len = strcspn(p, "&");
    if (len <= nl || p[nl] != '=' || strncmp(p, name, nl)) {
      if (used + len + (used != 0) >= sizeof out)
        return 0;
      if (used)
        out[used++] = '&';
      memcpy(out + used, p, len);
      used += len;
    }
    p += len + (p[len] == '&');
  }
  if (value) {
    size_t len = strlen(pair);
    if (used + len + (used != 0) >= sizeof out)
      return 0;
    if (used)
      out[used++] = '&';
    memcpy(out + used, pair, len);
    used += len;
  }
  out[used] = 0;
  memcpy(extra, out, used + 1);
  return 1;
}

int catalog_append(ItemList *to, const ItemList *page) {
  int cap = CATALOG_GRID_LIMIT - to->n;
  if (cap > page->n)
    cap = page->n;
  if (!cap)
    return 0;
  Item *items = realloc(to->items, (size_t)(to->n + cap) * sizeof *items);
  if (!items)
    return -1;
  to->items = items;
  int old = to->n;
  for (int i = 0; i < page->n && to->n < CATALOG_GRID_LIMIT; i++) {
    const Item *it = &page->items[i];
    if (!it->id[0])
      continue;
    int j = 0;
    while (j < to->n && (strcmp(items[j].id, it->id) || strcmp(items[j].type, it->type)))
      j++;
    if (j == to->n)
      items[to->n++] = *it;
  }
  return to->n - old;
}
