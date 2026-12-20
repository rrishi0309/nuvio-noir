#include "sbkeys.h" /* the app's own TMDB key, from the private keys file (tools/build.sh) */
#include "platform/plat.h"
#include "core/tmdb.h"
#include "core/file_read.h"
#include "core/httpd.h"
#include "core/store.h"
#include "core/i18n.h"
#include "core/app.h"
#include "core/json.h"
#include "core/anime_map.h"
#include "sbcrypto.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>
#include <time.h>
#include <dirent.h>
#include <pthread.h>
#include <sys/stat.h>
#include <sys/time.h>

#define FRESH_MS 259200000.0 /* 3 days */
#define ERR_SEC 300 /* a failed lookup is asked again after 5 min */
#define MAX_ENT 400
#define NSLOT 1024
#define WORKERS 4 /* four titles at a time, and four seasons at a time within one: TMDB's rate limit */
#define REQUEST_MS 12000
#define IMG "https://image.tmdb.org/t/p/w500"

/* ---- a lookup's result --------------------------------------------------------------------------- */
typedef struct {
  TmdbLoc pub;
  char *name, *overview, *logo, *poster, *genres[8];
  TmdbEp *eps;
} Loc;
static char *dupe(const char *s) {
  return strdup(s ? s : "");
}
static void loc_free(Loc *l) {
  if (!l)
    return;
  free(l->name);
  free(l->overview);
  free(l->logo);
  free(l->poster);
  for (int i = 0; i < l->pub.ngenres; i++)
    free(l->genres[i]);
  for (int i = 0; i < l->pub.neps; i++) {
    free((char *)l->eps[i].name);
    free((char *)l->eps[i].overview);
  }
  free(l->eps);
  free(l);
}
/* TMDB's stand-in name for an episode it has no title for */
static int generic_ep(const char *s) {
  static const char *P[] = { "\xd8\xa7\xd9\x84\xd8\xad\xd9\x84\xd9\x82\xd8\xa9",
                             "Episode",
                             "\xc3\x89pisode",
                             "\xc3\xa9pisode",
                             "Episodio",
                             "Folge",
                             "Aflevering",
                             "Odcinek" };
  for (size_t i = 0; i < sizeof P / sizeof P[0]; i++) {
    size_t n = strlen(P[i]);
    if (strncasecmp(s, P[i], n))
      continue;
    const char *p = s + n;
    while (*p == ' ' || *p == '\t')
      p++;
    if (!isdigit((unsigned char)*p))
      continue;
    while (isdigit((unsigned char)*p))
      p++;
    if (!*p)
      return 1;
  }
  return 0;
}
static int ep_cmp(const void *a, const void *b) {
  const TmdbEp *x = a, *y = b;
  return x->s != y->s ? x->s - y->s : x->e - y->e;
}
/* the helper's JSON ({name, overview, genres, logo, poster, eps: {"s:e": [name, overview]}, lt}) -> a result */
static Loc *loc_from_json(const cJSON *v) {
  Loc *l = calloc(1, sizeof *l);
  l->name = dupe(js_str(v, "name", ""));
  l->overview = dupe(js_str(v, "overview", ""));
  l->logo = dupe(js_str(v, "logo", ""));
  l->poster = dupe(js_str(v, "poster", ""));
  l->pub.noLogo = js_num(v, "nologo", 0) > 0;
  const cJSON *g;
  cJSON_ArrayForEach(g, js_arr(v, "genres"))
    if (cJSON_IsString(g) && l->pub.ngenres < 8)
      l->genres[l->pub.ngenres++] = dupe(g->valuestring);
  const cJSON *eps = js_obj(v, "eps"), *e;
  int n = cJSON_GetArraySize(eps), k = 0;
  if (n > 0)
    l->eps = calloc((size_t)n, sizeof *l->eps);
  cJSON_ArrayForEach(e, eps) {
    int s, en;
    if (!e->string || sscanf(e->string, "%d:%d", &s, &en) != 2 || !cJSON_IsArray(e))
      continue;
    const cJSON *a = cJSON_GetArrayItem(e, 0), *b = cJSON_GetArrayItem(e, 1);
    const char *nm = cJSON_IsString(a) ? a->valuestring : "", *ov = cJSON_IsString(b) ? b->valuestring : "";
    if (generic_ep(nm))
      nm = "";
    if (!*nm && !*ov)
      continue;
    l->eps[k].s = s;
    l->eps[k].e = en;
    l->eps[k].name = dupe(nm);
    l->eps[k].overview = dupe(ov);
    k++;
  }
  if (k > 1)
    qsort(l->eps, (size_t)k, sizeof *l->eps, ep_cmp);
  l->pub.name = l->name;
  l->pub.overview = l->overview;
  l->pub.logo = l->logo;
  l->pub.poster = l->poster;
  for (int i = 0; i < l->pub.ngenres; i++)
    l->pub.genres[i] = l->genres[i];
  l->pub.eps = l->eps;
  l->pub.neps = k;
  l->pub.light = js_num(v, "lt", 0) != 0;
  return l;
}

/* ---- the key ------------------------------------------------------------------------------------- */
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char key[420], builtin[420], keyPath[1200], locDir[1200], apiBase[256];
static char phoneKey[420];
static unsigned phoneKeyGen, seenKeyGen; /* a key saved from the phone (server thread) */
static _Atomic unsigned requestKeyGen = 1; /* partitions in-memory API responses across changes of credential */
static char srcPath[1200];
static int keyFromNuvio, checkFromNuvio;
static unsigned nvRequest, nvCheckGen;
static char nvCandidate[420];
static _Atomic int checkSt; /* the last pasted or offered key: TK_* (tmdb.h) */
static int key_ok(const char *k) {
  size_t n = strlen(k);
  if (n < 20 || n > 400)
    return 0;
  for (const char *p = k; *p; p++)
    if (!isalnum((unsigned char)*p) && *p != '.' && *p != '_' && *p != '-')
      return 0;
  return 1;
}
static void strip_ws(const char *in, char *out, size_t cap) {
  size_t o = 0;
  for (; *in && o + 1 < cap; in++)
    if (!isspace((unsigned char)*in))
      out[o++] = *in;
  out[o] = 0;
}
static int write_file(const char *p, const char *data, size_t len) {
  char tmp[1300];
  snprintf(tmp, sizeof tmp, "%s.tmp", p);
  FILE *f = fopen(tmp, "wb");
  if (!f)
    return 0;
  size_t w = fwrite(data, 1, len, f);
  if (fclose(f) || w != len || rename(tmp, p)) {
    remove(tmp);
    return 0;
  }
  return 1;
}
static char *read_file(const char *p, size_t *len) {
  return file_read_all(p, 8 * 1024 * 1024, len);
}
static void url_enc(const char *s, char *out, size_t cap) {
  static const char *H = "0123456789ABCDEF";
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
      out[o++] = (char)c;
    else {
      out[o++] = '%';
      out[o++] = H[c >> 4];
      out[o++] = H[c & 15];
    }
  }
  out[o] = 0;
}
/* the URL and header of a call with this key: a v4 "API Read Access Token" (longer than 40) goes as a header */
static void call_url(const char *path, const char *k, char *url, size_t ucap, char *hdr, size_t hcap) {
  int bearer = strlen(k) > 40;
  hdr[0] = 0;
  if (bearer) {
    snprintf(url, ucap, "%s%s", apiBase, path);
    snprintf(hdr, hcap, "Authorization: Bearer %s", k);
  } else {
    char e[1300];
    url_enc(k, e, sizeof e);
    snprintf(url, ucap, "%s%s%capi_key=%s", apiBase, path, strchr(path, '?') ? '&' : '?', e);
  }
}
/* Only keys the user entered on this device go to tmdb.key (a worker or the phone page's server thread). */
static int key_try(const char *raw) {
  char k[420];
  strip_ws(raw, k, sizeof k);
  if (!key_ok(k))
    return TK_BAD;
  char url[2048], hdr[480];
  call_url("/configuration", k, url, sizeof url, hdr, sizeof hdr);
  int st = 0;
  size_t len;
  free(net_fetch_sync_hdr(url, hdr[0] ? hdr : NULL, &len, &st, REQUEST_MS));
  if (st == 401 || st == 404)
    return TK_BAD;
  if (st != 200)
    return TK_NET;
  if (!write_file(keyPath, k, strlen(k)))
    return TK_NET;
  remove(srcPath);
  pthread_mutex_lock(&mu);
  snprintf(phoneKey, sizeof phoneKey, "%s", k);
  phoneKeyGen++;
  pthread_mutex_unlock(&mu);
  return TK_KEPT;
}
/* the key page's Save (server thread) */
/* the phone page's answer: 1 kept, 0 refused by TMDB, -1 TMDB did not answer (a network or an ISP block, not the key) */
static int key_from_phone(const char *raw) {
  int r = key_try(raw);
  return r == TK_KEPT ? 1 : r == TK_NET ? -1 : 0;
}
static void *offer_thread(void *a) {
  plat_thread_background(5);
  checkSt = key_try(a);
  fprintf(stderr, "[tmdb] pasted key: %s\n",
          checkSt == TK_KEPT  ? "kept"
          : checkSt == TK_BAD ? "refused by TMDB"
                              : "TMDB did not answer");
  free(a);
  return NULL;
}
static void cancel_nuvio_check(void) {
  if (nvRequest) {
    nvCheckGen++;
    net_cancel(nvRequest);
    nvRequest = 0;
    memset(nvCandidate, 0, sizeof nvCandidate);
  }
  if (checkFromNuvio) {
    checkFromNuvio = 0;
    checkSt = TK_NONE;
  }
}

/* ---- the work queue ------------------------------------------------------------------------------ */
enum { E_OK = 0, E_BADKEY, E_NET };
typedef struct Job {
  struct Job *next;
  char type[8], id[16], lang[8], key[420];
  int light, anime, err; /* anime: an IMDb id of the AniList map: its logo may come in English (or as text) */
  int fromNuvio;
  unsigned gen, keyGen;
  Loc *v;
  int none;
} Job;
/* The path includes the locale and any other query parameters. Credentials are kept out of the cache key. */
static void request_cache_key(char *out, size_t cap, unsigned keyGen, const char *path) {
  snprintf(out, cap, "tmdb:%u:%s", keyGen, path);
}
static cJSON *tmdb_get(const char *path, const Job *j, int *st) {
  if (j->fromNuvio && j->keyGen != requestKeyGen) {
    *st = -1; /* no follow-up details or season calls with a retired credential */
    return NULL;
  }
  char url[2048], hdr[480], cacheKey[512];
  call_url(path, j->key, url, sizeof url, hdr, sizeof hdr);
  request_cache_key(cacheKey, sizeof cacheKey, j->keyGen, path);
  return net_fetch_cached_json(url, hdr[0] ? hdr : NULL, cacheKey, REQUEST_MS, st);
}
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static Job *qHead, *qTail, *done;
static int workersOn;
static int haveDone;
static double now_ms(void) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  return tv.tv_sec * 1000.0 + tv.tv_usec / 1000.0;
}
static const char *
best_image_region(const cJSON *list,
           const char *lang, const char *region) { /* the most voted one in that language, PNG before SVG (logos are drawn as pictures) */
  const cJSON *x, *b = NULL;
  cJSON_ArrayForEach(x, list) {
    const char *fp = js_str(x, "file_path", "");
    size_t n = strlen(fp);
    if (strcmp(js_str(x, "iso_639_1", ""), lang) ||
        (region && strcmp(js_str(x, "iso_3166_1", ""), region)) ||
        (n >= 4 && !strcasecmp(fp + n - 4, ".svg")))
      continue;
    double va = js_num(x, "vote_average", 0), vb = b ? js_num(b, "vote_average", 0) : 0;
    if (!b || va > vb || (va == vb && js_num(x, "vote_count", 0) > js_num(b, "vote_count", 0)))
      b = x;
  }
  return b ? js_str(b, "file_path", "") : "";
}
static const char *best_image(const cJSON *list, const char *lang) {
  return best_image_region(list, lang, NULL);
}
static const char *brazilian_title(const cJSON *details, const char *kind) {
  const cJSON *alt = js_obj(details, "alternative_titles"), *entry;
  cJSON_ArrayForEach(entry, js_arr(alt, !strcmp(kind, "tv") ? "results" : "titles")) {
    const char *title = js_str(entry, "title", "");
    if (*title && !strcmp(js_str(entry, "iso_3166_1", ""), "BR") && !*js_str(entry, "type", ""))
      return title;
  }
  if (!strcmp(js_str(details, "original_language", ""), "pt")) {
    const cJSON *country;
    cJSON_ArrayForEach(country, js_arr(details, "origin_country"))
      if (cJSON_IsString(country) && !strcmp(country->valuestring, "BR"))
        return js_str(details, !strcmp(kind, "tv") ? "original_name" : "original_title", "");
  }
  return "";
}
typedef struct {
  pthread_mutex_t m;
  const Job *j;
  int tid, *ss, nss, next;
  cJSON *eps;
} Seasons;
static void *season_worker(void *arg) {
  Seasons *S = arg;
  for (;;) {
    pthread_mutex_lock(&S->m);
    int i = S->next < S->nss ? S->next++ : -1;
    pthread_mutex_unlock(&S->m);
    if (i < 0)
      break;
    char p[160];
    snprintf(p, sizeof p, "/tv/%d/season/%d?language=%s", S->tid, S->ss[i], S->j->lang);
    int st = 0;
    cJSON *s = tmdb_get(p, S->j, &st);
    const cJSON *e;
    pthread_mutex_lock(&S->m);
    cJSON_ArrayForEach(e, js_arr(s, "episodes")) {
      const char *nm = js_str(e, "name", ""), *ov = js_str(e, "overview", "");
      if (!*nm && !*ov)
        continue;
      char k[32];
      snprintf(k, sizeof k, "%d:%d", S->ss[i], (int)js_num(e, "episode_number", 0));
      cJSON *a = cJSON_CreateArray();
      cJSON_AddItemToArray(a, cJSON_CreateString(nm));
      cJSON_AddItemToArray(a, cJSON_CreateString(ov));
      cJSON_DeleteItemFromObjectCaseSensitive(S->eps, k);
      cJSON_AddItemToObject(S->eps, k, a);
    }
    pthread_mutex_unlock(&S->m);
    cJSON_Delete(s);
  }
  return NULL;
}
/* one title from TMDB: v in the helper's form, or NULL with the reason in *err (*none: TMDB does not know it) */
static cJSON *fetch(const Job *j, int *err, int *none) {
  char p[256];
  int st = 0;
  *err = E_OK;
  *none = 0;
  snprintf(p, sizeof p, "/find/%s?external_source=imdb_id", j->id);
  cJSON *f = tmdb_get(p, j, &st);
  if (st == 401) {
    cJSON_Delete(f);
    *err = E_BADKEY;
    return NULL;
  }
  if (st != 200 || !f) {
    cJSON_Delete(f);
    *err = E_NET;
    return NULL;
  }
  const cJSON *mv = cJSON_GetArrayItem(js_arr(f, "movie_results"), 0),
              *tv = cJSON_GetArrayItem(js_arr(f, "tv_results"), 0);
  const char *kind = !strcmp(j->type, "series") ? (tv ? "tv" : mv ? "movie" : "") : (mv ? "movie" : tv ? "tv" : "");
  if (!*kind) {
    cJSON_Delete(f);
    *none = 1;
    return NULL;
  }
  int tid = (int)js_num(!strcmp(kind, "tv") ? tv : mv, "id", 0);
  cJSON_Delete(f);
  char baseLang[3] = { j->lang[0], j->lang[1], 0 };
  int br = !strcmp(j->lang, "pt-BR");
  int enOnly = !strcmp(j->lang, "en"); /* English UI: only the title's logo is asked for */
  if (enOnly)
    snprintf(p, sizeof p, "/%s/%d?language=en&append_to_response=images&include_image_language=en,null,ja,zh,ko", kind,
             tid);
  else if (br)
    snprintf(p, sizeof p,
             "/%s/%d?language=pt-BR&append_to_response=images,translations,alternative_titles"
             "&include_image_language=pt,en,null",
             kind, tid);
  else if (j->anime)
    snprintf(p, sizeof p,
             "/%s/%d?language=%s&append_to_response=images,translations&include_image_language=%s,en,null,ja,zh,ko",
             kind, tid, j->lang, baseLang);
  else
    snprintf(p, sizeof p, "/%s/%d?language=%s&append_to_response=images,translations&include_image_language=%s", kind,
             tid, j->lang, baseLang);
  cJSON *d = tmdb_get(p, j, &st);
  if (st != 200 || !d || !js_num(d, "id", 0)) {
    cJSON_Delete(d);
    *err = E_NET;
    return NULL;
  }
  const char *name = "", *ov = "";
  int nameExact = 0, ovExact = 0;
  const cJSON *t;
  cJSON_ArrayForEach(t, js_arr(js_obj(d, "translations"), "translations")) {
    const cJSON *td = js_obj(t, "data");
    if (!td || strcmp(js_str(t, "iso_639_1", ""), baseLang))
      continue;
    int exact = j->lang[2] == '-' && !strcmp(js_str(t, "iso_3166_1", ""), j->lang + 3);
    const char *title = js_str(td, "title", "");
    if (!*title)
      title = js_str(td, "name", "");
    const char *overview = js_str(td, "overview", "");
    if (*title && (!*name || (exact && !nameExact))) {
      name = title;
      nameExact = exact;
    }
    if (*overview && (!*ov || (exact && !ovExact))) {
      ov = overview;
      ovExact = exact;
    }
  }
  if (br && !nameExact) {
    const char *brTitle = brazilian_title(d, kind);
    if (*brTitle) {
      name = brTitle;
      nameExact = 1;
    }
  }
  cJSON *v = cJSON_CreateObject(), *gs = cJSON_CreateArray();
  if (enOnly)
    name = ov = "";
  cJSON_AddStringToObject(v, "name", name);
  cJSON_AddStringToObject(v, "overview", ov);
  const cJSON *genres = enOnly ? NULL : js_arr(d, "genres");
  cJSON_ArrayForEach(t, genres) { /* (English: the logo only, the genres stay) */
    const char *g = js_str(t, "name", "");
    if (*g)
      cJSON_AddItemToArray(gs, cJSON_CreateString(g));
  }
  cJSON_AddItemToObject(v, "genres", gs);
  const cJSON *im = js_obj(d, "images");
  const cJSON *logos = js_arr(im, "logos");
  const char *lg = best_image(logos, baseLang), *po = enOnly ? "" : best_image(js_arr(im, "posters"), baseLang);
  int noLogo = 0;
  if (br && nameExact) {
    /* TMDB usually supplies only a language on images. A Portuguese logo does not establish a Brazilian title. */
    lg = best_image_region(logos, baseLang, "BR");
    noLogo = !*lg;
    const cJSON *posters = js_arr(im, "posters");
    const char *brPoster = best_image_region(posters, baseLang, "BR");
    const char *neutral = best_image(posters, "");
    if (*brPoster || *neutral)
      po = *brPoster ? brPoster : neutral;
  }
  if (j->anime && !br) { /* the UI language, else English, else a language-less one; only another script: show the name */
    if (!*lg && strcmp(baseLang, "en"))
      lg = best_image(logos, "en");
    if (!*lg)
      lg = best_image(logos, "");
    if (!*lg) { /* (an SVG counts here: an English one leaves metahub's logo, a Japanese-only one shows the name) */
      int usable = 0, other = 0;
      const cJSON *x;
      cJSON_ArrayForEach(x, logos) {
        const char *ll = js_str(x, "iso_639_1", "");
        if (!*js_str(x, "file_path", ""))
          continue;
        if (!*ll || !strcmp(ll, baseLang) || !strcmp(ll, "en"))
          usable = 1;
        else
          other = 1;
      }
      noLogo = other && !usable;
    }
  }
  if (j->anime || br)
    cJSON_AddNumberToObject(v, "lv", br ? 4 : 3);
  if (noLogo)
    cJSON_AddNumberToObject(v, "nologo", 1);
  char u[600];
  snprintf(u, sizeof u, "%s%s", *lg ? IMG : "", lg);
  cJSON_AddStringToObject(v, "logo", u);
  snprintf(u, sizeof u, "%s%s", *po ? IMG : "", po);
  cJSON_AddStringToObject(v, "poster", u);
  cJSON *eps = cJSON_CreateObject();
  cJSON_AddItemToObject(v, "eps", eps);
  if (strcmp(kind, "tv")) {
    cJSON_Delete(d);
    return v;
  }
  if (j->light || enOnly) {
    cJSON_AddNumberToObject(v, "lt", 1);
    cJSON_Delete(d);
    return v;
  }
  int ss[40], nss = 0;
  cJSON_ArrayForEach(t, js_arr(d, "seasons"))
    if (js_num(t, "episode_count", 0) && nss < 40)
      ss[nss++] = (int)js_num(t, "season_number", 0);
  cJSON_Delete(d);
  if (nss) {
    Seasons S;
    memset(&S, 0, sizeof S);
    pthread_mutex_init(&S.m, NULL);
    S.j = j;
    S.tid = tid;
    S.ss = ss;
    S.nss = nss;
    S.eps = eps;
    pthread_t th[3];
    int nth = 0;
    for (int i = 0; i < 3 && i + 1 < nss; i++)
      if (!pthread_create(&th[nth], NULL, season_worker, &S))
        nth++;
    season_worker(&S);
    for (int i = 0; i < nth; i++)
      pthread_join(th[i], NULL);
    pthread_mutex_destroy(&S.m);
  }
  return v;
}
static void prune(void) { /* keep the folder small: the oldest out past 800 titles */
  DIR *d = opendir(locDir);
  if (!d)
    return;
  struct {
    char n[64];
    time_t t;
  } *fl = NULL;
  int n = 0, cap = 0;
  struct dirent *e;
  while ((e = readdir(d))) {
    if (e->d_name[0] == '.' || strlen(e->d_name) >= 64)
      continue;
    if (n == cap) {
      cap = cap ? cap * 2 : 256;
      fl = realloc(fl, (size_t)cap * sizeof *fl);
    }
    char p[1300];
    struct stat st;
    snprintf(p, sizeof p, "%s/%.63s", locDir, e->d_name);
    snprintf(fl[n].n, sizeof fl[n].n, "%.63s", e->d_name);
    fl[n].t = stat(p, &st) ? 0 : st.st_mtime;
    n++;
  }
  closedir(d);
  if (n > 800)
    for (int k = 0; k < 200; k++) {
      int o = -1;
      for (int i = 0; i < n; i++)
        if (fl[i].n[0] && (o < 0 || fl[i].t < fl[o].t))
          o = i;
      if (o < 0)
        break;
      char p[1300];
      snprintf(p, sizeof p, "%s/%s", locDir, fl[o].n);
      remove(p);
      fl[o].n[0] = 0;
    }
  free(fl);
}
static void run(Job *j) {
  char path[1400];
  snprintf(path, sizeof path, "%s/%s_%s.json", locDir, j->lang, j->id);
  char *t = read_file(path, NULL);
  cJSON *c = t ? cJSON_Parse(t) : NULL;
  free(t);
  const cJSON *cv0 = js_obj(c, "v");
  int version = !strcmp(j->lang, "pt-BR") ? 4 : j->anime ? 3 : 0;
  if (cv0 && now_ms() - js_num(c, "at", 0) < FRESH_MS && (j->light || !js_num(cv0, "lt", 0)) &&
      js_num(cv0, "lv", 0) >= version) { /* on disk and fresh */
    if (js_num(cv0, "none", 0))
      j->none = 1;
    else
      j->v = loc_from_json(cv0);
    cJSON_Delete(c);
    return;
  }
  cJSON_Delete(c);
  cJSON *v = fetch(j, &j->err, &j->none);
  if (j->err)
    return;
  if (j->none) {
    v = cJSON_CreateObject();
    cJSON_AddNumberToObject(v, "none", 1);
    if (version)
      cJSON_AddNumberToObject(v, "lv", version);
  } else
    j->v = loc_from_json(v);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "at", (double)(long long)now_ms());
  cJSON_AddItemToObject(o, "v", v);
  char *s = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  if (s) {
    mkdir(locDir, 0755);
    write_file(path, s, strlen(s));
    free(s);
  }
  if (rand() % 20 == 0)
    prune();
}
static void *worker(void *arg) {
  plat_thread_background(10);
  net_keep_this_thread();
  (void)arg;
  for (;;) {
    pthread_mutex_lock(&mu);
    while (!qHead)
      pthread_cond_wait(&cv, &mu);
    Job *j = qHead;
    qHead = j->next;
    if (!qHead)
      qTail = NULL;
    j->next = NULL;
    pthread_mutex_unlock(&mu);
    run(j);
    pthread_mutex_lock(&mu);
    j->next = done;
    done = j;
    __atomic_store_n(&haveDone, 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&mu);
  }
  return NULL;
}

/* ---- what the main thread knows ------------------------------------------------------------------ */
enum { S_NONE = 0, S_PENDING, S_READY, S_ERR };
typedef struct {
  char id[16];
  unsigned char used, state, fullAsked;
  unsigned lastUse;
  double retryAt;
  Loc *v;
} Ent;
static Ent tab[NSLOT];
static int nent;
static unsigned gen = 1, lastFrame = ~0u;
static char tabLang[8];
static int resetReq;
static unsigned hash(const char *s) {
  unsigned h = 2166136261u;
  for (; *s; s++)
    h = (h ^ (unsigned char)*s) * 16777619u;
  return h;
}
static Ent *find(const char *id, int add) {
  for (unsigned i = hash(id) & (NSLOT - 1), n = 0; n < NSLOT; i = (i + 1) & (NSLOT - 1), n++) {
    Ent *e = &tab[i];
    if (!e->used) {
      if (!add)
        return NULL;
      memset(e, 0, sizeof *e);
      e->used = 1;
      snprintf(e->id, sizeof e->id, "%s", id);
      nent++;
      return e;
    }
    if (!strcmp(e->id, id))
      return e;
  }
  return NULL;
}
static void drop_queue(void) {
  pthread_mutex_lock(&mu);
  while (qHead) {
    Job *j = qHead;
    qHead = j->next;
    free(j);
  }
  qTail = NULL;
  pthread_mutex_unlock(&mu);
}
static void reset(void) {
  for (int i = 0; i < NSLOT; i++)
    if (tab[i].used)
      loc_free(tab[i].v);
  memset(tab, 0, sizeof tab);
  nent = 0;
  gen++;
  drop_queue();
}
/* past 400 titles, the ones not drawn for the longest go until three quarters are left (what is being
   fetched, or was drawn this frame or the last, stays); a rebuilt table: no holes in the probing */
static int by_use(const void *a, const void *b) {
  const Ent *x = a, *y = b;
  return x->lastUse < y->lastUse ? -1 : x->lastUse > y->lastUse;
}
static void evict(void) {
  Ent *old = malloc(sizeof tab);
  int n = 0;
  for (int i = 0; i < NSLOT; i++)
    if (tab[i].used)
      old[n++] = tab[i];
  qsort(old, (size_t)n, sizeof *old, by_use);
  memset(tab, 0, sizeof tab);
  nent = 0;
  int drop = n - MAX_ENT * 3 / 4;
  for (int i = 0; i < n; i++) {
    if (drop > 0 && old[i].state != S_PENDING && old[i].lastUse + 1 < app_frame()) {
      loc_free(old[i].v);
      drop--;
      continue;
    }
    Ent *e = find(old[i].id, 1);
    *e = old[i];
  }
  free(old);
}
static void install(Job *j) {
  Ent *e = find(j->id, 1);
  if (!e) {
    loc_free(j->v);
    return;
  }
  if (j->err) { /* asked again in 5 min; a row's result already in stays */
    e->retryAt = app_now() + ERR_SEC;
    e->state = e->v ? S_READY : S_ERR;
    if (!j->light)
      e->fullAsked = 0;
    return;
  }
  if (j->none) {
    if (!e->v)
      e->state = S_READY;
    e->fullAsked = 0;
    return;
  } /* TMDB does not know it: the English stays */
  if (e->v && !e->v->pub.light && j->v->pub.light) {
    loc_free(j->v);
    e->state = S_READY;
    return;
  } /* a late row lookup never replaces a page's */
  loc_free(e->v);
  e->v = j->v;
  e->state = S_READY;
  if (!j->v->pub.light)
    e->fullAsked = 0; /* a page's lookup still on its way keeps the page waiting */
}
static int inited;
static void change_key(const char *k, int fromNuvio) {
  memset(key, 0, sizeof key);
  snprintf(key, sizeof key, "%s", k);
  keyFromNuvio = fromNuvio;
  requestKeyGen++;
  resetReq = 1;
}
static void drain(void) {
  if (!inited)
    tmdb_init(); /* on first use: nothing to start at launch */
  unsigned f = app_frame();
  if (f == lastFrame)
    return;
  lastFrame = f;
  pthread_mutex_lock(&mu);
  int kg = phoneKeyGen != seenKeyGen;
  if (kg) {
    seenKeyGen = phoneKeyGen;
    change_key(phoneKey, 0);
  }
  pthread_mutex_unlock(&mu);
  if (kg)
    cancel_nuvio_check();
  if (resetReq || strcmp(tabLang, i18n_lang())) {
    resetReq = 0;
    snprintf(tabLang, sizeof tabLang, "%s", i18n_lang());
    reset();
  }
  if (nent > MAX_ENT)
    evict();
  if (!__atomic_load_n(&haveDone, __ATOMIC_ACQUIRE))
    return;
  pthread_mutex_lock(&mu);
  Job *list = done;
  done = NULL;
  __atomic_store_n(&haveDone, 0, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&mu);
  while (list) {
    Job *j = list;
    list = j->next;
    if (j->gen == gen)
      install(j);
    else
      loc_free(j->v);
    free(j);
  }
}
static int anime_id(const char *id) { /* main thread only (the AniList map) */
  return tmdb_imdb_id(id) && app_anime_on() && anime_map_alid(id) > 0; /* (the map is read only with the Anime tab on) */
}
static void enqueue(const char *type, const char *id, int light, int first) {
  Job *j = calloc(1, sizeof *j);
  snprintf(j->type, sizeof j->type, "%s", !strcmp(type, "series") ? "series" : "movie");
  snprintf(j->id, sizeof j->id, "%s", id);
  snprintf(j->lang, sizeof j->lang, "%s", i18n_lang());
  snprintf(j->key, sizeof j->key, "%s", key);
  j->light = light;
  j->anime = anime_id(id);
  j->gen = gen;
  j->keyGen = requestKeyGen;
  j->fromNuvio = keyFromNuvio;
  pthread_mutex_lock(&mu);
  if (!workersOn) {
    workersOn = 1;
    for (int i = 0; i < WORKERS; i++) {
      pthread_t t;
      if (!pthread_create(&t, NULL, worker, NULL))
        pthread_detach(t);
    }
  }
  if (first) {
    j->next = qHead;
    qHead = j;
    if (!qTail)
      qTail = j;
  } else {
    if (qTail)
      qTail->next = j;
    else
      qHead = j;
    qTail = j;
  }
  pthread_cond_signal(&cv);
  pthread_mutex_unlock(&mu);
}
static void to_front(const char *id) { /* still waiting in the queue: ahead of the others */
  pthread_mutex_lock(&mu);
  for (Job *p = NULL, *j = qHead; j; p = j, j = j->next)
    if (!strcmp(j->id, id)) {
      if (p) {
        p->next = j->next;
        if (qTail == j)
          qTail = p;
        j->next = qHead;
        qHead = j;
      }
      break;
    }
  pthread_mutex_unlock(&mu);
}

/* Remember validation, never the imported secret. Reuse requires the profile's normal credentials pull
   to return exactly the same key, so a restart needs no extra TMDB request. */
static void validation_digest(const char *k, char hex[65]) {
  unsigned char digest[32];
  sbc_sha256(k, strlen(k), digest);
  for (int i = 0; i < 32; i++)
    snprintf(hex + 2 * i, 3, "%02x", digest[i]);
}
void tmdb_init(void) {
  if (inited)
    return;
  inited = 1;
  snprintf(keyPath, sizeof keyPath, "%s/tmdb.key", store_data_dir());
  snprintf(srcPath, sizeof srcPath, "%s/tmdb.key.src", store_data_dir());
  snprintf(locDir, sizeof locDir, "%s/cache/loc", store_data_dir());
  const char *b = getenv("SB_TMDB");
  snprintf(apiBase, sizeof apiBase, "%s", b && *b ? b : "https://api.themoviedb.org/3"); /* SB_TMDB: tests only */
  for (int i = 0; i < SBK_TMDB_API_KEY_LEN && i + 1 < (int)sizeof builtin; i++)
    builtin[i] = (char)(SBK_TMDB_API_KEY[i] ^ SBK_TMDB_API_KEY_PAD[i % 32]);
  if (!key_ok(builtin))
    builtin[0] = 0;
  char *t = read_file(keyPath, NULL);
  if (t) {
    strip_ws(t, key, sizeof key);
    free(t);
  }
  if (key[0]) {
    char *sr = read_file(srcPath, NULL);
    if (sr) {
      char src[8];
      strip_ws(sr, src, sizeof src);
      free(sr);
      if (!strcmp(src, "nuvio")) { /* an old device-wide import cannot authorize this profile */
        if (key_ok(key) && !strcmp(store_get("acctKind", ""), "nuvio")) {
          char hex[65];
          validation_digest(key, hex);
          store_set("nvTmdbValidated", hex);
        }
        memset(key, 0, sizeof key);
        if (!remove(keyPath))
          remove(srcPath);
      }
    }
  }
  if (!key[0])
    snprintf(key, sizeof key, "%s", builtin); /* a user's own key first, else the app's */
  snprintf(tabLang, sizeof tabLang, "%s", i18n_lang());
  httpd_set_key_handler(key_from_phone);
}
int tmdb_has_key(void) {
  drain();
  return key[0] != 0;
}
int tmdb_has_user_key(void) {
  drain();
  return key[0] && strcmp(key, builtin);
}
void tmdb_key_drop_nuvio(void) {
  if (!inited)
    tmdb_init();
  cancel_nuvio_check();
  if (keyFromNuvio)
    change_key(builtin, 0);
}
void tmdb_key_clear(void) {
  if (!inited)
    tmdb_init();
  cancel_nuvio_check();
  store_set("tmdbNoNuvio", "1"); /* (removed on purpose, the account's key or the user's own: the account's does not
                                    come in by itself; Settings > Keys can ask for it) */
  store_remove("nvTmdbValidated");
  if (!remove(keyPath))
    remove(srcPath);
  change_key(builtin, 0);
}
static int manual_key_pending(void) {
  if (!checkFromNuvio && checkSt == TK_CHECKING)
    return 1;
  pthread_mutex_lock(&mu);
  int pending = phoneKeyGen != seenKeyGen;
  pthread_mutex_unlock(&mu);
  return pending;
}
/* Called by net_pump on the main thread, like profile changes. A retired check cannot publish a
   key, write its validation digest or change the status of a more recent offer. */
static void on_nuvio_check(int st, const unsigned char *body, size_t len, void *ud) {
  (void)body;
  (void)len;
  if ((uintptr_t)ud != nvCheckGen)
    return;
  nvRequest = 0;
  if (manual_key_pending() || store_get("tmdbNoNuvio", NULL)) {
    cancel_nuvio_check();
  } else if (st == 200) {
    char hex[65];
    validation_digest(nvCandidate, hex);
    store_set("nvTmdbValidated", hex);
    change_key(nvCandidate, 1);
    checkSt = TK_KEPT;
  } else
    checkSt = st == 401 || st == 404 ? TK_BAD : TK_NET;
  memset(nvCandidate, 0, sizeof nvCandidate);
}
static int offer_nuvio(const char *c) {
  if (store_get("tmdbNoNuvio", NULL) || (key[0] && strcmp(key, builtin) && !keyFromNuvio) || manual_key_pending())
    return TKO_NOT_A_KEY;
  if (nvRequest && !strcmp(c, nvCandidate))
    return TKO_CHECKING;
  tmdb_key_drop_nuvio(); /* a changed credential supersedes the previous one, even if it fails validation */
  if (!key_ok(c))
    return TKO_NOT_A_KEY;
  char hex[65];
  validation_digest(c, hex);
  checkFromNuvio = 1;
  if (!strcmp(hex, store_get("nvTmdbValidated", ""))) {
    change_key(c, 1);
    checkSt = TK_KEPT;
    return TKO_SAME;
  }
  char url[2048], hdr[480];
  call_url("/configuration", c, url, sizeof url, hdr, sizeof hdr);
  nvRequest = net_get_hdr(url, hdr[0] ? hdr : NULL, on_nuvio_check, (void *)(uintptr_t)++nvCheckGen);
  if (!nvRequest) {
    checkSt = TK_NET;
    return TKO_NOT_A_KEY;
  }
  snprintf(nvCandidate, sizeof nvCandidate, "%s", c);
  checkSt = TK_CHECKING;
  return TKO_CHECKING;
}
int tmdb_key_offer(const char *k, int fromNuvio) {
  if (!inited)
    tmdb_init();
  drain();
  char c[420];
  strip_ws(k ? k : "", c, sizeof c);
  if (fromNuvio)
    return key[0] && !strcmp(c, key) ? TKO_SAME : offer_nuvio(c);
  if (!key_ok(c))
    return TKO_NOT_A_KEY; /* (a clipboard holding something else: nothing changes, nothing is asked) */
  if (!keyFromNuvio && !strcmp(c, key))
    return TKO_SAME;
  cancel_nuvio_check();
  store_remove("tmdbNoNuvio");
  char *o = strdup(c);
  if (!o)
    return 0;
  checkSt = TK_CHECKING;
  pthread_t t;
  if (pthread_create(&t, NULL, offer_thread, o)) {
    free(o);
    checkSt = TK_NET;
    return TKO_NOT_A_KEY;
  }
  pthread_detach(t);
  return TKO_CHECKING;
}
int tmdb_key_check_state(void) {
  drain();
  return checkSt;
}
int tmdb_key_from_nuvio(void) {
  drain();
  return keyFromNuvio;
}
int tmdb_builtin(void) {
  if (!inited)
    tmdb_init();
  return builtin[0] != 0;
}
unsigned tmdb_generation(void) {
  drain();
  return gen;
}
int tmdb_wanted(const char *id) {
  drain();
  return key[0] && strcmp(i18n_lang(), "en") && tmdb_imdb_id(id);
}
static int logo_only(const char *id) { /* English UI: an anime's logo is asked for, nothing else */
  drain();
  return key[0] && !strcmp(i18n_lang(), "en") && anime_id(id);
}
static int map_pending(const char *id) { /* English, Anime tab on, the AniList map still being read: not known yet */
  return key[0] && !strcmp(i18n_lang(), "en") && tmdb_imdb_id(id) && app_anime_on() && !anime_map_ready();
}
static Ent *ask(const char *type, const char *id, int light) {
  if (!tmdb_wanted(id)) {
    if (!logo_only(id))
      return NULL;
    light = 1; /* never the series' episodes in English */
  }
  Ent *e = find(id, 1);
  if (!e)
    return NULL;
  e->lastUse = app_frame();
  int full = !light && !strcmp(type, "series");
  if (e->state == S_NONE || (e->state == S_ERR && app_now() >= e->retryAt)) {
    e->state = S_PENDING;
    e->fullAsked = !light;
    enqueue(type, id, light, 0);
  } else if (full && !e->fullAsked && e->state == S_READY && e->v && e->v->pub.light && app_now() >= e->retryAt) {
    e->fullAsked = 1;
    enqueue(type, id, 0, 1);
  } /* finish an in-flight row lookup before asking for the page's episodes */
  return e;
}
int tmdb_state(const char *type, const char *id, int light) {
  Ent *e = ask(type, id, light);
  if (!e)
    return !light && map_pending(id) ? TMDB_PENDING : TMDB_OFF; /* (a page opened before the map is in asks again) */
  if (e->state == S_PENDING)
    return TMDB_PENDING;
  if (e->fullAsked && !light && !strcmp(type, "series"))
    return TMDB_PENDING; /* the page waits for the episodes */
  if (e->state == S_ERR)
    return TMDB_NONE;
  return e->v ? TMDB_READY : TMDB_NONE;
}
const TmdbLoc *tmdb_loc(const char *type, const char *id, int light) {
  Ent *e = ask(type, id, light);
  return e && e->v ? &e->v->pub : NULL;
}
const TmdbLoc *tmdb_peek(const char *id) {
  drain();
  Ent *e = tmdb_imdb_id(id) ? find(id, 0) : NULL;
  return e && e->v ? &e->v->pub : NULL;
}
void tmdb_first(const char *type, const char *id, int light) {
  if (ask(type, id, light))
    to_front(id);
}
int tmdb_wait(TmdbWait *w, const char *type, const char *id, int light, float maxSec) {
  if (logo_only(id) || (!light && map_pending(id))) { /* the logo comes in place: neither page nor hero waits */
    tmdb_first(type, id, 1);
    return 1;
  }
  if (strcmp(w->id, id) || w->light != light) {
    snprintf(w->id, sizeof w->id, "%s", id);
    w->light = light;
    w->at = app_now();
    tmdb_first(type, id, light);
  }
  if (tmdb_state(type, id, light) != TMDB_PENDING)
    return 1;
  return app_now() - w->at >= maxSec;
}
int tmdb_episode(const TmdbLoc *L, int season, int episode, const char **name, const char **overview) {
  if (name)
    *name = "";
  if (overview)
    *overview = "";
  if (!L || !L->neps)
    return 0;
  TmdbEp k = { season, episode, NULL, NULL };
  const TmdbEp *e = bsearch(&k, L->eps, (size_t)L->neps, sizeof k, ep_cmp);
  if (!e)
    return 0;
  if (name)
    *name = e->name;
  if (overview)
    *overview = e->overview;
  return 1;
}
static void set_str(cJSON *o, const char *k, const char *v) {
  cJSON *x = cJSON_GetObjectItemCaseSensitive(o, k);
  if (cJSON_IsString(x))
    cJSON_SetValuestring(x, v);
  else {
    cJSON_DeleteItemFromObjectCaseSensitive(o, k);
    cJSON_AddStringToObject(o, k, v);
  }
}
void tmdb_apply_meta(cJSON *m, const TmdbLoc *L) {
  if (!m || !L)
    return;
  const char *ul = i18n_lang();
  if (!strcmp(js_str(m, "_loc", ""), ul))
    return;
  if (!L->light)
    set_str(m, "_loc", ul); /* a row's lookup (no episodes): the page's still applies later */
  if (*L->name && strcmp(L->name, js_str(m, "name", "")))
    set_str(m, "locName", L->name);
  if (*L->overview)
    set_str(m, "description", L->overview);
  if (L->ngenres) {
    cJSON *g = cJSON_CreateArray();
    for (int i = 0; i < L->ngenres; i++)
      cJSON_AddItemToArray(g, cJSON_CreateString(L->genres[i]));
    if (!cJSON_GetObjectItemCaseSensitive(m, "_genresEn")) {
      cJSON *en = cJSON_DetachItemFromObjectCaseSensitive(m, "genres");
      cJSON_AddItemToObject(m, "_genresEn", en ? en : cJSON_CreateArray());
    } /* lookups (Similar) keep the English ones */
    else
      cJSON_DeleteItemFromObjectCaseSensitive(m, "genres");
    cJSON_AddItemToObject(m, "genres", g);
  }
  if (L->noLogo) {
    cJSON_DeleteItemFromObjectCaseSensitive(m, "locNoLogo");
    cJSON_AddTrueToObject(m, "locNoLogo");
  } else if (*L->logo)
    set_str(m, "locLogo", L->logo);
  if (*L->poster)
    set_str(m, "locPoster", L->poster);
  cJSON *v;
  cJSON_ArrayForEach(v, cJSON_GetObjectItemCaseSensitive(m, "videos")) {
    const char *nm, *ov;
    if (!tmdb_episode(L, (int)js_numstr(v, "season", -1), (int)js_numstr(v, "episode", -1), &nm, &ov))
      continue;
    int hasTitle = cJSON_GetObjectItemCaseSensitive(v, "title") != NULL,
        hasDesc = cJSON_GetObjectItemCaseSensitive(v, "description") != NULL;
    if (*nm) {
      if (hasTitle)
        set_str(v, "title", nm);
      if (cJSON_GetObjectItemCaseSensitive(v, "name") || !hasTitle)
        set_str(v, "name", nm);
    }
    if (*ov) {
      if (hasDesc)
        set_str(v, "description", ov);
      if (cJSON_GetObjectItemCaseSensitive(v, "overview") || !hasDesc)
        set_str(v, "overview", ov);
    }
  }
}
unsigned tmdb_request(const char *path, NetCb cb, void *ud) {
  drain();
  if (!key[0])
    return 0;
  char url[2048], hdr[480], cacheKey[2304];
  if (strlen(path) >= sizeof url)
    return 0;
  call_url(path, key, url, sizeof url, hdr, sizeof hdr);
  request_cache_key(cacheKey, sizeof cacheKey, requestKeyGen, path);
  return net_get_cached_json(url, hdr[0] ? hdr : NULL, cacheKey, REQUEST_MS, cb, ud);
}

/* Only the active series' group catalog, selected group and a candidate need to stay in memory.
   The shared request cache handles revisits. Results go stale with the credential or profile. */
typedef struct {
  char id[TMDB_EPORDER_ID_CAP];
  cJSON *data;
  unsigned request, token, stamp;
  int state;
  double retryAt;
} EpisodeGroups;
static struct {
  char imdb[16];
  unsigned keyGen, scope, revision, clock, token;
  EpisodeGroups catalog, groups[2];
  int tvId;
} EOG;

int tmdb_episode_group_id(const char *id) {
  static const char safe[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
  size_t n = id ? strspn(id, safe) : 0;
  return n > 0 && n < TMDB_EPORDER_ID_CAP && !id[n];
}
static void episode_groups_clear(EpisodeGroups *slot) {
  if (slot->request)
    net_cancel(slot->request);
  net_json_free(slot->data);
  memset(slot, 0, sizeof *slot);
}
static int episode_orders_current(void) {
  return EOG.keyGen == requestKeyGen && EOG.scope == store_scope_serial();
}
static void episode_orders_reset(const char *imdb) {
  episode_groups_clear(&EOG.catalog);
  for (size_t i = 0; i < sizeof EOG.groups / sizeof EOG.groups[0]; i++)
    episode_groups_clear(&EOG.groups[i]);
  snprintf(EOG.imdb, sizeof EOG.imdb, "%s", imdb);
  EOG.keyGen = requestKeyGen;
  EOG.scope = store_scope_serial();
  EOG.tvId = 0;
  EOG.revision++;
}
static EpisodeGroups *episode_groups_answer(void *ud) {
  unsigned token = (unsigned)(uintptr_t)ud;
  if (!episode_orders_current())
    return NULL;
  EpisodeGroups *slots[] = { &EOG.catalog, &EOG.groups[0], &EOG.groups[1] };
  for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++)
    if (slots[i]->request && slots[i]->token == token) {
      slots[i]->request = 0;
      return slots[i];
    }
  return NULL;
}
static void episode_groups_finish(EpisodeGroups *slot, cJSON *data) {
  slot->request = 0;
  slot->data = data;
  slot->state = data ? TMDB_READY : TMDB_NONE;
  slot->retryAt = app_now() + ERR_SEC;
  EOG.revision++;
}
static void on_episode_groups(int st, const unsigned char *body, size_t n, void *ud) {
  EpisodeGroups *slot = episode_groups_answer(ud);
  if (!slot)
    return;
  cJSON *root = st == 200 && n ? net_json(body) : NULL;
  int catalog = slot == &EOG.catalog;
  const cJSON *list = js_arr(root, catalog ? "results" : "groups");
  int valid = catalog || !strcmp(js_str(root, "id", ""), slot->id);
  cJSON *owned = valid && list ? cJSON_DetachItemViaPointer(root, (cJSON *)list) : NULL;
  net_json_free(root);
  episode_groups_finish(slot, owned);
}
static void episode_groups_request(EpisodeGroups *slot, const char *path, NetCb cb) {
  slot->state = TMDB_PENDING;
  slot->token = ++EOG.token;
  slot->request = tmdb_request(path, cb, (void *)(uintptr_t)slot->token);
  if (!slot->request)
    episode_groups_finish(slot, NULL);
}
static void on_episode_find(int st, const unsigned char *body, size_t n, void *ud) {
  EpisodeGroups *slot = episode_groups_answer(ud);
  if (!slot)
    return;
  cJSON *root = st == 200 && n ? net_json(body) : NULL;
  const cJSON *results = js_arr(root, "tv_results");
  const cJSON *show = cJSON_GetArraySize(results) == 1 ? cJSON_GetArrayItem(results, 0) : NULL;
  double id = js_num(show, "id", 0);
  net_json_free(root);
  if (!(id > 0 && id <= INT_MAX && id == (int)id)) {
    episode_groups_finish(slot, NULL);
    return;
  }
  EOG.tvId = (int)id;
  char path[64];
  snprintf(path, sizeof path, "/tv/%d/episode_groups", EOG.tvId);
  episode_groups_request(slot, path, on_episode_groups);
}
static int episode_groups_due(const EpisodeGroups *slot) {
  return slot->state == TMDB_OFF || (slot->state == TMDB_NONE && app_now() >= slot->retryAt);
}
int tmdb_episode_orders(const char *imdb, const cJSON **orders) {
  *orders = NULL;
  if (!tmdb_imdb_id(imdb))
    return TMDB_OFF;
  drain();
  if (!episode_orders_current() || strcmp(EOG.imdb, imdb))
    episode_orders_reset(imdb);
  if (!key[0])
    return TMDB_OFF;
  EpisodeGroups *slot = &EOG.catalog;
  if (episode_groups_due(slot)) {
    char path[80];
    if (EOG.tvId) {
      snprintf(path, sizeof path, "/tv/%d/episode_groups", EOG.tvId);
      episode_groups_request(slot, path, on_episode_groups);
    } else {
      snprintf(path, sizeof path, "/find/%s?external_source=imdb_id", EOG.imdb);
      episode_groups_request(slot, path, on_episode_find);
    }
  }
  *orders = slot->data;
  return slot->state;
}
int tmdb_episode_group(const char *imdb, const char *groupId, const cJSON **groups) {
  *groups = NULL;
  if (!tmdb_episode_group_id(groupId))
    return TMDB_OFF;
  const cJSON *orders;
  int state = tmdb_episode_orders(imdb, &orders);
  if (state != TMDB_READY)
    return state;
  const cJSON *entry;
  cJSON_ArrayForEach(entry, orders)
    if (!strcmp(js_str(entry, "id", ""), groupId))
      break;
  if (!entry)
    return TMDB_NONE;
  EpisodeGroups *slot = &EOG.groups[0];
  for (size_t i = 0; i < sizeof EOG.groups / sizeof EOG.groups[0]; i++) {
    EpisodeGroups *candidate = &EOG.groups[i];
    if (!strcmp(candidate->id, groupId)) {
      slot = candidate;
      break;
    }
    if (candidate->stamp < slot->stamp)
      slot = candidate;
  }
  if (strcmp(slot->id, groupId)) {
    episode_groups_clear(slot);
    snprintf(slot->id, sizeof slot->id, "%s", groupId);
  }
  slot->stamp = ++EOG.clock;
  if (episode_groups_due(slot)) {
    char path[96];
    snprintf(path, sizeof path, "/tv/episode_group/%s", slot->id);
    episode_groups_request(slot, path, on_episode_groups);
  }
  *groups = slot->data;
  return slot->state;
}
unsigned tmdb_episode_orders_revision(void) {
  drain();
  if (!episode_orders_current() && EOG.imdb[0])
    episode_orders_reset("");
  return EOG.revision;
}
