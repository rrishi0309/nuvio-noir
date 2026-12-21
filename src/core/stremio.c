#include <ctype.h>
#include <limits.h>
#include <math.h>
#include "core/anime_map.h"
#include "core/stremio.h"
#include "core/streamid.h"
#include "core/bgtrailer.h"
#include "core/audiolang.h"
#include "core/app.h"
#include <strings.h>
#include "core/net.h"
#include "core/store.h"
#include "core/json.h"
#include "core/i18n.h"
#include "core/addons.h"
#include "core/anime_addon.h"
#include "core/nuvio.h"
#include "core/nuvio_merge.h"
#include "core/stprof.h"
#include "core/nuvio_home.h"
#include "core/best.h"
#include "core/fmtfacts.h"
#include "core/prefetch.h"
#include "core/playpolicy.h"
#include "core/reltime.h"
#include "core/upnext.h"
#include "core/tvmix.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <zlib.h>
#include <SDL2/SDL.h>

static unsigned libVer = 1;
static Uint32 libSyncT;
static int libSyncing;
static void streams_scope_moved(void);

/* ---- small helpers ------------------------------------------------------------------------ */
static int urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  static const char *hex = "0123456789ABCDEF";
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
        c == '.' || c == '~')
      out[o++] = (char)c;
    else {
      out[o++] = '%';
      out[o++] = hex[c >> 4];
      out[o++] = hex[c & 15];
    }
  }
  out[o] = 0;
  return !*s;
}
static void now_iso(char *out, size_t cap) {
  time_t t = time(NULL);
  struct tm tm;
  gmtime_r(&t, &tm);
  strftime(out, cap, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
}
static double tms(const cJSON *v) { /* _mtime as epoch ms or ISO text */
  if (cJSON_IsNumber(v))
    return v->valuedouble;
  if (cJSON_IsString(v) && v->valuestring) {
    struct tm tm;
    memset(&tm, 0, sizeof tm);
    int ms = 0;
    if (sscanf(v->valuestring, "%d-%d-%dT%d:%d:%d.%d", &tm.tm_year, &tm.tm_mon, &tm.tm_mday, &tm.tm_hour, &tm.tm_min,
               &tm.tm_sec, &ms) >= 6) {
      tm.tm_year -= 1900;
      tm.tm_mon -= 1;
      return (double)timegm(&tm) * 1000 + ms;
    }
  }
  return 0;
}
int sb_is_imdb(const char *id) {
  return id && id[0] == 't' && id[1] == 't';
}
/* a file size an addon (or a kept pick) names: none for what no file has (negative, NaN, infinite, 100 TB and up) */
static double sane_size(double d) {
  return d > 0 && d < 1e14 ? d : 0;
}
static void copy_str(char *dst, size_t cap, const char *s) {
  if (!cap)
    return;
  if (!s) {
    dst[0] = 0;
    return;
  }
  size_t n = strlen(s);
  if (n >= cap)
    n = cap - 1;
  memmove(dst, s, n);
  dst[n] = 0;
}
/* picture addresses are rewritten for every card in every frame: a plain search (the library's strstr prepares each
   needle first, and printf copies), both measured on the TV's drawing thread */
static char *find_in(const char *h, const char *n) {
  size_t k = strlen(n);
  for (const char *p = strchr(h, n[0]); p; p = strchr(p + 1, n[0]))
    if (!strncmp(p, n, k))
      return (char *)p;
  return NULL;
}
static void replace_in(char *s, size_t cap, const char *from, const char *to) {
  char *p = find_in(s, from);
  if (!p)
    return;
  size_t fl = strlen(from), tl = strlen(to), rest = strlen(p + fl);
  if ((size_t)(p - s) + tl + rest + 1 > cap)
    return;
  memmove(p + tl, p + fl, rest + 1);
  memcpy(p, to, tl);
}

/* ---- account ------------------------------------------------------------------------------ */
int sb_init(void) {
  return 1;
}
const char *sb_auth_key(void) {
  return store_get("authKey", NULL);
}
static int acctGen;
int acct_is_nuvio(void) {
  return !strcmp(store_get("acctKind", ""), "nuvio");
}
int sb_signed_in(void) {
  if (acct_is_nuvio())
    return nv_signed_in() && nv_profile_current() > 0;
  return sb_auth_key() != NULL;
}
const char *sb_user_email(void) {
  if (acct_is_nuvio())
    return nv_email();
  return js_str(store_node("user"), "email", "");
}
const char *sb_user_id(void) {
  if (acct_is_nuvio())
    return nv_user_key();
  return js_str(store_node("user"), "_id", "");
}
typedef struct {
  SbCb cb;
  void *ud;
} CbBox;
static void on_login(int st, const unsigned char *b, size_t n, void *ud) {
  CbBox *x = ud;
  if (st == -1) {
    free(x);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *r = js_obj(j, "result");
  const char *ak = js_str(r, "authKey", NULL);
  if (ak) {
    store_set("authKey", ak);
    const cJSON *u = js_obj(r, "user");
    if (u)
      store_set_node("user", cJSON_Duplicate(u, 1));
    store_flush();
    x->cb(1, NULL, x->ud);
  } else {
    const cJSON *e = js_obj(j, "error");
    x->cb(0, js_str(e, "message", st ? "Sign-in failed" : "No connection"), x->ud);
  }
  net_json_free(j);
  free(x);
}
unsigned sb_login(const char *email, const char *password, SbCb cb, void *ud) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "email", email);
  cJSON_AddStringToObject(o, "password", password);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  CbBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  unsigned req = net_post_json(STREMIO_API "/api/login", body, on_login, x);
  free(body);
  return req;
}
static void on_user(int st, const unsigned char *b, size_t n, void *ud) {
  CbBox *x = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *r = js_obj(j, "result");
  if (r)
    store_set_node("user", cJSON_Duplicate(r, 1));
  store_flush();
  net_json_free(j);
  x->cb(1, NULL, x->ud);
  free(x);
}
void sb_finish_login(const char *ak, SbCb cb, void *ud) {
  store_set("authKey", ak);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  CbBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  net_post_json(STREMIO_API "/api/getUser", body, on_user, x);
  free(body);
}
void sb_logout(void) {
  if (acct_is_nuvio()) {
    nv_logout();
    return;
  }
  const char *ak = sb_auth_key();
  if (ak) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "authKey", ak);
    char *body = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    net_post_json(STREMIO_API "/api/logout", body, NULL, NULL);
    free(body);
  }
  sb_forget_local();
}
void sb_forget_local(void) {
  streams_scope_moved();
  store_scope_forget("stremio.");
  store_remove("authKey");
  store_remove("user");
  store_remove("addons");
  store_remove("lib");
  store_remove("cwDismissed");
  store_remove("historyHidden");
  store_remove("searchHistory");
  store_remove("searchHistoryOff");
  store_remove("seriesTrackPrefs");
  store_remove("rememberSeriesTracks");
  store_remove("episodeOrders");
  store_remove("releaseGroups");
  store_remove("tvMix");
  store_remove("episodeGuide");
  store_remove("homeRows");
  store_remove("savedCollections");
  store_remove("liveRows");
  store_remove("recentChannels");
  store_remove("tvReminders");
  store_remove("sceneMarks");
  store_remove("remoteRed");
  store_remove("remoteGreen");
  store_remove("remoteYellow");
  store_remove("remoteBlue");
  store_remove("preserveAddonOrder");
  store_remove("discoverMovie");
  store_remove("discoverTV");
  store_remove("recsDismissed"); /* (the account's "Not interested", as the Nuvio sign-out and the swap treat it) */
  store_remove("recsDismissedTT");
  store_remove("streams");
  sp_forget(); /* (the profiles made here, and what each of them kept) */
  store_flush();
  store_forget_copies(); /* (the old copies of state.json keep the sign-in key) */
  lib_invalidate();
}
/* addons */
cJSON *sb_addons_account(void) {
  cJSON *a = store_node("addons");
  return cJSON_IsArray(a) ? a : NULL;
}
/* the account's addons, and (Anime tab on) the Anime Kitsu addon after them: kept on this device only */
cJSON *sb_addons(void) {
  return anime_addons_merge(sb_addons_account());
}
/* an addon can be switched off on this TV only (Settings > Addons): a local choice, never synced back to the
   account. Off, it gives no rows, metadata or streams here */
void sb_addon_key(const cJSON *a, char *out, size_t cap) {
  const char *id = js_str(js_obj(a, "manifest"), "id", NULL);
  copy_str(out, cap, id && *id ? id : js_str(a, "transportUrl", ""));
}
int sb_addon_on(const cJSON *a) {
  if (anime_addon_is_local(a))
    return 1;
  char k[300], sk[320];
  sb_addon_key(a, k, sizeof k);
  snprintf(sk, sizeof sk, "adOn_%s", k);
  return strcmp(store_get(sk, "true"), "false") != 0;
}
typedef struct {
  void (*cb)(int, void *);
  void *ud;
  int gen;
} ChBox;
static void on_addons(int st, const unsigned char *b, size_t n, void *ud) {
  ChBox *x = ud;
  if (x->gen != acctGen) {
    if (x->cb)
      x->cb(0, x->ud);
    free(x);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *got = js_arr(js_obj(j, "result"), "addons");
  int changed = 0;
  if (got && cJSON_GetArraySize(got)) {
    char *next = cJSON_PrintUnformatted(got);
    cJSON *cur = sb_addons_account();
    char *curs = cur ? cJSON_PrintUnformatted(cur) : NULL;
    if (!curs || strcmp(curs, next)) {
      store_set_node("addons", cJSON_Duplicate(got, 1));
      store_flush();
      changed = 1;
    }
    free(next);
    free(curs);
  }
  net_json_free(j);
  if (x->cb)
    x->cb(changed, x->ud);
  free(x);
}
void sb_sync_addons(void (*cb)(int, void *), void *ud) {
  if (acct_is_nuvio()) {
    nv_sync_addons(cb, ud);
    return;
  }
  const char *ak = sb_auth_key();
  if (!ak) {
    if (cb)
      cb(0, ud);
    return;
  }
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddBoolToObject(o, "update", 1);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  ChBox *x = malloc(sizeof *x);
  x->cb = cb;
  x->ud = ud;
  x->gen = acctGen;
  net_post_json(STREMIO_API "/api/addonCollectionGet", body, on_addons, x);
  free(body);
}
/* ---- catalogs ------------------------------------------------------------------------------ */
static const char *type_label(const char *t) {
  return !strcmp(t, "movie") ? T("Movies") : !strcmp(t, "series") ? T("Series") : t;
}
static void def_url(CatalogDef *d) {
  char t[220];
  snprintf(t, sizeof t, "%s%s.json", d->extra[0] ? "/" : "", d->extra);
  addon_join(d->url, sizeof d->url, d->path, t);
}
static void def_set(CatalogDef *d, const char *title, const char *type, const char *path, const char *extra, int skip,
                    const char *key) {
  memset(d, 0, sizeof *d);
  copy_str(d->title, sizeof d->title, title);
  copy_str(d->type, sizeof d->type, type);
  copy_str(d->path, sizeof d->path, path);
  copy_str(d->extra, sizeof d->extra, extra ? extra : "");
  d->skip = skip;
  copy_str(d->key, sizeof d->key, key);
  def_url(d);
}
/* What to watch next: its rows head Home wherever the addon sits in the account (Home has room for only the first few)
 */
#define PINNED_ADDON "io.github.better-stremio.whattowatchnext"
static int addon_pinned(const cJSON *ad) {
  char k[300];
  sb_addon_key(ad, k, sizeof k);
  return !strcmp(k, PINNED_ADDON);
}
/* every installed catalog a board can show, in addon order (as the official board): one asked with nothing chosen,
   or with the first option of each required property (Cinemeta's "year" with this year); never one that needs a
   search or a list of ids */
/* the Nuvio account's Home settings, or NULL (another account, or none set: Home as before) */
static const cJSON *nv_home_items(void) {
  const cJSON *items = acct_is_nuvio() ? store_node("nvHomeCats") : NULL;
  return cJSON_IsArray(items) && cJSON_GetArraySize(items) ? items : NULL;
}
static void ref_key(const CatRef *r, char *out, size_t cap) {
  snprintf(out, cap, "a%d_%d", r->ai, r->ci);
}
static void ref_def(const CatRef *r, CatalogDef *d) {
  const char *ctype = js_str(r->cat, "type", ""), *cid = js_str(r->cat, "id", ""), *nm = js_str(r->cat, "name", "");
  char base[ADDON_URL_MAX], ex[200], title[96], key[48], path[ADDON_URL_MAX], te[96], ie[300], t[420];
  addon_base(r->ad, base, sizeof base);
  addon_cat_default_extra(r->cat, ex, sizeof ex);
  if (r->title)
    copy_str(title, sizeof title, r->title);
  else
    snprintf(title, sizeof title, "%s%s%s", nm, *nm ? " · " : "", type_label(ctype));
  ref_key(r, key, sizeof key);
  addon_urlenc(ctype, te, sizeof te);
  addon_urlenc(cid, ie, sizeof ie);
  snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
  addon_join(path, sizeof path, base, t);
  def_set(d, title, ctype, path, ex, addon_cat_extra(r->cat, "skip", NULL, NULL, NULL), key);
  d->epg = !strcmp(ctype, "tv") && js_bool(js_obj(js_obj(r->ad, "manifest"), "behaviorHints"), "epgProvider", 0) &&
           addon_cat_extra(r->cat, "date", NULL, NULL, NULL);
}
#define HOME_ROWS 8
#define HOME_MAX 64
/* home: Home's list (a Nuvio account's own settings applied: only the best max, at most HOME_MAX, are kept while the
   catalogues are walked, however many there are); else every catalogue, in addon order. eligible: how many catalogues
   there were before the settings left some out. skipHome: leave out the ones Home shows */
static int board_defs(CatalogDef *out, int max, int skipHome, int home, int *eligible, BoardChoice *choices) {
  CatRef best[HOME_MAX];
  CatalogDef onHome[HOME_ROWS];
  int nHome = skipHome && !home ? board_defs(onHome, HOME_ROWS, 0, 1, NULL, NULL) : 0;
  const cJSON *items = home ? nv_home_items() : NULL;
  const cJSON *prefs = home ? store_node("homeRows") : NULL;
  int nb = 0, n = 0, seen = 0;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (eligible)
    *eligible = 0;
  if (!a)
    return 0;
  if (max > HOME_MAX && home)
    max = HOME_MAX;
  int ai = 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad) || addon_pinned(ad)) {
      ai++;
      continue;
    }
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    int ci = 0;
    if (cats)
      cJSON_ArrayForEach(cat, cats) {
        const char *ctype = js_str(cat, "type", NULL), *cid = js_str(cat, "id", NULL);
        char ex[200];
        if (ctype && !strcmp(ctype, "library")) {
          ci++;
          continue;
        } /* a debrid service's own file list (AIOStreams' "TorBox" library): no artwork, no row */
        if (ctype && cid && *ctype && *cid && addon_cat_default_extra(cat, ex, sizeof ex) == 0) {
          CatRef ref = { ad, cat, ai, ci, seen, 0, 0, NULL };
          if (home) {
            if (nv_home_ref(items, &ref) && (nv_home_local(prefs, &ref) || choices) && max > 0) {
              int pos = nb;
              while (pos > 0 && nv_home_cmp(&ref, &best[pos - 1]) < 0)
                --pos;
              if (pos < max) {
                if (nb < max)
                  ++nb;
                memmove(best + pos + 1, best + pos, (size_t)(nb - pos - 1) * sizeof *best);
                best[pos] = ref;
              }
            }
          } else if (n < max) {
            char key[48];
            int shown = 0;
            ref_key(&ref, key, sizeof key);
            for (int i = 0; i < nHome && !shown; i++)
              shown = !strcmp(onHome[i].key, key);
            if (!shown)
              ref_def(&ref, &out[n++]);
          }
          seen++;
        }
        ci++;
      }
    ai++;
  }
  if (eligible)
    *eligible = seen;
  for (int i = 0; i < nb; i++) {
    if (choices) {
      BoardChoice *row = &choices[n++];
      CatalogDef def;
      ref_def(&best[i], &def);
      nv_home_key(&best[i], row->key);
      copy_str(row->title, sizeof row->title, def.title);
      copy_str(row->addon, sizeof row->addon, addon_name(best[i].ad));
      row->selected = !js_bool(prefs, row->key, 0);
    } else
      ref_def(&best[i], &out[n++]);
  }
  return n;
}
int sb_home_choices(BoardChoice *out, int max) {
  return board_defs(NULL, max, 0, 1, NULL, out);
}
int sb_pinned_defs(CatalogDef *out, int max) {
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad, *items = nv_home_items();
  if (!a)
    return 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad) || !addon_pinned(ad))
      continue;
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    if (!cats)
      continue;
    char base[ADDON_URL_MAX];
    addon_base(ad, base, sizeof base);
    cJSON_ArrayForEach(cat, cats) {
      const char *ct = js_str(cat, "type", NULL), *ci = js_str(cat, "id", NULL), *nm = js_str(cat, "name", "");
      char ex[200];
      if (!ct || !ci || n >= max || addon_cat_default_extra(cat, ex, sizeof ex))
        continue;
      char title[96], key[48], path[ADDON_URL_MAX], te[96], ie[300], t[420];
      const cJSON *it = items ? nv_home_item(items, ad, ct, ci) : NULL;
      const char *custom = it ? js_str(it, "custom_title", "") : "";
      if (nv_home_hidden(it))
        continue;
      if (*custom)
        copy_str(title, sizeof title, custom);
      else
        snprintf(title, sizeof title, "%s: %s", nm, type_label(ct));
      snprintf(key, sizeof key, "pin_%d", n);
      addon_urlenc(ct, te, sizeof te);
      addon_urlenc(ci, ie, sizeof ie);
      snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
      addon_join(path, sizeof path, base, t);
      def_set(&out[n++], title, ct, path, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), key);
    }
  }
  return n;
}
static int home_defs(CatalogDef *out, int max, int limit) {
  int eligible, n = board_defs(out, max < limit ? max : limit, 0, 1, &eligible, NULL);
  if (!n && !eligible) {
    const char *defs[4][4] = { { "Popular · Movies", "movie", CINEMETA "/catalog/movie/top", "cin_m_top" },
                               { "Popular · Series", "series", CINEMETA "/catalog/series/top", "cin_s_top" },
                               { "Top Rated · Movies", "movie", CINEMETA "/catalog/movie/imdbRating", "cin_m_ir" },
                               { "Top Rated · Series", "series", CINEMETA "/catalog/series/imdbRating", "cin_s_ir" } };
    for (int i = 0; i < 4 && n < max; i++)
      def_set(&out[n++], defs[i][0], defs[i][1], defs[i][2], NULL, 1, defs[i][3]);
  }
  return n;
}
int sb_home_defs(CatalogDef *out, int max) {
  return home_defs(out, max, HOME_ROWS);
}
/* every catalogue Home can show, for a screen that asks its rows only as the focus nears them */
int sb_home_defs_all(CatalogDef *out, int max) {
  return home_defs(out, max, max);
}
/* Discover: Cinemeta's trending and top rated, its genres (the ones its manifest offers), then the installed catalogs
   Home has no room for */
int sb_disc_defs(CatalogDef *out, int max, const char *type, int own) {
  /* type NULL: Discover as it was (phones); "series" / "movie": the Shows or Movies tab, only catalogs of that type */
  const char *defs[4][4] = { { "Trending · Movies", "movie", CINEMETA "/catalog/movie/top", "d_m_top" },
                             { "Trending · Series", "series", CINEMETA "/catalog/series/top", "d_s_top" },
                             { "Top Rated · Movies", "movie", CINEMETA "/catalog/movie/imdbRating", "d_m_ir" },
                             { "Top Rated · Series", "series", CINEMETA "/catalog/series/imdbRating", "d_s_ir" } };
  const char *genres[5] = { "Action", "Comedy", "Sci-Fi", "Drama", "Horror" };
  const char *sgenres[5] = { "Drama", "Comedy", "Crime", "Sci-Fi", "Animation" };
  int n = 0, ser = type && !strcmp(type, "series");
  for (int i = 0; i < 4 && n < max; i++)
    if (type ? !strcmp(type, defs[i][1]) : i < 3)
      def_set(&out[n++], defs[i][0], defs[i][1], defs[i][2], NULL, 1, defs[i][3]);
  for (int i = 0; i < 5 && n < max; i++) {
    char ex[64] = "", key[24];
    addon_extra_add(ex, sizeof ex, "genre", ser ? sgenres[i] : genres[i]);
    snprintf(key, sizeof key, ser ? "d_sg_%d" : "d_g_%d", i);
    def_set(&out[n++], ser ? sgenres[i] : genres[i], ser ? "series" : "movie",
            ser ? CINEMETA "/catalog/series/top" : CINEMETA "/catalog/movie/top", ex, 1, key);
  }
  if (n < max &&
      !own) { /* own: the Shows / Movies tabs keep to their own rows; the addons' catalogues are on the Catalogue */
    int m = board_defs(out + n, max - n, 1, 0, NULL, NULL), w = n;
    for (int i = 0; i < m; i++)
      if (!type || !strcmp(out[n + i].type, type)) {
        if (w != n + i)
          out[w] = out[n + i];
        w++;
      }
    n = w;
  }
  return n;
}
/* Shows / Movies without For You: Cinemeta's own catalogues by genre. Each genre has its row names (films, series) and
   a "Top rated" one; they are literal so the string tables can find them */
typedef struct {
  const char *g, *f, *s, *tf, *ts;
} KGenre;
static const KGenre KG[] = {
  { "Action", "Action films", "Action series", "Top rated action films", "Top rated action series" },
  { "Adventure", "Adventure films", "Adventure series", "Top rated adventure films", "Top rated adventure series" },
  { "Animation", "Animated films", "Animated series", "Top rated animated films", "Top rated animated series" },
  { "Biography", "Biographical films", "Biographical series", "Top rated biographical films",
    "Top rated biographical series" },
  { "Comedy", "Comedy films", "Comedy series", "Top rated comedy films", "Top rated comedy series" },
  { "Crime", "Crime films", "Crime series", "Top rated crime films", "Top rated crime series" },
  { "Documentary", "Documentaries", "Docuseries", "Top rated documentaries", "Top rated docuseries" },
  { "Drama", "Drama films", "Drama series", "Top rated drama films", "Top rated drama series" },
  { "Family", "Family films", "Family series", "Top rated family films", "Top rated family series" },
  { "Fantasy", "Fantasy films", "Fantasy series", "Top rated fantasy films", "Top rated fantasy series" },
  { "History", "Historical films", "Historical series", "Top rated historical films", "Top rated historical series" },
  { "Horror", "Horror films", "Horror series", "Top rated horror films", "Top rated horror series" },
  { "Mystery", "Mystery films", "Mystery series", "Top rated mystery films", "Top rated mystery series" },
  { "Romance", "Romance films", "Romance series", "Top rated romance films", "Top rated romance series" },
  { "Sci-Fi", "Sci-fi films", "Sci-fi series", "Top rated sci-fi films", "Top rated sci-fi series" },
  { "Sport", "Sports films", "Sports series", "Top rated sports films", "Top rated sports series" },
  { "Thriller", "Thrillers", "Thriller series", "Top rated thrillers", "Top rated thriller series" },
  { "War", "War films", "War series", "Top rated war films", "Top rated war series" },
  { "Western", "Westerns", "Western series", "Top rated westerns", "Top rated western series" },
  { "Reality-TV", "Reality TV", "Reality TV", "Top rated reality TV", "Top rated reality TV" },
  { "Talk-Show", "Talk shows", "Talk shows", "Top rated talk shows", "Top rated talk shows" },
  { "Game-Show", "Game shows", "Game shows", "Top rated game shows", "Top rated game shows" },
};
#define NKG ((int)(sizeof KG / sizeof KG[0]))
#define KMAXG 40
/* the genres Cinemeta's manifest offers for its "top" catalogue of a type (as the addon spells them) */
static int kind_genres(const char *type, char g[][32]) {
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad, *cat, *ex, *o;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      const cJSON *m = js_obj(ad, "manifest");
      if (!sb_addon_on(ad) || strcmp(js_str(m, "id", ""), "com.linvo.cinemeta"))
        continue;
      cJSON_ArrayForEach(cat, js_arr(m, "catalogs")) {
        if (strcmp(js_str(cat, "type", ""), type) || strcmp(js_str(cat, "id", ""), "top"))
          continue;
        const cJSON *opts = js_arr(cat, "genres");
        cJSON_ArrayForEach(ex, js_arr(cat, "extra"))
          if (!strcmp(js_str(ex, "name", ""), "genre") && js_arr(ex, "options"))
            opts = js_arr(ex, "options");
        cJSON_ArrayForEach(o, opts)
          if (cJSON_IsString(o) && n < KMAXG)
            copy_str(g[n++], 32, o->valuestring);
        if (n)
          return n;
      }
    }
  for (int i = 0; i < NKG && n < KMAXG; i++) /* no manifest in the account: what Cinemeta has offered */
    if (i < NKG - 3 || !strcmp(type, "series"))
      copy_str(g[n++], 32, KG[i].g);
  return n;
}
static int kind_push(CatalogDef *out, int *n, int cap, const CatalogDef *home, int nh, const char *title,
                     const char *type, const char *what, const char *genre, const char *key) {
  char ex[64] = "", path[ADDON_URL_MAX];
  CatalogDef d;
  if (*n >= cap)
    return 0;
  if (genre)
    addon_extra_add(ex, sizeof ex, "genre", genre);
  snprintf(path, sizeof path, CINEMETA "/catalog/%s/%s", type, what);
  def_set(&d, title, type, path, ex, 1, key);
  for (int h = 0; h < nh; h++)
    if (!strcmp(home[h].url, d.url))
      return 0; /* Home has this row: not twice */
  out[(*n)++] = d;
  return 1;
}
static void kind_genre_row(CatalogDef *out, int *n, int cap, const CatalogDef *home, int nh, const char *type,
                           const char *g, int gi, int top) {
  const KGenre *kg = NULL;
  char title[96], key[48];
  int ser = !strcmp(type, "series");
  for (int i = 0; i < NKG && !kg; i++)
    if (!strcmp(KG[i].g, g))
      kg = &KG[i];
  if (kg)
    copy_str(title, sizeof title, T(top ? (ser ? kg->ts : kg->tf) : (ser ? kg->s : kg->f)));
  else
    snprintf(title, sizeof title, top ? "Top rated %s" : "%s", g);
  snprintf(key, sizeof key, "k_%c_%c%d", type[0], top ? 'r' : 'g', gi);
  kind_push(out, n, cap, home, nh, title, type, top ? "imdbRating" : "top", g, key);
}
/* Shows ("series") or Movies ("movie") of Cinemeta: Trending, New in {year}, Top rated, then a row per genre (Drama,
   Comedy, Action, Crime, Sci-Fi first) with its "Top rated" row four places later. 36 rows, 20 when lowMem. A row whose
   address Home already has is left out */
int sb_kind_defs(CatalogDef *out, int max, const char *type, int lowMem) {
  int ser = !strcmp(type, "series"), cap = lowMem ? 20 : 36, n = 0, nh;
  static CatalogDef home[12]; /* (the main thread only) */
  char title[96], key[48], gl[KMAXG][32], gx[16];
  static const char *const first[5] = { "Drama", "Comedy", "Action", "Crime", "Sci-Fi" };
  time_t t = time(NULL);
  struct tm tm;
  if (max < cap)
    cap = max;
  nh = sb_home_defs(home, 12);
  localtime_r(&t, &tm);
  snprintf(key, sizeof key, "k_%c_top", type[0]);
  kind_push(out, &n, cap, home, nh, ser ? T("Trending series") : T("Trending films"), type, "top", NULL, key);
  snprintf(title, sizeof title, "%s %d", T("New in"), tm.tm_year + 1900);
  snprintf(gx, sizeof gx, "%d", tm.tm_year + 1900);
  snprintf(key, sizeof key, "k_%c_year", type[0]);
  kind_push(out, &n, cap, home, nh, title, type, "year", gx, key);
  snprintf(key, sizeof key, "k_%c_ir", type[0]);
  kind_push(out, &n, cap, home, nh, ser ? T("Top rated series") : T("Top rated films"), type, "imdbRating", NULL, key);
  int ng = kind_genres(type, gl), order[KMAXG], no = 0;
  for (int f = 0; f < 5; f++)
    for (int i = 0; i < ng; i++)
      if (!strcmp(gl[i], first[f]))
        order[no++] = i;
  for (int i = 0; i < ng; i++) {
    int in = 0;
    for (int j = 0; j < no && !in; j++)
      in = order[j] == i;
    if (!in)
      order[no++] = i;
  }
  /* G1 G2 G3, then each further genre followed by the Top rated row of the one three before it; the rest at the end */
  for (int i = 0; i < no && n < cap; i++) {
    kind_genre_row(out, &n, cap, home, nh, type, gl[order[i]], order[i], 0);
    if (i >= 3)
      kind_genre_row(out, &n, cap, home, nh, type, gl[order[i - 3]], order[i - 3], 1);
  }
  for (int i = no > 3 ? no - 3 : 0; i < no && n < cap; i++)
    kind_genre_row(out, &n, cap, home, nh, type, gl[order[i]], order[i], 1);
  return n;
}
/* the Catalogue tab: every installed catalogue of every addon, in addon order (Home's first rows too) */
int sb_all_defs(CatalogDef *out, int max) {
  return board_defs(out, max, 0, 0, NULL, NULL);
}
/* Adapted from Better Stremio #313. Settings lists only enabled addons with at least one usable channel row.
   Missing preferences fall back to all. Search still sees every enabled addon. */
static int live_cat(const cJSON *cat, char extra[CATALOG_EXTRA_CAP]) {
  return !strcmp(js_str(cat, "type", ""), "tv") && *js_str(cat, "id", "") &&
         addon_cat_default_extra(cat, extra, CATALOG_EXTRA_CAP) >= 0;
}
static int live_addon(const cJSON *ad) {
  if (!sb_addon_on(ad))
    return 0;
  const cJSON *cat;
  char extra[CATALOG_EXTRA_CAP];
  cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs"))
    if (live_cat(cat, extra))
      return 1;
  return 0;
}
static void live_choice(BoardChoice *row, const char *key, const char *title, int selected) {
  copy_str(row->key, sizeof row->key, key);
  copy_str(row->title, sizeof row->title, title);
  row->selected = selected;
}
/* Either catalogue definitions or a deduplicated picker of the categories these catalogues can actually serve. */
static int live_rows(const cJSON *addons, const cJSON *only, const char *genre, CatalogDef *defs, BoardChoice *choices,
                     int max) {
  const cJSON *ad, *cat;
  int ai = 0, n = 0;
  cJSON_ArrayForEach(ad, addons) {
    ai++;
    if ((only && ad != only) || !sb_addon_on(ad))
      continue;
    int ci = 0;
    cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs")) {
      ci++;
      char extra[CATALOG_EXTRA_CAP];
      if (!live_cat(cat, extra))
        continue;
      const char *name = js_str(cat, "name", T("Live TV"));
      char title[96];
      const CatRef ref = { .ad = ad, .cat = cat, .title = title, .ai = ai, .ci = ci };
      int required;
      const cJSON *opts, *g;
      addon_cat_extra(cat, "genre", &required, &opts, NULL);
      /* All providers together: one row each. One provider: expand categories, keeping the optional all row. */
      if (defs && !*genre && (!only || !required || !opts)) {
        snprintf(title, sizeof title, "%s · %s", name, addon_name(ad));
        ref_def(&ref, &defs[n++]);
        if (n >= max)
          return n;
        if (!only)
          continue;
      }
      int gi = 0;
      cJSON_ArrayForEach(g, opts) {
        gi++;
        if (!cJSON_IsString(g) || !*g->valuestring)
          continue;
        char key[20];
        nv_row_key(key, 'g', g->valuestring, "", "");
        int selected = !strcmp(key, genre);
        if (defs && *genre && !selected)
          continue;
        /* Replace the first required genre without dropping region, language or other required extras. */
        if (!catalog_extra_replace(extra, "genre", g->valuestring))
          continue;
        if (choices) {
          int i = 0;
          while (i < n && strcmp(choices[i].key, key))
            i++;
          if (i < n)
            continue;
          live_choice(&choices[n], key, g->valuestring, selected);
        } else {
          snprintf(title, sizeof title, "%s · %s", g->valuestring, only ? name : addon_name(ad));
          ref_def(&ref, &defs[n]);
          copy_str(defs[n].extra, sizeof defs[n].extra, extra);
          snprintf(defs[n].key, sizeof defs[n].key, "a%d_%d_g%d", ai, ci, gi);
          def_url(&defs[n]);
        }
        if (++n >= max)
          return n;
        if (defs && selected)
          break;
      }
    }
  }
  return n;
}
static int live_list(CatalogDef *defs, BoardChoice *choices, int max, int *addonCount) {
  const cJSON *prefs = store_node("liveRows"), *addons = sb_addons();
  const char *want = js_str(prefs, "addon", ""), *genre = js_str(prefs, "genre", "");
  const cJSON *ad, *last = NULL, *only = NULL;
  int count = 0, n = 1;
  cJSON_ArrayForEach(ad, addons) {
    if (!live_addon(ad))
      continue;
    if (!defs && !choices)
      return 1;
    count++;
    last = ad;
    char key[20];
    nv_row_key(key, 'a', js_str(ad, "transportUrl", js_str(js_obj(ad, "manifest"), "id", "")), "", "");
    if (!strcmp(key, want))
      only = ad;
    if (choices && n < max)
      live_choice(&choices[n++], key, addon_name(ad), only == ad);
  }
  if (!count || max <= 0)
    return 0;
  if (!only && *want)
    genre = ""; /* the removed addon's category must not filter its replacements */
  if (choices)
    live_choice(&choices[0], "", T("All addons"), !only);
  if (count == 1)
    only = last;
  if (choices) {
    *addonCount = n;
    if (max - n < 2)
      return n;
    int ng = live_rows(addons, only, genre, NULL, choices + n + 1, max - n - 1);
    if (!ng)
      return n;
    int all = 1;
    for (int i = 1; i <= ng; i++)
      if (choices[n + i].selected)
        all = 0;
    live_choice(&choices[n], "", T("All categories"), all);
    return n + ng + 1;
  }
  int rows = live_rows(addons, only, genre, defs, NULL, max);
  return !rows && *genre ? live_rows(addons, only, "", defs, NULL, max) : rows;
}
int sb_live_choices(BoardChoice *out, int max, int *addonCount) {
  *addonCount = 0;
  return live_list(NULL, out, max, addonCount);
}
int sb_live_defs(CatalogDef *out, int max) {
  return live_list(out, NULL, max, NULL);
}
int sb_live_available(void) {
  static unsigned seen;
  static int available;
  unsigned serial = store_serial();
  if (!seen || seen != serial) {
    available = sb_live_defs(NULL, 0);
    seen = serial;
  }
  return available;
}
/* ---- a collection's sources (the order of Nuvio's fetchAddonSourceItems, GPL-3.0) ---- */
static const cJSON *cat_find(const cJSON *ad, const char *id, const char *type, int comma) {
  const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *c;
  size_t l = comma && strchr(id, ',') ? (size_t)(strchr(id, ',') - id) : strlen(id);
  if (!cats)
    return NULL;
  cJSON_ArrayForEach(c, cats) {
    const char *ci = js_str(c, "id", ""), *ct = js_str(c, "type", "");
    if (!strcmp(ct, type) && strlen(ci) == l && !strncmp(ci, id, l))
      return c;
  }
  return NULL;
}
static void cat_def(CatalogDef *d, const cJSON *ad, const char *type, const char *id, const char *extra, int skip,
                    const char *title) {
  char base[ADDON_URL_MAX], path[ADDON_URL_MAX], te[96], ie[300], t[420], key[48];
  unsigned h = 5381;
  for (const char *s = id; *s; s++)
    h = h * 33 + (unsigned char)*s;
  for (const char *s = type; *s; s++)
    h = h * 33 + (unsigned char)*s;
  addon_base(ad, base, sizeof base);
  addon_urlenc(type, te, sizeof te);
  addon_urlenc(id, ie, sizeof ie);
  snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
  addon_join(path, sizeof path, base, t);
  snprintf(key, sizeof key, "c%08x", h);
  def_set(d, title, type, path, extra, skip, key);
}
const cJSON *sb_catalog_manifest(const CatalogDef *d) {
  const cJSON *ad, *cat;
  cJSON_ArrayForEach(ad, sb_addons()) {
    if (!sb_addon_on(ad))
      continue;
    char base[ADDON_URL_MAX], te[96];
    addon_base(ad, base, sizeof base);
    addon_urlenc(d->type, te, sizeof te);
    cJSON_ArrayForEach(cat, js_arr(js_obj(ad, "manifest"), "catalogs")) {
      const char *id = js_str(cat, "id", NULL);
      if (!id || strcmp(js_str(cat, "type", ""), d->type))
        continue;
      char path[ADDON_URL_MAX], ie[300], tail[420];
      addon_urlenc(id, ie, sizeof ie);
      snprintf(tail, sizeof tail, "/catalog/%s/%s", te, ie);
      addon_join(path, sizeof path, base, tail);
      if (!strcmp(d->path, path))
        return cat;
    }
  }
  return NULL;
}
/* a source to a catalog: its addon by id, then address; the catalog by id and type, then the id before its comma; else
   any addon listing it. An addon that lists no such catalog is still asked (with the source's own type): AIOMetadata
   answers for catalogs left out of its manifest, and pages them, so those page too until a page brings nothing new */
int sb_source_def(const char *addonId, const char *baseUrl, const char *type, const char *catalog, const char *genre,
                  const char *title, CatalogDef *d) {
  cJSON *a = sb_addons();
  const cJSON *x, *ad = NULL, *cat = NULL;
  if (!a)
    return 0;
  cJSON_ArrayForEach(x, a) {
    if (!sb_addon_on(x))
      continue;
    char k[300];
    sb_addon_key(x, k, sizeof k);
    if (!strcmp(k, addonId)) {
      ad = x;
      break;
    }
  }
  if (!ad && *baseUrl)
    cJSON_ArrayForEach(x, a) {
      if (!sb_addon_on(x))
        continue;
      char b[ADDON_URL_MAX];
      addon_base(x, b, sizeof b);
      if (!strcmp(b, baseUrl)) {
        ad = x;
        break;
      }
    }
  if (ad) {
    cat = cat_find(ad, catalog, type, 0);
    if (!cat)
      cat = cat_find(ad, catalog, type, 1);
  }
  if (!cat)
    cJSON_ArrayForEach(x, a) {
      if (!sb_addon_on(x))
        continue;
      const cJSON *c = cat_find(x, catalog, type, 0);
      if (c) {
        ad = x;
        cat = c;
        break;
      }
    }
  if (!ad)
    return 0;
  char ex[200] = "", t2[96];
  if (*genre)
    addon_extra_add(ex, sizeof ex, "genre", genre);
  if (cat) {
    const char *nm = js_str(cat, "name", "");
    snprintf(t2, sizeof t2, "%s · %s", *nm ? nm : title, type_label(js_str(cat, "type", type)));
    title = t2;
  }
  cat_def(d, ad, cat ? js_str(cat, "type", type) : type, cat ? js_str(cat, "id", catalog) : catalog, ex,
          cat ? addon_cat_extra(cat, "skip", NULL, NULL, NULL) : 1, title);
  return 1;
}
static void name_norm(const char *s, char *out, size_t cap) {
  size_t n = 0;
  for (; *s && n + 1 < cap; s++) {
    unsigned char c = (unsigned char)*s;
    if (c >= 'A' && c <= 'Z')
      c = (unsigned char)(c + 32);
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))
      out[n++] = (char)c;
  }
  out[n] = 0;
}
static int has_word(const char *s, const char *w) {
  size_t l = strlen(w);
  for (const char *p = s; *p;) {
    char t[64];
    size_t n = 0;
    while (*p && !isalnum((unsigned char)*p))
      p++;
    while (*p && isalnum((unsigned char)*p)) {
      if (n + 1 < sizeof t)
        t[n++] = (char)tolower((unsigned char)*p);
      p++;
    }
    t[n] = 0;
    if (n == l && !strcmp(t, w))
      return 1;
  }
  return 0;
}
/* the installed catalogs that carry a tile's name, from any addon: "HBO Max" finds HBO and HBO Latest. Whole words of
   the catalog's id or name, so War does not find Award; only catalogs a board can ask for with nothing chosen */
int sb_name_defs(const char *title, CatalogDef *out, int max) {
  static const char *const AL[][2] = { { "hbomax", "hbo" },         { "max", "hbo" },
                                       { "appletv", "apple" },      { "primevideo", "amazon" },
                                       { "amazonprime", "amazon" }, { "prime", "amazon" },
                                       { "disneyplus", "disney" },  { "paramountplus", "paramount" } };
  char t[96], t2[96] = "";
  name_norm(title, t, sizeof t);
  if (strlen(t) < 3)
    return 0;
  for (size_t i = 0; i < sizeof AL / sizeof *AL; i++)
    if (!strcmp(t, AL[i][0]))
      snprintf(t2, sizeof t2, "%s", AL[i][1]);
  int n = 0;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return 0;
  cJSON_ArrayForEach(ad, a) {
    if (!sb_addon_on(ad))
      continue;
    const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat;
    if (!cats)
      continue;
    cJSON_ArrayForEach(cat, cats) {
      if (n >= max)
        return n;
      const char *ct = js_str(cat, "type", ""), *ci = js_str(cat, "id", ""), *nm = js_str(cat, "name", "");
      char ex[200], nn[96];
      if (!*ct || !*ci || addon_cat_default_extra(cat, ex, sizeof ex))
        continue;
      name_norm(nm, nn, sizeof nn);
      if (!strcmp(nn, t) || has_word(ci, t) || has_word(nm, t) || (*t2 && (has_word(ci, t2) || has_word(nm, t2)))) {
        char ti[96];
        snprintf(ti, sizeof ti, "%s%s%s", nm, *nm ? " · " : "", type_label(ct));
        cat_def(&out[n++], ad, ct, ci, ex, addon_cat_extra(cat, "skip", NULL, NULL, NULL), ti);
      }
    }
  }
  return n;
}
void sb_meta_line(const cJSON *m, char *out, size_t cap) {
  const char *rel = js_str(m, "releaseInfo", NULL);
  char yr[32] = "";
  if (rel)
    copy_str(yr, sizeof yr, rel);
  else {
    double y = js_num(m, "year", 0);
    if (y)
      snprintf(yr, sizeof yr, "%d", (int)y);
    else
      copy_str(yr, sizeof yr, js_str(m, "year", ""));
  }
  const char *rt = js_str(m, "runtime", "");
  const cJSON *ir = cJSON_GetObjectItemCaseSensitive(m, "imdbRating");
  char irs[16] = "";
  if (cJSON_IsNumber(ir))
    snprintf(irs, sizeof irs, "%.1f", ir->valuedouble);
  else if (cJSON_IsString(ir) && ir->valuestring[0])
    copy_str(irs, sizeof irs, ir->valuestring);
  snprintf(out, cap, "%s%s%s%s%s%s", yr, (*yr && (*rt || *irs)) ? "   " : "", rt, (*rt && *irs) ? "   " : "",
           *irs ? "IMDb " : "", irs);
}
static int meta_is_anime(const cJSON *m) {
  if (js_bool(m, "anime", 0))
    return 1;
  if (!strstr(js_str(m, "country", ""), "Japan"))
    return 0;
  const cJSON *g;
  cJSON_ArrayForEach(g, js_arr(m, "genres"))
    if (cJSON_IsString(g) && !strcmp(g->valuestring, "Animation"))
      return 1;
  return 0;
}
void sb_fill_item(Item *it, const cJSON *m, const char *type) {
  memset(it, 0, sizeof *it);
  copy_str(it->id, sizeof it->id, js_str(m, "id", js_str(m, "_id", "")));
  copy_str(it->type, sizeof it->type, js_str(m, "type", type ? type : ""));
  it->anime = lib_id_is_anime(it->type, it->id) || meta_is_anime(m);
  copy_str(it->name, sizeof it->name, js_str(m, "name", ""));
  copy_str(it->poster, sizeof it->poster, js_str(m, "poster", ""));
  copy_str(it->background, sizeof it->background, js_str(m, "background", ""));
  copy_str(it->logo, sizeof it->logo, js_str(m, "logo", ""));
  copy_str(it->description, sizeof it->description, js_str(m, "description", ""));
  catalog_metrics_read(&it->catalog, m);
  const char *ml = js_str(m, "metaLine", NULL);
  if (ml)
    copy_str(it->metaLine, sizeof it->metaLine, ml);
  else
    sb_meta_line(m, it->metaLine, sizeof it->metaLine); /* the cached slim list keeps it ready-made */
}
void itemlist_free(ItemList *l) {
  if (l) {
    free(l->items);
    free(l);
  }
}
void itemlist_clear(ItemList *l) {
  if (l) {
    free(l->items);
    l->items = NULL;
    l->n = 0;
  }
} /* a list that lives in its owner */
static ItemList *list_from_metas(const cJSON *metas, const char *type, int max, int noAnime) {
  ItemList *l = calloc(1, sizeof *l);
  if (!l)
    return NULL;
  int n = cJSON_GetArraySize(metas);
  l->total = n;
  if (n > max)
    n = max;
  l->items = calloc(n ? n : 1, sizeof(Item));
  if (!l->items) {
    free(l);
    return NULL;
  }
  const cJSON *m;
  cJSON_ArrayForEach(m, metas) {
    if (l->n >= n)
      break;
    if (!strcmp(type, "tv") && strlen(js_str(m, "id", js_str(m, "_id", ""))) >= sizeof l->items->id)
      continue; /* Never tune a truncated channel ID. */
    sb_fill_item(&l->items[l->n], m, type);
    if (l->items[l->n].id[0] && (!noAnime || !l->items[l->n].anime))
      l->n++;
  }
  return l;
}
typedef struct {
  char url[ADDON_URL_MAX + 256], type[16], key[ADDON_URL_MAX + 270];
  int n, nocache, noAnime;
  int partial; /* the saved copy holds fewer titles than this page shows (kept by a shorter row) and there are more */
  void (*cb)(ItemList *, int, void *);
  void *ud;
  char *cachedJson;
} CatReq;
static void exclude_anime(ItemList *l) {
  int n = 0;
  for (int i = 0; i < l->n; i++)
    if (!l->items[i].anime)
      l->items[n++] = l->items[i];
  l->n = n;
}
static void cat_answer(const CatReq *r, ItemList *l, int cached) {
  if (l && r->noAnime)
    exclude_anime(l);
  r->cb(l, cached, r->ud);
}
static void on_catalog(int st, const unsigned char *b, size_t len, void *ud) {
  CatReq *r = ud;
  Uint32 tq0 = SDL_GetTicks();
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *metas = js_arr(j, "metas");
  if (!metas && !strcmp(r->type, "tv"))
    metas = js_arr(j, "metasDetailed");
  if (metas && cJSON_GetArraySize(metas) && r->nocache)
    r->cb(list_from_metas(metas, r->type, r->n, 0), 0, r->ud); /* a search: no disk copy */
  else if (metas && cJSON_GetArraySize(metas)) {
    ItemList *l = list_from_metas(metas, r->type, r->n, 0);
    if (!l)
      goto done;
    Uint32 tq1 = SDL_GetTicks();
    /* the slim list is what is cached; a copy under 12 h old stays on screen (the fresh order shows next launch) */
    cJSON *slim = cJSON_CreateArray();
    for (int i = 0; i < l->n; i++) {
      Item *it = &l->items[i];
      cJSON *o = cJSON_CreateObject();
      cJSON_AddStringToObject(o, "id", it->id);
      cJSON_AddStringToObject(o, "type", it->type);
      cJSON_AddStringToObject(o, "name", it->name);
      cJSON_AddStringToObject(o, "poster", it->poster);
      cJSON_AddStringToObject(o, "background", it->background);
      cJSON_AddStringToObject(o, "logo", it->logo);
      cJSON_AddStringToObject(o, "description", it->description);
      cJSON_AddStringToObject(o, "metaLine", it->metaLine);
      catalog_metrics_write(o, &it->catalog);
      if (it->anime)
        cJSON_AddBoolToObject(o, "anime", 1);
      cJSON_AddItemToArray(slim, o);
    }
    cJSON *entry = cJSON_CreateObject();
    if (!cJSON_AddItemToObject(entry, "metas", slim)) {
      cJSON_Delete(slim);
      cJSON_Delete(entry);
      cat_answer(r, l, 0);
      goto done;
    }
    cJSON_AddNumberToObject(entry, "total", l->total);
    char *txt = cJSON_PrintUnformatted(entry);
    cJSON_Delete(entry);
    if (!txt) {
      cat_answer(r, l, 0);
      goto done;
    }
    int same = r->cachedJson && !strcmp(r->cachedJson, txt);
    char cp[1200];
    int fresh = r->cachedJson && !r->partial && cache_file(r->key, 43200, cp, sizeof cp);
    /* A channel lineup can change within hours. Save it for the next visit
       without moving the channel currently under the viewer's pointer. */
    if (!fresh || (!same && !strcmp(r->type, "tv")))
      cache_write(r->key, (unsigned char *)txt, strlen(txt));
    {
      AddonCache h;
      addon_cache_hints(j, &h);
      char hk[ADDON_URL_MAX + 270], v[24];
      snprintf(hk, sizeof hk, "cah:%s", r->url);
      int k = snprintf(v, sizeof v, "%ld", h.maxAge > 0 ? h.maxAge : 0);
      cache_write(hk, (unsigned char *)v, (size_t)k);
    } /* how long the addon says it holds */
    Uint32 tq2 = SDL_GetTicks();
    if (!same && !fresh)
      cat_answer(r, l, 0);
    else
      itemlist_free(l);
    static int slowLog = -1;
    if (slowLog < 0)
      slowLog = getenv("SB_SLOWLOG") != NULL;
    if (slowLog)
      fprintf(stderr, "[cat] %d metas, %d kept: list %u ms, slim %u ms, page %u ms (%s)\n", cJSON_GetArraySize(metas),
              r->n, tq1 - tq0, tq2 - tq1, SDL_GetTicks() - tq2,
              same    ? "same"
              : fresh ? "fresh copy shown"
                      : "new");
    free(txt);
  } else if (!r->cachedJson) {
    ItemList *l = calloc(1, sizeof *l);
    if (!l) {
      if (r->nocache)
        r->cb(NULL, 0, r->ud);
      goto done;
    }
    l->items = calloc(1, sizeof(Item));
    l->total = metas ? 0 : -1;
    r->cb(l, 0, r->ud);
  } /* no answer at all: -1 */
done:
  net_json_free(j);
  free(r->cachedJson);
  free(r);
}
static void catalog_url(const char *url, const char *type, int n, int noAnime, void (*cb)(ItemList *, int, void *),
                        void *ud) {
  CatReq *r = calloc(1, sizeof *r);
  copy_str(r->url, sizeof r->url, url);
  copy_str(r->type, sizeof r->type, type);
  /* Older slim lists lack anime metadata. Keep Home's cache and build a separate typed copy as needed. */
  snprintf(r->key, sizeof r->key, "%s:%s", noAnime ? "cat2" : "cat", url);
  r->n = n;
  r->noAnime = noAnime;
  r->cb = cb;
  r->ud = ud;
  size_t cl;
  unsigned char *t = cache_read(r->key, 0, &cl);
  if (t) {
    cJSON *c = cJSON_Parse((const char *)t);
    const cJSON *metas = cJSON_IsArray(c) ? c : js_arr(c, "metas"); /* also read older plain arrays */
    ItemList *l = cJSON_GetArraySize(metas) ? list_from_metas(metas, type, n, 0) : NULL;
    if (l) {
      double total = js_num(c, "total", l->total);
      if (total > l->total && total <= INT_MAX)
        l->total = (int)total;
      r->partial = l->n < n && l->n < l->total;
      r->cachedJson = (char *)t;
      cat_answer(r, l, 1);
    } else
      free(t);
    cJSON_Delete(c);
  }
  /* the addon's own cacheMaxAge: a copy younger than that is the answer (no request). So is one the addon answered for
     in the last ten minutes (its hint is saved with every answer) while it is under 12 h old, as on_catalog would throw
     the new list away: Home, Shows, Movies and the Catalogue share rows and each asks as the app starts, and a page
     asks again whenever it is made anew */
  if (r->cachedJson && !r->partial) {
    char hk[ADDON_URL_MAX + 270], cp[1200];
    snprintf(hk, sizeof hk, "cah:%s", url);
    size_t hl;
    unsigned char *h = cache_read(hk, 0, &hl);
    long age = h ? atol((const char *)h) : 0;
    free(h);
    if ((age > 0 && cache_file(r->key, age, cp, sizeof cp)) ||
        (cache_file(hk, 600, cp, sizeof cp) && cache_file(r->key, 43200, cp, sizeof cp))) {
      free(r->cachedJson);
      free(r);
      return;
    }
  }
  if (!net_addon_get(url, 0, 0, 0, on_catalog, r))
    on_catalog(0, NULL, 0, r);
}
void sb_catalog_url(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(url, type, n, 0, cb, ud);
}
void sb_catalog_url_no_anime(const char *url, const char *type, int n, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(url, type, n, 1, cb, ud);
}
/* a search's catalog: no disk copy read or written (one-off queries; Search keeps its own in memory), asked on the
   quick lane or (bg) the previews' lane, which sits idle while Search is up; 10 s at most. The request's id, for
   net_cancel */
unsigned sb_search_catalog(const char *url, const char *type, int n, int bg, void (*cb)(ItemList *, int, void *),
                           void *ud) {
  CatReq *r = calloc(1, sizeof *r);
  if (!r) {
    cb(NULL, 0, ud);
    return 0;
  }
  copy_str(r->url, sizeof r->url, url);
  copy_str(r->type, sizeof r->type, type);
  r->n = n;
  r->nocache = 1;
  r->cb = cb;
  r->ud = ud;
  unsigned id = net_addon_get(url, 10000, bg, 0, on_catalog, r);
  if (!id)
    on_catalog(0, NULL, 0, r);
  return id;
}
void sb_catalog(const CatalogDef *d, void (*cb)(ItemList *, int, void *), void *ud) {
  catalog_url(d->url, d->type, 16, d->noAnime, cb, ud);
}
/* A grid may keep more than a Home rail from the same raw page. */
typedef struct {
  char type[16];
  int noAnime, max;
  void (*cb)(ItemList *, int, void *);
  void *ud;
} PageReq;
static void on_page(int st, const unsigned char *b, size_t len, void *ud) {
  PageReq *r = ud;
  cJSON *j = st == 200 && len && b ? net_json(b) : NULL;
  const cJSON *metas = js_arr(j, "metas");
  if (!metas && !strcmp(r->type, "tv"))
    metas = js_arr(j, "metasDetailed");
  const cJSON *hm = cJSON_GetObjectItemCaseSensitive(j, "hasMore");
  int more = cJSON_IsBool(hm) ? cJSON_IsTrue(hm) : -1;
  int grid = r->max == CATALOG_GRID_LIMIT;
  ItemList *l = metas || st == 404 || (st == 200 && !grid)
                    ? list_from_metas(metas, r->type, r->max, grid && r->noAnime) : NULL;
  if (l && !grid && r->noAnime)
    exclude_anime(l);
  if (grid)
    fprintf(stderr, "[catalog] kind=%s http=%d bytes=%zu rows=%d usable=%d moreHint=%d\n",
            !strcmp(r->type, "tv") ? "live" : !strcmp(r->type, "movie") ? "movie" :
            !strcmp(r->type, "series") ? "series" : "other", st, len, cJSON_GetArraySize(metas), l ? l->n : -1, more);
  r->cb(l, more, r->ud);
  net_json_free(j);
  free(r);
}
static unsigned ask_page(const CatalogDef *d, int skip, int grid, void (*cb)(ItemList *, int, void *), void *ud) {
  char url[ADDON_URL_MAX + 300], extra[260], tail[280];
  copy_str(extra, sizeof extra, d->extra);
  if (d->skip || !grid) {
    char sk[16];
    snprintf(sk, sizeof sk, "%d", skip);
    addon_extra_add(extra, sizeof extra, "skip", sk);
  }
  snprintf(tail, sizeof tail, "%s%s.json", extra[0] ? "/" : "", extra);
  addon_join(url, sizeof url, d->path, tail);
  PageReq *r = calloc(1, sizeof *r);
  if (!r) {
    cb(NULL, -1, ud);
    return 0;
  }
  copy_str(r->type, sizeof r->type, d->type);
  r->noAnime = d->noAnime;
  r->max = grid ? CATALOG_GRID_LIMIT : 200;
  r->cb = cb;
  r->ud = ud;
  unsigned req = net_addon_get(url, 0, 0, grid ? 4u * 1024 * 1024 : 0, on_page, r);
  if (!req)
    on_page(0, NULL, 0, r);
  return req;
}
void sb_catalog_page(const CatalogDef *d, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  ask_page(d, skip, 0, cb, ud);
}
unsigned sb_catalog_grid_page(const CatalogDef *d, int skip, void (*cb)(ItemList *, int, void *), void *ud) {
  return ask_page(d, skip, 1, cb, ud);
}
/* Every catalog that takes a search (and needs nothing else): each addon's first, then each one's second and so on.
   A cap then never leaves a whole addon out. */
int sb_search_defs(const char *q, CatalogDef *out, int max) {
  int n = 0, found = 1;
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a)
    return 0;
  static const char *const SN[1] = { "search" };
  for (int turn = 0; found && n < max; turn++) {
    found = 0;
    cJSON_ArrayForEach(ad, a) {
      if (n >= max)
        break;
      if (!sb_addon_on(ad))
        continue;
      const cJSON *cats = js_arr(js_obj(ad, "manifest"), "catalogs"), *cat = cats ? cats->child : NULL;
      for (int k = 0; cat; cat = cat->next)
        if (js_str(cat, "type", NULL) && js_str(cat, "id", NULL) && addon_cat_accepts(cat, SN, 1) && k++ == turn)
          break;
      if (!cat)
        continue;
      found = 1;
      const char *ctype = js_str(cat, "type", ""), *cid = js_str(cat, "id", "");
      char base[ADDON_URL_MAX], path[ADDON_URL_MAX], te[96], ie[300], t[420], ex[300] = "";
      addon_base(ad, base, sizeof base);
      addon_urlenc(ctype, te, sizeof te);
      addon_urlenc(cid, ie, sizeof ie);
      snprintf(t, sizeof t, "/catalog/%s/%s", te, ie);
      addon_join(path, sizeof path, base, t);
      addon_extra_add(ex, sizeof ex, "search", q);
      def_set(&out[n], js_str(cat, "name", ""), ctype, path, ex, 0, "");
      int twice = 0;
      for (int i = 0; i < n && !twice; i++)
        twice = !strcmp(out[i].url, out[n].url); /* the same addon installed twice */
      n += !twice;
    }
  }
  return n;
}

/* ---- pictures ------------------------------------------------------------------------------ */
const char *sb_poster_of(const Item *it, char *buf, size_t cap) {
  if (it->poster[0]) {
    copy_str(buf, cap, it->poster);
#if SB_IMG_HIQ /* a desktop: the big size, 780 px of metahub's, TMDB's 500 */
    if (find_in(buf, "images.metahub.space/poster/")) {
      replace_in(buf, cap, "/poster/small/", "/poster/large/");
      replace_in(buf, cap, "/poster/medium/", "/poster/large/");
    } else if (find_in(buf, "image.tmdb.org/t/p/")) {
      const char *k[] = { "/t/p/w92/", "/t/p/w154/", "/t/p/w185/", "/t/p/w342/", "/t/p/w780/", "/t/p/original/" };
      for (int i = 0; i < 6; i++)
        replace_in(buf, cap, k[i], "/t/p/w500/");
    }
#else
    if (find_in(buf, "images.metahub.space/poster/")) {
      replace_in(buf, cap, "/poster/small/", "/poster/medium/");
      replace_in(buf, cap, "/poster/large/", "/poster/medium/"); /* small is WebP; medium is JPEG */
    } else if (find_in(buf, "image.tmdb.org/t/p/")) {
      const char *k[] = { "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/", "/t/p/original/" };
      for (int i = 0; i < 4; i++)
        replace_in(buf, cap, k[i], "/t/p/w342/");
    }
#endif
    return buf;
  }
  if (sb_is_imdb(it->id)) {
    snprintf(buf, cap, "https://images.metahub.space/poster/medium/%s/img", it->id);
    return buf;
  }
  buf[0] = 0;
  return buf;
}
static const char *bg_of(const Item *it, char *buf, size_t cap) {
  if (it->background[0])
    copy_str(buf, cap, it->background);
  else if (sb_is_imdb(it->id))
    snprintf(buf, cap, "https://images.metahub.space/background/medium/%s/img", it->id);
  else
    copy_str(buf, cap, it->poster);
  return buf;
}
const char *sb_bg_small(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
/* a desktop: the cards (Continue Watching, rows of stills) are 350 px wide and more on a fine screen: the 1280 px
   picture of live.metahub (a tenth of a megabyte) and TMDB's 780 */
#if SB_IMG_HIQ
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/small/", "/background/large/", "/background/medium/" };
    for (int i = 0; i < 3; i++)
      replace_in(buf, cap, k[i], "/background/medium/");
    replace_in(buf, cap, "//images.metahub.space/background/medium/", "//live.metahub.space/background/medium/");
  } else if (find_in(buf, "image.tmdb.org/t/p/")) {
    const char *k[] = { "/t/p/w300/", "/t/p/w500/", "/t/p/w1280/", "/t/p/original/" };
    for (int i = 0; i < 4; i++)
      replace_in(buf, cap, k[i], "/t/p/w780/");
  }
#else
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/medium/", "/background/large/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/small/");
  } else if (find_in(buf, "image.tmdb.org/t/p/")) {
    const char *k[] = { "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/", "/t/p/original/" };
    for (int i = 0; i < 4; i++)
      replace_in(buf, cap, k[i], "/t/p/w300/");
  }
#endif
  return buf;
}
const char *sb_bg_mid(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/small/", "/background/large/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/medium/");
    replace_in(buf, cap, "//images.metahub.space/background/medium/", "//live.metahub.space/background/medium/");
    /* (images.metahub's "medium" is 1920x1080 at about 1 MB; live.metahub's is 1280x720 at about 120 KB, the size of
       TMDB's w1280. Every card's sharp picture was a 1 MB download and a full-HD decode on the TV) */
  } else if (find_in(buf, "image.tmdb.org/t/p/"))
    replace_in(buf, cap, "/t/p/original/", "/t/p/w1280/");
  return buf;
}
/* a card open wide (800 px): TMDB's 780 px picture, a third of the pixels of 1280 to fetch and decode */
const char *sb_bg_card(const Item *it, char *buf, size_t cap) {
  sb_bg_mid(it, buf, cap);
  if (find_in(buf, "image.tmdb.org/t/p/"))
    replace_in(buf, cap, "/t/p/w1280/", "/t/p/w780/");
  return buf;
}
const char *sb_bg_large(const Item *it, char *buf, size_t cap) {
  bg_of(it, buf, cap);
  if (find_in(buf, "images.metahub.space/background/")) {
    const char *k[] = { "/background/small/", "/background/medium/" };
    for (int i = 0; i < 2; i++)
      replace_in(buf, cap, k[i], "/background/large/");
  } else if (find_in(buf, "image.tmdb.org/t/p/")) {
    const char *k[] = { "/t/p/w300/", "/t/p/w500/", "/t/p/w780/", "/t/p/w1280/" };
    for (int i = 0; i < 4; i++)
      replace_in(buf, cap, k[i], "/t/p/original/");
  }
  return buf;
}
const char *sb_logo_of(const Item *it, char *buf, size_t cap) {
  if (it->logo[0]) {
    copy_str(buf, cap, it->logo);
    if (find_in(buf, "image.tmdb.org/t/p/"))
      replace_in(buf, cap, "/t/p/original/", "/t/p/w500/"); /* (an addon's TMDB logo at "original" can be a 4000 px
                                                                PNG of 8-12 MB; a logo is drawn at most 520 px wide) */
  } else if (sb_is_imdb(it->id))
    snprintf(buf, cap, "https://images.metahub.space/logo/medium/%s/img", it->id);
  else
    buf[0] = 0;
  return buf;
}
/* "2h 10min", "130 min", "1 h 5 m" (a year or a year span is not a count of minutes) */
static int unit_at(const char *q, char u, const char *longs[]) {
  if (*q != u)
    return 0;
  q++;
  for (int i = 0; longs[i]; i++) {
    size_t n = strlen(longs[i]);
    if (!strncmp(q, longs[i], n)) {
      q += n;
      break;
    }
  }
  return !(*q >= 'a' && *q <= 'z');
}
int sb_runtime_min(const char *s) {
  if (!s)
    return 0;
  char buf[128];
  copy_str(buf, sizeof buf, s);
  for (char *q = buf; *q; q++)
    if (*q >= 'A' && *q <= 'Z')
      *q += 32;
  /* blank out "2019 - 2021" / "2019-" */
  for (char *q = buf; *q; q++) {
    int i = 0;
    while (q[i] >= '0' && q[i] <= '9')
      i++;
    if (i == 4 && (q == buf || !(q[-1] >= '0' && q[-1] <= '9'))) {
      char *e = q + 4;
      while (*e == ' ')
        e++;
      if (*e == '-' || !strncmp(e, "\xe2\x80\x93", 3)) {
        e += *e == '-' ? 1 : 3;
        while (*e == ' ')
          e++;
        int j = 0;
        while (e[j] >= '0' && e[j] <= '9')
          j++;
        if (j == 4)
          e += 4;
        memset(q, ' ', e - q);
        q = e - 1;
      }
    }
  }
  static const char *HL[] = { "ours", "our", "rs", "r", NULL }, *ML[] = { "inutes", "inute", "ins", "in", NULL };
  int h = -1, m = -1;
  for (const char *q = buf; *q; q++) {
    if (!(*q >= '0' && *q <= '9') || (q > buf && q[-1] >= '0' && q[-1] <= '9'))
      continue;
    int v = 0;
    const char *e = q;
    for (; *e >= '0' && *e <= '9'; e++)
      if (v < 100000)
        v = v * 10 + (*e - '0'); /* (bounded: an addon's "40000000 h" must not overflow the minutes) */
    while (*e == ' ')
      e++;
    if (h < 0 && unit_at(e, 'h', HL))
      h = v;
    else if (m < 0 && unit_at(e, 'm', ML))
      m = v;
  }
  if (h < 0 && m < 0)
    return 0;
  return (h > 0 ? h * 60 : 0) + (m > 0 ? m : 0);
}
void sb_fmt_runtime(int mn, char *out, size_t cap) {
  if (mn <= 0) {
    out[0] = 0;
    return;
  }
  char h[16], m[8];
  snprintf(h, sizeof h, "%d", mn / 60);
  snprintf(m, sizeof m, "%d", mn % 60);
  if (mn / 60)
    copy_str(out, cap, mn % 60 ? T2("{h}h {m}min", "h", h, "m", m) : T1("{h}h", "h", h));
  else
    copy_str(out, cap, T1("{m}min", "m", m));
}

/* ---- metadata cache ------------------------------------------------------------------------ */
typedef struct {
  char key[96];
  cJSON *meta;
  unsigned use, rev, scope;
  double at; /* app_now() when the list came, less its age on disk when it came from there */
} MetaEnt;
static MetaEnt metaMem[40];
static unsigned metaUse, metaVer = 1; /* metaVer: bumps whenever an entry comes or goes */
static int meta_slot(const char *type, const char *id) {
  char k[96];
  snprintf(k, sizeof k, "%s_%s", type, id);
  for (int i = 0; i < 40; i++)
    if (metaMem[i].meta && !strcmp(metaMem[i].key, k) &&
        (!metaMem[i].scope || metaMem[i].scope == store_stream_scope())) {
      metaMem[i].use = ++metaUse;
      return i;
    }
  return -1;
}
cJSON *sb_meta_cached(const char *type, const char *id) {
  int i = meta_slot(type, id);
  return i >= 0 ? metaMem[i].meta : NULL;
}
static unsigned meta_rev(const char *type, const char *id) {
  int i = meta_slot(type, id);
  return i >= 0 ? metaMem[i].rev : 0;
}
#define META_REFRESH_S (6 * 3600) /* a list in memory older than this is asked for again by Up next */
static double meta_age(const char *type, const char *id) {
  int i = meta_slot(type, id);
  return i >= 0 ? app_now() - metaMem[i].at : 0;
}
static void meta_language(const char *id, cJSON *m) {
  if (!audiolang_uses_alias(id))
    return;
  const char *imdb = js_str(m, "imdb_id", "");
  audiolang_alias(id, imdb);
  audiolang_alias(js_str(m, "id", ""), imdb);
}

static void meta_put(const char *k, const char *id, cJSON *m, double age, unsigned scope) {
  metaVer++;
  meta_language(id, m);
  int slot = 0, same = -1;
  unsigned old = 0xffffffffu;
  for (int i = 0; i < 40; i++) {
    if (metaMem[i].meta && !strcmp(metaMem[i].key, k)) {
      same = i;
      break;
    }
  }
  for (int i = 0; same < 0 && i < 40; i++) {
    if (!metaMem[i].meta) {
      slot = i;
      break;
    }
    if (metaMem[i].use < old) {
      old = metaMem[i].use;
      slot = i;
    }
  }
  if (same >= 0)
    slot = same;
  if (metaMem[slot].meta)
    cJSON_Delete(metaMem[slot].meta);
  copy_str(metaMem[slot].key, sizeof metaMem[slot].key, k);
  metaMem[slot].meta = m;
  metaMem[slot].use = ++metaUse;
  metaMem[slot].rev = metaVer;
  metaMem[slot].scope = scope;
  metaMem[slot].at = app_now() - age;
}
#define META_BASES 8
#define META_PREFETCH_MAX (16u * 1024 * 1024 - 1)
typedef struct {
  char type[16], id[64], key[96], cacheKey[256];
  void (*cb)(cJSON *, void *);
  void *ud;
  int fresh, prefetch;
  unsigned scope;
  char bases[META_BASES][ADDON_URL_MAX];
  int nb, bi;
} MetaReq;
static void meta_try(MetaReq *r);
static void meta_done(MetaReq *r, cJSON *m) {
  if (r->prefetch || !r->fresh)
    r->cb(m, r->ud);
  free(r);
}
static void on_meta(int st, const unsigned char *b, size_t n, void *ud) {
  MetaReq *r = ud;
  if (r->scope && r->scope != store_stream_scope()) {
    meta_done(r, NULL);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  cJSON *m = j ? cJSON_DetachItemFromObjectCaseSensitive(j, "meta") : NULL;
  net_json_free(j);
  if (!cJSON_IsObject(m)) {
    cJSON_Delete(m);
    meta_try(r);
    return;
  }
  cache_write(r->cacheKey, b, n); /* the answer as it came ({"meta":...}): printing a series' tree again took a frame */
  meta_put(r->key, r->id, m, 0, r->scope);
  meta_done(r, m);
}
static void meta_try(MetaReq *r) {
  if (r->scope && r->scope != store_stream_scope()) {
    meta_done(r, NULL);
    return;
  }
  if (r->bi >= r->nb) {
    meta_done(r, r->prefetch ? sb_meta_cached(r->type, r->id) : NULL);
    return;
  }
  char url[ADDON_URL_MAX + 512];
  addon_url(url, sizeof url, r->bases[r->bi++], "meta", r->type, r->id, NULL);
  if (!net_addon_get(url, r->prefetch ? 10000 : 0, r->prefetch, r->prefetch ? META_PREFETCH_MAX : 0, on_meta, r))
    meta_done(r, NULL);
}
static void meta_go(MetaReq *r) {
  if (!r->nb) {
    meta_done(r, r->prefetch ? sb_meta_cached(r->type, r->id) : NULL);
    return;
  }
  meta_try(r);
}
static void on_meta_disk(int st, const unsigned char *b, size_t n, void *ud) {
  MetaReq *r = ud;
  if (r->scope && r->scope != store_stream_scope()) {
    meta_done(r, NULL);
    return;
  }
  (void)n;
  cJSON *c = st == 200 ? net_json(b) : NULL;
  AddonCache h;
  addon_cache_hints(c, &h);
  if (cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(c, "meta"))) {
    cJSON *m = cJSON_DetachItemFromObjectCaseSensitive(c, "meta");
    cJSON_Delete(c);
    c = m;
  } /* written as the answer came */
  if (h.maxAge > 0 && cJSON_IsObject(c)) {
    char cp[1200];
    if (r->prefetch ? cache_known(r->cacheKey, h.maxAge) : cache_file(r->cacheKey, h.maxAge, cp, sizeof cp))
      r->nb = 0;
  } /* younger than the addon's cacheMaxAge: no request */
  cJSON *m = sb_meta_cached(r->type, r->id); /* asked again meanwhile and answered from the addons */
  if (m) {
    cJSON_Delete(c);
    r->fresh = 1;
    if (!r->prefetch)
      r->cb(m, r->ud);
  } else if (cJSON_IsObject(c)) {
    meta_put(r->key, r->id, c, cache_known(r->cacheKey, META_REFRESH_S) ? 0 : META_REFRESH_S, r->scope);
    r->fresh = 1;
    if (!r->prefetch)
      r->cb(c, r->ud);
  } else
    cJSON_Delete(c);
  meta_go(r);
}
/* the addons that describe this id, in addon order (as the official core picks them), each asked in turn until one
   answers; Cinemeta last for an IMDb id when it is not among them */
static void meta_ask(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud, int prefetch) {
  cJSON *m = sb_meta_cached(type, id);
  if (m && (!prefetch || meta_age(type, id) < META_REFRESH_S)) {
    meta_language(id, m);
    cb(m, ud);
    return;
  }
  MetaReq *r = calloc(1, sizeof *r);
  if (!r) {
    cb(NULL, ud);
    return;
  }
  copy_str(r->type, sizeof r->type, type);
  copy_str(r->id, sizeof r->id, id);
  snprintf(r->key, sizeof r->key, "%s_%s", type, id);
  /* Custom addon IDs can name different titles in different profiles. */
  if (audiolang_uses_alias(id)) {
    char profile[128];
    if (acct_is_nuvio())
      nv_scope(nv_profile_current(), profile, sizeof profile);
    else
      sp_scope(sp_current(), profile, sizeof profile);
    r->scope = store_stream_scope();
    snprintf(r->cacheKey, sizeof r->cacheKey, "addon-meta:%s:%s", profile, r->key);
  } else
    snprintf(r->cacheKey, sizeof r->cacheKey, "meta:%s", r->key);
  r->cb = cb;
  r->ud = ud;
  r->prefetch = prefetch;
  cJSON *a = sb_addons();
  const cJSON *ad;
  int cine = 0;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (r->nb >= META_BASES || !addon_serves(ad, "meta", type, id))
        continue;
      addon_base(ad, r->bases[r->nb], sizeof r->bases[r->nb]);
      if (!strcmp(r->bases[r->nb], CINEMETA))
        cine = 1;
      r->nb++;
    }
  if (sb_is_imdb(id) && !cine && r->nb < META_BASES && (!strcmp(type, "movie") || !strcmp(type, "series")))
    copy_str(r->bases[r->nb++], sizeof r->bases[0], CINEMETA);
  /* a disk copy under 12 h old shows first (read and parsed on the file thread: a series' copy is a tree of hundreds of
     episodes), then the addons are asked anyway so the next visit is current */
  char cp[1200];
  if (!m && (!prefetch || cache_known(r->cacheKey, 43200)) && cache_file(r->cacheKey, 43200, cp, sizeof cp) &&
      net_file(cp, on_meta_disk, r))
    return;
  meta_go(r);
}
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  meta_ask(type, id, cb, ud, 0);
}
static void warm_done(cJSON *m, void *ud) {
  (void)m;
  (void)ud;
}
void sb_meta_warm(const char *type, const char *id) {
  meta_ask(type, id, warm_done, NULL, 1); /* (the disk copy when there is one, else the addons) */
}

/* ---- library ------------------------------------------------------------------------------- */
static cJSON *lib_arr(void) {
  return store_branch("lib", 0);
}
cJSON *lib_all(void) {
  return lib_arr();
}
cJSON *lib_get(const char *id) {
  return cJSON_GetObjectItemCaseSensitive(lib_arr(), id);
}
int lib_has(const char *id) {
  cJSON *it = lib_get(id);
  return it && !js_bool(it, "removed", 1);
}
void lib_invalidate(void) {
  libVer++;
}
void lib_commit(void) {
  libVer++;
  store_set_node("lib", store_node("lib"));
}
unsigned lib_version(void) {
  return libVer;
}
unsigned sb_meta_version(void) {
  return metaVer;
}
static void push_item(cJSON *it) {
  if (acct_is_nuvio()) {
    nv_push_soon();
    return;
  } /* the next sync carries the recorded Nuvio edits */
  const char *ak = sb_auth_key();
  if (!ak || sp_local_only())
    return; /* (a profile that is not the account's own keeps its list on this device) */
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON *ch = cJSON_CreateArray();
  cJSON_AddItemToArray(ch, cJSON_Duplicate(it, 1));
  cJSON_AddItemToObject(o, "changes", ch);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  net_post_json(STREMIO_API "/api/datastorePut", body, NULL, NULL);
  free(body);
}
static void lib_store(cJSON *it, int push) {
  char iso[40];
  if (acct_is_nuvio())
    nm_ms_iso(nm_now_ms(), iso, sizeof iso);
  else
    now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(it, "_mtime");
  cJSON_AddStringToObject(it, "_mtime", iso);
  libVer++;
  store_set_node("lib", store_node("lib"));
  if (push)
    push_item(it);
}
void lib_save(cJSON *it) {
  lib_store(it, 1);
}
static void set_str(cJSON *o, const char *k, const char *v) {
  /* A missing metadata field can use the current value as its fallback. */
  if (v && !strcmp(v, js_str(o, k, "")))
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddStringToObject(o, k, v ? v : "");
}
static void set_bool(cJSON *o, const char *k, int v) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, k);
  cJSON_AddBoolToObject(o, k, v);
}
static void nv_stamp(cJSON *o, const char *field, int on) {
  cJSON_DeleteItemFromObjectCaseSensitive(o, field);
  double t = nm_now_ms();
  cJSON_AddNumberToObject(o, field, on ? t : -t);
}
static void nv_watched_stamp(cJSON *it, const char *key, int on) {
  cJSON *edits = cJSON_GetObjectItemCaseSensitive(it, NM_WATCHED_EDITS);
  if (!edits)
    edits = cJSON_AddObjectToObject(it, NM_WATCHED_EDITS);
  nv_stamp(edits, key, on);
}
/* the year as the title's metadata gives it ("2019", "2019–2021"), when that metadata is at hand */
static void meta_year(const Item *it, char *out, size_t cap) {
  out[0] = 0;
  const cJSON *m = sb_meta_cached(it->type, it->id), *y = cJSON_GetObjectItemCaseSensitive(m, "year");
  if (cJSON_IsString(y) && y->valuestring)
    copy_str(out, cap, y->valuestring);
  else if (cJSON_IsNumber(y))
    snprintf(out, cap, "%d", (int)y->valuedouble);
}
cJSON *lib_new_item(const Item *it) {
  char iso[40];
  now_iso(iso, sizeof iso);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "_id", it->id);
  cJSON_AddStringToObject(o, "name", it->name);
  cJSON_AddStringToObject(o, "type", it->type);
  cJSON_AddStringToObject(o, "poster", it->poster);
  cJSON_AddStringToObject(o, "posterShape", "poster");
  cJSON_AddStringToObject(o, "background", it->background);
  cJSON_AddStringToObject(o, "logo", it->logo);
  cJSON_AddStringToObject(o, "year", "");
  cJSON_AddBoolToObject(o, "removed", 1);
  cJSON_AddBoolToObject(o, "temp", 1);
  cJSON_AddStringToObject(o, "_ctime", iso);
  cJSON_AddStringToObject(o, "_mtime", iso);
  cJSON *s = cJSON_CreateObject();
  cJSON_AddStringToObject(s, "lastWatched", iso);
  cJSON_AddNumberToObject(s, "timeWatched", 0);
  cJSON_AddNumberToObject(s, "timeOffset", 0);
  cJSON_AddNumberToObject(s, "overallTimeWatched", 0);
  cJSON_AddNumberToObject(s, "timesWatched", 0);
  cJSON_AddNumberToObject(s, "flaggedWatched", 0);
  cJSON_AddNumberToObject(s, "duration", 0);
  cJSON_AddStringToObject(s, "video_id", "");
  cJSON_AddStringToObject(s, "watched", "");
  cJSON_AddBoolToObject(s, "noNotif", 0);
  cJSON_AddItemToObject(o, "state", s);
  cJSON_AddItemToObject(lib_arr(), it->id, o);
  return o;
}
/* ---- the viewing history: titles played, or marked watched, that were never saved ---------------------------------
   They are in the library already (removed + temp: kept for their place and marks), so My List only has to show them.
   One taken out of the history is remembered on this TV, for this profile; nothing is told to the account, and only
   the viewer's own play, mark or save here brings it back. */
#define HISTORY_HIDDEN_MAX 2000
static void history_show(const char *id) {
  cJSON *hidden = store_node("historyHidden");
  if (!cJSON_GetObjectItemCaseSensitive(hidden, id))
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(hidden, id);
  store_set_node("historyHidden", hidden);
}
/* some episode of it is marked watched, as far as the item alone tells */
static int episodes_marked(const cJSON *s) {
  return cJSON_GetArraySize(js_arr(s, "nvEps")) || cJSON_GetArraySize(js_arr(s, NV_LOCAL_WATCHED)) ||
         cJSON_GetArraySize(js_arr(s, "watchedEpisodes")) || sb_watched_bits_any(js_str(s, "watched", ""));
}
static int history_item(const cJSON *l) {
  const char *ty = js_str(l, "type", "");
  const cJSON *s = js_obj(l, "state");
  return js_bool(l, "removed", 0) && js_bool(l, "temp", 0) && js_str(l, "name", "")[0] && js_str(l, "_id", "")[0] &&
         (!strcmp(ty, "movie") || !strcmp(ty, "series") || !strcmp(ty, "anime")) &&
         (js_num(s, "timeOffset", 0) > 0 || js_num(s, "timesWatched", 0) > 0 || episodes_marked(s));
}
int lib_in_history(const char *id) {
  return history_item(lib_get(id)) && !cJSON_GetObjectItemCaseSensitive(store_node("historyHidden"), id);
}
double lib_seen_at(const cJSON *l) {
  const cJSON *s = js_obj(l, "state");
  return fmax(tms(cJSON_GetObjectItemCaseSensitive(s, "lastWatched")), js_num(s, NM_SEEN_AT, 0));
}
static int cmp_id(const void *a, const void *b) {
  return strcmp(*(const char *const *)a, *(const char *const *)b);
}
static int cmp_later(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return x < y ? 1 : x > y ? -1 : 0;
}
int lib_history(const cJSON **out, int max) {
  const cJSON *hidden = store_node("historyHidden"), *it;
  int nh = 0, n = 0, size = cJSON_GetArraySize(lib_arr());
  const char **ids = malloc(sizeof *ids * (size_t)(cJSON_GetArraySize(hidden) + 1));
  const cJSON **all = malloc(sizeof *all * (size_t)(size + 1));
  double *when = malloc(sizeof *when * (size_t)(size + 1));
  if (ids && all && when) {
    cJSON_ArrayForEach(it, hidden) ids[nh++] = it->string;
    qsort(ids, nh, sizeof *ids, cmp_id);
    cJSON_ArrayForEach(it, lib_arr()) {
      const char *id = js_str(it, "_id", "");
      if (history_item(it) && !(nh && bsearch(&id, ids, nh, sizeof *ids, cmp_id)))
        all[n++] = it;
    }
    double from = 0;
    if (n > max) { /* the ones seen last */
      for (int i = 0; i < n; i++)
        when[i] = lib_seen_at(all[i]);
      qsort(when, n, sizeof *when, cmp_later);
      from = when[max - 1];
    }
    int kept = 0;
    for (int i = 0; i < n && kept < max; i++)
      if (n <= max || lib_seen_at(all[i]) >= from)
        out[kept++] = all[i];
    n = kept;
  } else
    n = 0;
  free(ids);
  free(all);
  free(when);
  return n;
}
int lib_history_remove(const char *id) {
  if (!lib_in_history(id))
    return 0;
  cJSON *hidden = store_branch("historyHidden", 0), *mark = cJSON_CreateNumber((double)time(NULL) * 1000);
  if (!mark || !cJSON_AddItemToObject(hidden, id, mark)) {
    cJSON_Delete(mark);
    return 0;
  }
  while (cJSON_GetArraySize(hidden) > HISTORY_HIDDEN_MAX)
    cJSON_Delete(cJSON_DetachItemFromArray(hidden, 0)); /* (in the order they were taken out) */
  store_set_node("historyHidden", hidden);
  lib_cw_remove(id); /* no card for it on Home either */
  lib_invalidate();
  return 1;
}
void lib_toggle(const Item *it) {
  cJSON *l = lib_get(it->id);
  const cJSON *rm = cJSON_GetObjectItemCaseSensitive(l, "removed");
  if (l && cJSON_IsFalse(rm)) {
    set_bool(l, "removed", 1);
    if (acct_is_nuvio())
      nv_stamp(l, NM_LIBRARY_EDIT, 0);
    lib_save(l);
    return;
  } /* removing leaves temp as it was */
  if (!l)
    l = lib_new_item(it);
  history_show(it->id);
  set_bool(l, "removed", 0);
  set_bool(l, "temp", 0);
  /* what the title page knows wins over what the item had */
  char yr[32];
  meta_year(it, yr, sizeof yr);
  set_str(l, "name", it->name[0] ? it->name : js_str(l, "name", ""));
  set_str(l, "type", it->type[0] ? it->type : js_str(l, "type", ""));
  set_str(l, "poster", it->poster[0] ? it->poster : js_str(l, "poster", ""));
  set_str(l, "posterShape", !strcmp(it->type, "tv") ? "square" : "poster");
  set_str(l, "background", it->background[0] ? it->background : js_str(l, "background", ""));
  set_str(l, "logo", it->logo[0] ? it->logo : js_str(l, "logo", ""));
  set_str(l, "year", yr[0] ? yr : js_str(l, "year", ""));
  if (acct_is_nuvio()) {
    double now = nm_now_ms();
    cJSON_DeleteItemFromObjectCaseSensitive(l, "nvAddedAt");
    cJSON_AddNumberToObject(l, "nvAddedAt", now);
    const cJSON *state = js_obj(l, "state");
    int series = !strcmp(it->type, "series") || !strcmp(it->type, "anime");
    int started = js_num(state, "timeOffset", 0) > 0 || cJSON_GetArraySize(js_arr(state, "nvEps"));
    NmStatus initial = lib_item_watched(it) ? NM_COMPLETED : series && started ? NM_WATCHING : NM_PLAN;
    if (!nm_status_choose(l, initial, now))
      nv_stamp(l, NM_LIBRARY_EDIT, 1);
    CatalogMetrics metrics;
    const cJSON *metadata = sb_meta_cached(it->type, it->id);
    catalog_metrics_read(&metrics, metadata);
    const cJSON *genres = js_arr(metadata, "genres");
    if (genres && genres->child && cJSON_GetArraySize(genres) <= 32 && !js_arr(l, "genres")) {
      cJSON *copy = cJSON_Duplicate(genres, 1);
      if (!cJSON_AddItemToObject(l, "genres", copy))
        cJSON_Delete(copy);
    }
    if (!metrics.runtime)
      metrics.runtime = it->catalog.runtime;
    if (!metrics.imdbScore)
      metrics.imdbScore = it->catalog.imdbScore;
    if (metrics.runtime > 0) {
      cJSON_DeleteItemFromObjectCaseSensitive(l, "runtime");
      cJSON_AddNumberToObject(l, "runtime", metrics.runtime);
    }
    if (metrics.imdbScore > 0) {
      cJSON_DeleteItemFromObjectCaseSensitive(l, "imdbRating");
      cJSON_AddNumberToObject(l, "imdbRating", metrics.imdbScore);
    }
  }
  lib_save(l);
}
static void item_from_lib(Item *out, const cJSON *l) {
  memset(out, 0, sizeof *out);
  const cJSON *s = js_obj(l, "state");
  copy_str(out->id, sizeof out->id, js_str(l, "_id", ""));
  copy_str(out->type, sizeof out->type, js_str(l, "type", "movie"));
  copy_str(out->name, sizeof out->name, js_str(l, "name", ""));
  copy_str(out->poster, sizeof out->poster, js_str(l, "poster", ""));
  copy_str(out->background, sizeof out->background, js_str(l, "background", ""));
  copy_str(out->logo, sizeof out->logo, js_str(l, "logo", ""));
  const char *vid = js_str(s, "video_id", "");
  copy_str(out->videoId, sizeof out->videoId, *vid ? vid : out->id);
  double d = js_num(s, "duration", 0), t = js_num(s, "timeOffset", 0);
  out->progress = d > 0 ? (float)(t / d) : 0;
  out->left = d > 0 ? (float)((d - t) / 60000.0) : 0;
}
typedef struct {
  const cJSON *item;
  double watched;
  char next[80]; /* up next: the episode to open (the library item's episode is finished); empty: as it stands */
  int up, se, ep;
  unsigned name, video; /* its name's and its video's hash, to find a title kept twice */
} CwPick;
static int cmp_cw(const void *a, const void *b) {
  const CwPick *x = a, *y = b;
  if (x->watched < y->watched)
    return 1;
  if (x->watched > y->watched)
    return -1;
  return strcmp(js_str(x->item, "_id", ""), js_str(y->item, "_id", ""));
}
int lib_id_is_anime(const char *type, const char *id) {
  if (type && !strcmp(type, "anime"))
    return 1;
  if (!id)
    return 0;
  if (!strncmp(id, "kitsu:", 6) || !strncmp(id, "anilist:", 8) || !strncmp(id, "mal:", 4) || !strncmp(id, "anidb:", 6))
    return 1;
  return !strncmp(id, "tt", 2) && app_anime_on() && anime_map_alid(id) > 0;
}
#define ANIME_LIBRARY_KINDS "animeLibraryCinemeta"
int lib_item_is_anime(const cJSON *it) {
  const char *type = js_str(it, "type", ""), *id = js_str(it, "_id", "");
  return lib_id_is_anime(type, id) || lib_id_is_anime(NULL, js_str(js_obj(it, "state"), "video_id", "")) ||
         meta_is_anime(it) || js_bool(store_node(ANIME_LIBRARY_KINDS), id, 0) ||
         meta_is_anime(sb_meta_cached(type, id));
}
/* Old library records often contain just an IMDb ID and artwork. Resolve their in-progress titles in the
   background and remember the classification on this device. */
static unsigned animeLibraryVer, animeProbeLibVer;
static Uint32 animeProbeAt;
static int animeProbeOffset, animeProbePending;
void lib_anime_changed(void) {
  animeLibraryVer++;
}
unsigned lib_anime_version(void) {
  return animeLibraryVer;
}
static int anime_probe_save(const char *id, const cJSON *meta) {
  if (!js_str(meta, "country", "")[0] || !js_arr(meta, "genres"))
    return 0;
  int anime = meta_is_anime(meta);
  cJSON *known = store_node(ANIME_LIBRARY_KINDS);
  if (!cJSON_IsObject(known))
    known = cJSON_CreateObject();
  cJSON_DeleteItemFromObjectCaseSensitive(known, id);
  cJSON_AddBoolToObject(known, id, anime);
  store_set_node(ANIME_LIBRARY_KINDS, known);
  if (anime) {
    animeLibraryVer++;
    if (getenv("SB_ROWLOG"))
      fprintf(stderr, "[anime] classified library title %s\n", id);
  }
  return 1;
}
static void anime_probe_cinemeta(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  char *id = ud;
  cJSON *answer = status == 200 ? net_json(body) : NULL;
  anime_probe_save(id, js_obj(answer, "meta"));
  net_json_free(answer);
  animeProbePending = 0;
  free(id);
}
void lib_anime_tick(void) {
  if (animeProbePending)
    return;
  Uint32 now = SDL_GetTicks();
  if (animeProbeLibVer != libVer) {
    animeProbeLibVer = libVer;
    animeProbeOffset = 0;
    animeProbeAt = now + 250;
  }
  if ((Sint32)(now - animeProbeAt) < 0)
    return;
  const cJSON *known = store_node(ANIME_LIBRARY_KINDS), *it;
  int i = 0;
  cJSON_ArrayForEach(it, lib_arr()) {
    if (i++ < animeProbeOffset)
      continue;
    const char *type = js_str(it, "type", ""), *id = js_str(it, "_id", "");
    const cJSON *state = js_obj(it, "state");
    double progress = js_num(state, "timeOffset", 0), duration = js_num(state, "duration", 0);
    if ((!sb_is_imdb(id) || id[2] == 0 || id[strspn(id + 2, "0123456789") + 2]) ||
        (strcmp(type, "movie") && strcmp(type, "series")) || (js_bool(it, "removed", 0) && !js_bool(it, "temp", 0)) ||
        progress <= 0 || (duration > 0 && progress > duration * 0.96) ||
        cJSON_IsBool(cJSON_GetObjectItemCaseSensitive(known, id)) ||
        lib_id_is_anime(NULL, js_str(state, "video_id", "")))
      continue;
    const cJSON *cached = sb_meta_cached(type, id);
    if (meta_is_anime(cached) && anime_probe_save(id, cached))
      continue;
    /* Account addons may list only one country for co-productions. Use Cinemeta to classify IMDb titles. */
    char *probe = strdup(id), url[160];
    if (!probe)
      break;
    snprintf(url, sizeof url, CINEMETA "/meta/%s/%s.json", type, id);
    animeProbePending = 1;
    animeProbeOffset = i;
    animeProbeAt = now + 250;
    net_get_timeout(url, 6000, anime_probe_cinemeta, probe);
    return;
  }
  animeProbeOffset = 0;
  animeProbeAt = now + 60000;
}
int sb_video_special(const cJSON *v) {
  const cJSON *se = v ? cJSON_GetObjectItemCaseSensitive(v, "season") : NULL;
  return cJSON_IsNumber(se) && se->valuedouble == 0;
}
int sb_video_unreleased(const cJSON *v) {
  time_t at;
  return sb_video_is_tba(v) || (sb_video_release_at(v, &at) && at > time(NULL));
}
/* Up next: the episode after the one just finished, from the episode list already in memory for the title (never a
   disk read or a parse here: this runs on the draw thread each time the row is built). A title whose list is not in
   memory is asked for off this thread (meta_ask with prefetch: the disk copy is read on the file thread, and only when
   the cache index already knows it; else the addons), two at a time and two per build, newest first. When the asks
   have all finished (answered or not) and some title was left waiting, the boards are told so Continue Watching is
   built again. A title shows "Up next" once its list has been loaded in this session (by this, or by opening it); one
   never resolved simply does not. The first episode after it that is not watched, has a valid release time that has
   passed and is not TBA; none when the list is not there (yet), the episode is not finished, or no such episode
   exists. The answer is kept for ten minutes per title and episode, until the library or that title's list changes,
   and stays valid when the list has left memory; "list not there yet" is not kept, so its arrival is not ignored.
   Reading lists (the watched mapping and the search for the episode, see upnext.h) is done in steps of counted work
   against UP_WORK per build, whatever the number of titles; a title the budget runs out on keeps its cursors (up to
   eight titles, dropped when the library or that title's list changes) and carries on in the next build, asked for by
   the same notice. A list older than six hours is asked for again (and read as it is meanwhile), once per half hour
   per title at most. */
#define UP_WORK 200000
#define UP_ASKED 256
#define UP_ASK_GAP 600
#define UP_REFRESH_GAP 1800
static struct {
  char id[64], cur[80], next[80];
  unsigned lv, mrev;
  unsigned scope;
  time_t at;
  int se, ep;
} nextMemo[256];
static struct {
  char id[64];
  time_t at;
} upAsked[UP_ASKED]; /* the titles asked for lately, answered or not: one ask per UP_ASK_GAP each (UP_REFRESH_GAP when
                       only refreshing an old list, so a failing refresh is not retried on every build) */
static unsigned upPending; /* asks in flight */
static long upWork; /* list reading left for this build, in the units of sb_next_scan_step */
static int upBudget; /* asks left for this build */
static int upGot, upMore; /* a list came in; a title was left waiting */
static int upSync; /* the ask being made answered on the spot */
static void up_settle(void) {
  if (upPending || !(upGot || upMore))
    return;
  upGot = upMore = 0;
  app_cw_stale();
}
static void on_up_meta(cJSON *m, void *ud) {
  (void)ud;
  if (upPending)
    upPending--;
  if (m && js_arr(m, "videos"))
    upGot = 1;
  if (upSync) {
    upBudget++;
    return;
  }
  up_settle();
}
static void up_ask(const char *type, const char *id, time_t gap) {
  if (!id[0])
    return;
  time_t now = time(NULL);
  int at = 0;
  for (int i = 0; i < UP_ASKED; i++) {
    if (upAsked[i].id[0] && !strcmp(upAsked[i].id, id)) {
      at = i;
      if (now - upAsked[i].at < gap)
        return;
      break;
    }
    if (upAsked[i].at < upAsked[at].at)
      at = i;
  }
  if (upBudget <= 0 || upPending >= 2) {
    upMore = 1;
    return;
  }
  copy_str(upAsked[at].id, sizeof upAsked[at].id, id);
  upAsked[at].at = now;
  upBudget--;
  upPending++;
  upSync = 1;
  meta_ask(type, id, on_up_meta, NULL, 1);
  upSync = 0;
}
/* an episode is marked watched, from what the library item alone says (no episode list is read) */
static int ep_marked(const cJSON *l, const char *vid, int season, int episode) {
  const cJSON *s = js_obj(l, "state"), *e;
  const char *bits = js_str(s, "watched", "");
  size_t n = strlen(vid);
  if (!n)
    return 0;
  if (nv_local_watched_entry(s, vid))
    return 1;
  if (season >= 0) {
    char key[32];
    snprintf(key, sizeof key, "%d:%d", season, episode);
    cJSON_ArrayForEach(e, js_arr(s, "nvEps"))
      if (cJSON_IsString(e) && !strcmp(e->valuestring, key))
        return 1;
  }
  return !strncmp(bits, vid, n) && bits[n] == ':' && sb_watched_bits_any(bits); /* (Stremio's: the last one marked) */
}
static int next_from_memo(const cJSON *l, CwPick *pick, int i) {
  copy_str(pick->next, sizeof pick->next, nextMemo[i].next);
  pick->se = nextMemo[i].se;
  pick->ep = nextMemo[i].ep;
  if (!pick->next[0])
    return 0;
  if (nextMemo[i].lv != libVer && ep_marked(l, pick->next, pick->se, pick->ep)) {
    pick->next[0] = 0; /* (an older answer, and that one has been seen since) */
    return 0;
  }
  return 1;
}
static int next_episode(const cJSON *l, CwPick *pick) {
  const cJSON *s = js_obj(l, "state");
  const char *id = js_str(l, "_id", ""), *cur = js_str(s, "video_id", ""), *type = js_str(l, "type", "series");
  pick->next[0] = 0;
  pick->se = pick->ep = 0;
  const cJSON *meta = sb_meta_cached(type, id);
  unsigned mrev = meta ? meta_rev(type, id) : 0, lv = libVer, scope = store_stream_scope();
  if (meta && meta_age(type, id) >= META_REFRESH_S)
    up_ask(type, id, UP_REFRESH_GAP);
  time_t now = time(NULL);
  int slot = 0, last = -1; /* last: what this title's row said before the library or its list moved on */
  for (int i = 0; i < 256; i++) {
    if (nextMemo[i].at && nextMemo[i].scope == scope && !strcmp(nextMemo[i].id, id) && !strcmp(nextMemo[i].cur, cur)) {
      if (now - nextMemo[i].at < 600 && nextMemo[i].lv == lv && (!meta || nextMemo[i].mrev == mrev))
        return next_from_memo(l, pick, i);
      last = i;
    }
    if (nextMemo[i].at < nextMemo[slot].at)
      slot = i;
  }
  /* Until the new answer is in, the card stays as it was: every save moves the library, and a row that drops its
     finished shows while their lists are read again takes the focus with it. */
  if (!meta) {
    sb_next_scan_forget(id);
    up_ask(type, id, UP_ASK_GAP);
    return last >= 0 && next_from_memo(l, pick, last);
  }
  UpNextPick found;
  int done = sb_next_scan_step(l, js_arr(meta, "videos"), lv, mrev, &upWork, now, &found);
  if (done <= 0) {
    if (done == 0)
      upMore = 1;
    return last >= 0 && next_from_memo(l, pick, last);
  }
  if (last >= 0)
    slot = last;
  copy_str(pick->next, sizeof pick->next, found.next);
  pick->se = found.se;
  pick->ep = found.ep;
  nextMemo[slot].lv = lv;
  nextMemo[slot].mrev = mrev;
  nextMemo[slot].scope = scope;
  nextMemo[slot].at = now;
  nextMemo[slot].se = pick->se;
  nextMemo[slot].ep = pick->ep;
  copy_str(nextMemo[slot].id, sizeof nextMemo[slot].id, id);
  copy_str(nextMemo[slot].cur, sizeof nextMemo[slot].cur, cur);
  copy_str(nextMemo[slot].next, sizeof nextMemo[slot].next, pick->next);
  return pick->next[0] != 0;
}
/* the episode the saved place is in: Nuvio's own numbers when it gave them, else what the video id says */
static int saved_episode(const cJSON *l, int *season, int *episode) {
  const cJSON *s = js_obj(l, "state"), *se = cJSON_GetObjectItemCaseSensitive(s, "nvSeason"),
              *ep = cJSON_GetObjectItemCaseSensitive(s, "nvEpisode");
  if (sb_episode_coordinates(se, ep)) {
    *season = se->valueint;
    *episode = ep->valueint;
    return 1;
  }
  return sb_vid_episode(js_str(l, "_id", ""), js_str(s, "video_id", ""), season, episode);
}
/* the saved video itself is marked watched, from what the item alone says */
static int saved_marked(const cJSON *l) {
  const cJSON *s = js_obj(l, "state");
  int se, ep;
  if (!strcmp(js_str(l, "type", ""), "movie"))
    return lib_movie_watched(l);
  saved_episode(l, &se, &ep);
  return ep_marked(l, js_str(s, "video_id", ""), se, ep);
}
static int saved_done(const cJSON *l) {
  const cJSON *s = js_obj(l, "state");
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  return sb_place_done(to, d, d > 0 && to > d * 0.95 && saved_marked(l));
}
/* The same title kept twice, under two providers' ids (the phone's and an addon's): the one watched last stays. Told by
   the video in progress, else by name, provider and the episode (a film: its length), so a remake is never taken for
   the original. */
static unsigned cw_hash(const char *p) {
  unsigned h = 2166136261u;
  for (; *p; p++)
    h = (h ^ (unsigned)tolower((unsigned char)*p)) * 16777619u;
  return h;
}
static int cw_same(const cJSON *a, const cJSON *b) {
  const cJSON *x = js_obj(a, "state"), *y = js_obj(b, "state");
  const char *ia = js_str(a, "_id", ""), *ib = js_str(b, "_id", ""), *v = js_str(x, "video_id", "");
  if (*v && !strcmp(v, js_str(y, "video_id", "")))
    return 1;
  int s1, e1, s2, e2;
  if (sb_is_imdb(ia) == sb_is_imdb(ib) || strcmp(js_str(a, "type", ""), js_str(b, "type", "")) ||
      strcasecmp(js_str(a, "name", ""), js_str(b, "name", "")))
    return 0;
  if (!strcmp(js_str(a, "type", ""), "movie")) {
    double d = js_num(x, "duration", 0), f = js_num(y, "duration", 0);
    return d > 0 && f > 0 && fabs(d - f) < d * 0.02;
  }
  return saved_episode(a, &s1, &e1) && saved_episode(b, &s2, &e2) && e1 == e2 && (s1 == s2 || s1 < 0 || s2 < 0);
}
static int cw_once(CwPick *p, int n) {
  int kept = 0;
  for (int i = 0; i < n; i++) {
    p[i].name = cw_hash(js_str(p[i].item, "name", ""));
    p[i].video = cw_hash(js_str(js_obj(p[i].item, "state"), "video_id", ""));
  }
  for (int i = 0; i < n; i++) {
    int dup = 0;
    for (int j = 0; j < kept && !dup; j++)
      dup = (p[j].name == p[i].name || p[j].video == p[i].video) && cw_same(p[j].item, p[i].item);
    if (!dup)
      p[kept++] = p[i];
  }
  return kept;
}
int lib_cw_items_k(ItemList *out, int kind) {
  const cJSON *lib = lib_arr(), *dismissed = store_node("cwDismissed");
  int base = kind & 7, noAnime = kind & LIB_CW_NO_ANIME;
  CwPick *picks = NULL;
  int n = 0, cap = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, lib) {
    const cJSON *s = js_obj(it, "state");
    const char *ty = js_str(it, "type", "");
    if (!strcmp(ty, "other") || (js_bool(it, "removed", 0) && !js_bool(it, "temp", 0)))
      continue;
    double to = js_num(s, "timeOffset", 0);
    int up = to <= 0 || saved_done(it); /* finished: a series may still have its next episode to show */
    if (up && ((strcmp(ty, "series") && strcmp(ty, "anime")) || !js_str(s, "video_id", "")[0]))
      continue;
    if (!js_str(it, "name", "")[0])
      continue;
    double watched = tms(cJSON_GetObjectItemCaseSensitive(s, "lastWatched"));
    if (up && !(watched > (double)time(NULL) * 1000 - 60.0 * 24 * 60 * 60 * 1000))
      continue; /* (watched in the last 60 days) */
    const cJSON *mark = cJSON_GetObjectItemCaseSensitive(dismissed, js_str(it, "_id", ""));
    if (mark) {
      const char *vid = js_str(s, "video_id", "");
      /* (no place at all: nothing was played since, only marked watched) */
      if (to <= 0 || watched <= js_num(mark, "at", 0) ||
          (to == js_num(mark, "offset", 0) && !strcmp(vid, js_str(mark, "vid", ""))))
        continue;
    }
    int anime = (noAnime || base == LIB_CW_ANIME) && lib_item_is_anime(it);
    int want;
    if (base == LIB_CW_SERIES)
      want = !strcmp(ty, "series") && !(noAnime && anime);
    else if (base == LIB_CW_MOVIES)
      want = !strcmp(ty, "movie") && !(noAnime && anime);
    else if (base == LIB_CW_ANIME)
      want = anime;
    else
      want = !(noAnime && anime);
    if (!want)
      continue;
    if (n == cap) {
      int ncap = cap ? cap * 2 : 32;
      CwPick *grow = realloc(picks, sizeof *picks * (size_t)ncap);
      if (!grow)
        break; /* out of memory: the ones found so far */
      picks = grow;
      cap = ncap;
    }
    double recency = watched > 0 ? watched : tms(cJSON_GetObjectItemCaseSensitive(it, "_mtime"));
    picks[n++] = (CwPick){ .item = it, .watched = recency, .up = up };
  }
  if (n)
    qsort(picks, n, sizeof *picks, cmp_cw);
  n = cw_once(picks, n);
  /* the finished episodes' next ones, newest first (two asked for and UP_WORK of list reading per build, the rest on
     the next one); those without one are left out */
  int kept = 0;
  upBudget = 2;
  upWork = UP_WORK;
  for (int i = 0; i < n; i++) {
    if (picks[i].up && !next_episode(picks[i].item, &picks[i]))
      continue;
    picks[kept++] = picks[i];
  }
  n = kept;
  up_settle();
  out->items = calloc(n ? n : 1, sizeof(Item));
  if (!out->items)
    n = 0;
  out->n = n;
  out->total = n;
  for (int i = 0; i < n; i++) {
    item_from_lib(&out->items[i], picks[i].item);
    out->items[i].cw = 1;
    out->items[i].anime = base == LIB_CW_ANIME;
    if (picks[i].up) { /* the next episode, from the start: no progress */
      copy_str(out->items[i].videoId, sizeof out->items[i].videoId, picks[i].next);
      out->items[i].progress = out->items[i].left = 0;
      out->items[i].up = 1;
      out->items[i].upSe = picks[i].se;
      out->items[i].upEp = picks[i].ep;
    }
  }
  free(picks);
  return n;
}
int lib_cw_items(ItemList *out) {
  return lib_cw_items_k(out, LIB_CW_ALL);
}
/* Dismissal stays with the profile on this device. Account sync can update the resume position independently. */
int lib_cw_remove(const char *id) {
  const cJSON *state = js_obj(lib_get(id), "state");
  if (!state)
    return 0;
  cJSON *dismissed = store_branch("cwDismissed", 0);
  if (!dismissed)
    return 0;
  double now = (double)time(NULL) * 1000;
  double watched = tms(cJSON_GetObjectItemCaseSensitive(state, "lastWatched"));
  cJSON *mark = cJSON_CreateObject();
  if (!mark)
    return 0;
  int saved =
      cJSON_AddNumberToObject(mark, "at", watched > now ? watched : now) &&
      cJSON_AddNumberToObject(mark, "offset", js_num(state, "timeOffset", 0)) &&
      cJSON_AddStringToObject(mark, "vid", js_str(state, "video_id", "")) &&
      (cJSON_GetObjectItemCaseSensitive(dismissed, id) ? cJSON_ReplaceItemInObjectCaseSensitive(dismissed, id, mark)
                                                       : cJSON_AddItemToObject(dismissed, id, mark));
  if (!saved) {
    cJSON_Delete(mark);
    return 0;
  }
  while (cJSON_GetArraySize(dismissed) > 500) { /* (the oldest go: past the row's sixty days for the most part) */
    cJSON *old = dismissed->child, *m;
    cJSON_ArrayForEach(m, dismissed)
      if (js_num(m, "at", 0) < js_num(old, "at", 0))
        old = m;
    cJSON_Delete(cJSON_DetachItemViaPointer(dismissed, old));
  }
  store_set_node("cwDismissed", dismissed);
  lib_invalidate();
  return 1;
}
int lib_watch_again_items(ItemList *out, int noAnime, int max) {
  *out = (ItemList){ 0 };
  const cJSON *lib = lib_arr(), *it;
  int count = cJSON_GetArraySize(lib);
  if (count <= 0 || max <= 0)
    return 0;
  struct WatchPick {
    const cJSON *item;
    double watched;
  } *picks = calloc((size_t)max, sizeof *picks);
  if (!picks)
    return 0;
  int n = 0;
  double cutoff = ((double)time(NULL) - 60.0 * 24 * 60 * 60) * 1000;
  cJSON_ArrayForEach(it, lib) {
    const char *type = js_str(it, "type", "");
    const char *id = js_str(it, "_id", "");
    if (strcmp(type, "movie") || !id[0] || !js_str(it, "name", "")[0] || (noAnime && lib_item_is_anime(it)) ||
        !lib_movie_watched(it))
      continue;
    const cJSON *s = js_obj(it, "state");
    double watched = tms(cJSON_GetObjectItemCaseSensitive(s, "lastWatched"));
    if (watched <= 0 || watched >= cutoff || (n == max && watched <= picks[n - 1].watched))
      continue;
    int at = n < max ? n++ : n - 1;
    while (at > 0 && watched > picks[at - 1].watched) {
      picks[at] = picks[at - 1];
      at--;
    }
    picks[at] = (struct WatchPick){ it, watched };
  }
  if (n > 0 && (out->items = calloc((size_t)n, sizeof *out->items))) {
    out->n = out->total = n;
    for (int i = 0; i < n; i++) {
      Item *item = &out->items[i];
      item_from_lib(item, picks[i].item);
      copy_str(item->videoId, sizeof item->videoId, item->id);
      item->progress = item->left = 0;
    }
  }
  free(picks);
  return out->n;
}
int lib_resume_at(const char *id, const char *vid, double *at, double *dur) {
  const cJSON *l = lib_get(id), *s = js_obj(l, "state");
  *at = *dur = 0;
  if (!s)
    return 0;
  const char *saved = js_str(s, "video_id", "");
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  /* (a film's place may come without a video id: it is the film's own) */
  if (strcmp(*saved ? saved : id, vid) || !isfinite(to) || !(to > 5000) || to > 7 * 86400000.0 || saved_done(l))
    return 0;
  *at = to;
  *dur = isfinite(d) && d > to ? d : 0;
  return 1;
}
int lib_saved_episode(const char *id, int *season, int *episode) {
  return saved_episode(lib_get(id), season, episode);
}
void sb_episode_words(int season, int episode, char *out, size_t cap) {
  char n[16];
  snprintf(n, sizeof n, "%d", episode);
  if (episode < 0 || (!episode && season <= 0))
    out[0] = 0;
  else if (!season)
    copy_str(out, cap, T1("Special {n}", "n", n));
  else if (season < 0)
    snprintf(out, cap, "E%d", episode);
  else
    snprintf(out, cap, "S%d E%d", season, episode);
}
void lib_play_label(const char *id, const char *vid, int season, int episode, char *out, size_t cap) {
  double at, dur;
  char e[64], left[64];
  int resume = lib_resume_at(id, vid, &at, &dur);
  sb_episode_words(season, episode, e, sizeof e);
  if (!e[0])
    copy_str(out, cap, T(resume ? "Resume" : "Play"));
  else
    copy_str(out, cap, resume ? T1("Resume {e}", "e", e) : T1("Play {e}", "e", e));
  if (!resume || !(dur > 0))
    return;
  /* whole minutes, never "0": the last one counts as one */
  sb_fmt_runtime((int)ceil((dur - at) / 60000), left, sizeof left);
  size_t n = strlen(out);
  snprintf(out + n, cap - n, " \xC2\xB7 %s", T1("{t} left", "t", left));
}
static int cw_info_of(const cJSON *l, const Item *it, CwInfo *out) {
  const cJSON *s = js_obj(l, "state");
  if (!s)
    return 0;
  double to = js_num(s, "timeOffset", 0), d = js_num(s, "duration", 0);
  if (!(to > 0) || !(d > 0) || saved_done(l))
    return 0;
  const char *vid = js_str(s, "video_id", "");
  if (!strcmp(it->type, "series") && !*vid)
    return 0;
  copy_str(out->vid, sizeof out->vid, *vid ? vid : it->id);
  out->pct = (float)(to / d);
  out->leftMin = (float)((d - to) / 60000.0);
  return 1;
}
int lib_cw_info(const Item *it, CwInfo *out) {
  return cw_info_of(lib_get(it->id), it, out);
}
static char progId[64];
static Uint32 progPushT;
void lib_set_progress(const char *id, const Item *it, const char *vid, double to, double dur, int force,
                      int season, int episode) {
  cJSON *l = lib_get(id);
  if (!l)
    l = lib_new_item(it);
  if (to > 0 && js_bool(l, "removed", 0) && !js_bool(l, "temp", 0)) {
    cJSON_DeleteItemFromObjectCaseSensitive(l, "temp");
    cJSON_AddBoolToObject(l, "temp", 1);
  }
  cJSON *s = cJSON_GetObjectItemCaseSensitive(l, "state");
  if (!s) {
    s = cJSON_CreateObject();
    cJSON_AddItemToObject(l, "state", s);
  }
  if (it && !strcmp(it->id, id)) { /* its pictures and name from the title playing now: art kept wrong once (a title
                                      cast over another) is put right */
    const char *k[4] = { "name", "poster", "background", "logo" },
               *v[4] = { it->name, it->poster, it->background, it->logo };
    for (int i = 0; i < 4; i++)
      if (v[i][0] && strcmp(js_str(l, k[i], ""), v[i])) {
        cJSON_DeleteItemFromObjectCaseSensitive(l, k[i]);
        cJSON_AddStringToObject(l, k[i], v[i]);
      }
  }
  char iso[40];
  if (acct_is_nuvio()) {
    double old = js_num(s, "timeOffset", 0);
    int same = !strcmp(vid ? vid : "", js_str(s, "video_id", ""));
    int identityChanged = nm_progress_playback(s, id, vid ? vid : "", season, episode);
    if (to > 0 && (!same || identityChanged || old != to || js_num(s, "duration", 0) != dur)) {
      nv_stamp(l, NM_PROGRESS_EDIT, 1);
      int movie = !strcmp(js_str(l, "type", ""), "movie");
      if (movie || dur <= 0 || to < dur * 0.9)
        nm_status_activity(l, js_num(l, NM_PROGRESS_EDIT, 0), movie && dur > 0 && to >= dur * 0.9);
    } else if (to <= 0 && same && old > 0)
      nv_stamp(l, NM_PROGRESS_EDIT, 0);
    else if (!same)
      cJSON_DeleteItemFromObjectCaseSensitive(l, NM_PROGRESS_EDIT);
    nm_ms_iso(nm_now_ms(), iso, sizeof iso);
  } else
    now_iso(iso, sizeof iso);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
  cJSON_AddNumberToObject(s, "timeOffset", to);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "duration");
  cJSON_AddNumberToObject(s, "duration", dur);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "video_id");
  cJSON_AddStringToObject(s, "video_id", vid ? vid : "");
  cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
  cJSON_AddStringToObject(s, "lastWatched", iso);
  if (to > 0)
    history_show(id);
  cJSON *dismissed = store_node("cwDismissed");
  if (to > 0 && cJSON_GetObjectItemCaseSensitive(dismissed, id)) {
    cJSON_DeleteItemFromObjectCaseSensitive(dismissed, id);
    store_set_node("cwDismissed", dismissed);
  }
  /* kept here every time; sent to the account at most once a minute, and at a pause, the close and the end
     (the sync picks up anything that did not go) */
  int push = force || strcmp(progId, id) || SDL_GetTicks() - progPushT >= 60000;
  if (push) {
    copy_str(progId, sizeof progId, id);
    progPushT = SDL_GetTicks();
  }
  lib_store(l, push);
}

/* the watched bitfield (stremio-core's format): "<anchor video id>:<anchor index+1>:<base64(zlib(bits))>" */
static int ordered_ids(const cJSON *videos, char ids[][80], int max) {
  const cJSON *ord[1024];
  int n = sb_ordered_videos(videos, ord, max);
  for (int i = 0; i < n; i++)
    copy_str(ids[i], 80, js_str(ord[i], "id", ""));
  return n;
}
static void b64enc(const unsigned char *in, int n, char *out) {
  static const char *A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  int o = 0;
  for (int i = 0; i < n; i += 3) {
    unsigned v = (in[i] << 16) | (i + 1 < n ? in[i + 1] << 8 : 0) | (i + 2 < n ? in[i + 2] : 0);
    out[o++] = A[(v >> 18) & 63];
    out[o++] = A[(v >> 12) & 63];
    out[o++] = i + 1 < n ? A[(v >> 6) & 63] : '=';
    out[o++] = i + 2 < n ? A[v & 63] : '=';
  }
  out[o] = 0;
}
void lib_ep_watched_map(const cJSON *lit, const cJSON *videos, int *flags) {
  sb_watched_map(lit, videos, flags);
  const cJSON *s = js_obj(lit, "state"), *v;
  if (!js_arr(s, NV_LOCAL_WATCHED))
    return;
  int i = 0;
  cJSON_ArrayForEach(v, videos) {
    if (!flags[i] && nv_local_watched_entry(s, js_str(v, "id", "")))
      flags[i] = 1;
    i++;
  }
}
static void ep_encode(cJSON *s, const cJSON *videos, const int *flags) {
  static char ids[1024][80];
  int nid = ordered_ids(videos, ids, 1024);
  unsigned char bytes[128] = { 0 };
  int last = -1;
  for (int i = 0; i < nid; i++) {
    int k = 0;
    const cJSON *v;
    int on = 0;
    cJSON_ArrayForEach(v, videos) {
      if (!strcmp(js_str(v, "id", ""), ids[i]))
        on = flags[k];
      k++;
    }
    if (on) {
      bytes[i >> 3] |= 1 << (i & 7);
      last = i;
    }
  }
  if (last < 0)
    last = 0;
  int nb = (nid + 7) / 8;
  unsigned char comp[256];
  uLongf cn = sizeof comp;
  compress(comp, &cn, bytes, nb);
  char b64[400];
  b64enc(comp, (int)cn, b64);
  char out[512];
  snprintf(out, sizeof out, "%s:%d:%s", nid ? ids[last] : "undefined", last + 1, b64);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watched");
  cJSON_AddStringToObject(s, "watched", out);
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
}
static void nv_local_watched_add(cJSON *s, const char *id) {
  if (nv_local_watched_entry(s, id))
    return;
  cJSON *marks = cJSON_GetObjectItemCaseSensitive(s, NV_LOCAL_WATCHED);
  if (!cJSON_IsArray(marks)) {
    cJSON_DeleteItemFromObjectCaseSensitive(s, NV_LOCAL_WATCHED);
    marks = cJSON_AddArrayToObject(s, NV_LOCAL_WATCHED);
  }
  cJSON *mark = cJSON_CreateString(id);
  if (!cJSON_AddItemToArray(marks, mark))
    cJSON_Delete(mark);
}
static void nv_local_watched_clear(cJSON *lit, cJSON *s, const char *id) {
  const char *cur = js_str(s, "video_id", "");
  if ((!id || !strcmp(id, cur)) && nv_local_watched_entry(s, cur)) {
    double duration = js_num(s, "duration", 0);
    if (duration > 0 && js_num(s, "timeOffset", 0) > duration * 0.96) {
      cJSON_SetNumberValue(cJSON_GetObjectItemCaseSensitive(s, "timeOffset"), 0);
      cJSON_DeleteItemFromObjectCaseSensitive(lit, NM_PROGRESS_EDIT);
    }
  }
  cJSON *marks = cJSON_GetObjectItemCaseSensitive(s, NV_LOCAL_WATCHED);
  if (id) {
    cJSON_Delete(cJSON_DetachItemViaPointer(marks, nv_local_watched_entry(s, id)));
    if (cJSON_GetArraySize(marks))
      return;
  }
  cJSON_DeleteItemFromObjectCaseSensitive(s, NV_LOCAL_WATCHED);
}
void lib_set_eps_watched(cJSON *lit, const cJSON *videos, const char **epIds, int n, int on) {
  cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
  if (!s)
    return;
  int nuvio = acct_is_nuvio(), localCurrent = 0, keepResume = 0, numberedMarked = 0;
  const char *cur = js_str(s, "video_id", "");
  const char *title = js_str(lit, "_id", "");
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc(nv ? nv : 1, sizeof *flags);
  if (!flags)
    return;
  sb_watched_map(lit, videos, flags);
  int k = 0;
  const cJSON *v;
  if (nuvio) {
    cJSON *ne = cJSON_GetObjectItemCaseSensitive(s, "nvEps");
    if (!cJSON_IsArray(ne)) {
      cJSON_DeleteItemFromObjectCaseSensitive(s, "nvEps");
      ne = cJSON_AddArrayToObject(s, "nvEps");
    }
    /* Nuvio's watched rows come from this list: each episode of the list in hand set to its flag, and the marks of
       episodes this list does not have (an addon's shorter list, a season it leaves out) kept as they were */
    cJSON_ArrayForEach(v, videos) {
      const char *id = js_str(v, "id", "");
      int targeted = 0;
      for (int i = 0; i < n && !targeted; i++)
        targeted = !strcmp(epIds[i], id);
      int seen = targeted ? on : flags[k];
      const cJSON *se = cJSON_GetObjectItemCaseSensitive(v, "season"),
                  *ep = cJSON_GetObjectItemCaseSensitive(v, "episode");
      if (sb_episode_coordinates(se, ep)) {
        char key[24];
        snprintf(key, sizeof key, "%d:%d", se->valueint, ep->valueint);
        int at = -1, i = 0;
        const cJSON *e;
        cJSON_ArrayForEach(e, ne) {
          if (at < 0 && cJSON_IsString(e) && !strcmp(e->valuestring, key))
            at = i;
          i++;
        }
        int add = seen && at < 0 && se->valueint > 0;
        int del = !seen && at >= 0;
        /* A rewatch refreshes watched_at even if the episode was already marked. */
        if (targeted) {
          numberedMarked |= on && se->valueint > 0;
          if (add || del || (on && se->valueint > 0 && n == 1))
            nv_watched_stamp(lit, key, on);
        }
        if (add) /* (a special is never added, as before; one synced in can go) */
          cJSON_AddItemToArray(ne, cJSON_CreateString(key));
        else if (del)
          cJSON_DeleteItemFromArray(ne, at);
      } else if (targeted && on && *id && strcmp(id, title) && js_num(v, "season", -1) != 0) {
        if (!strcmp(cur, id) && !localCurrent) {
          localCurrent = 1;
          keepResume = nv_local_watched_entry(s, id) != NULL;
        }
        nv_local_watched_add(s, id);
      }
      k++;
    }
    cJSON_DeleteItemFromObjectCaseSensitive(s, "watched");
    cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
    if (!on)
      for (int i = 0; i < n; i++)
        nv_local_watched_clear(lit, s, epIds[i]);
  } else {
    cJSON_ArrayForEach(v, videos) {
      const char *id = js_str(v, "id", "");
      for (int i = 0; i < n; i++)
        if (!strcmp(epIds[i], id))
          flags[k] = on;
      k++;
    }
    ep_encode(s, videos, flags);
  }
  if (on) {
    char iso[40];
    now_iso(iso, sizeof iso);
    history_show(title);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
    cJSON_AddStringToObject(s, "lastWatched", iso);
    for (int i = 0; i < n; i++)
      if (!keepResume && !strcmp(epIds[i], cur)) {
        if (nuvio && js_num(s, "timeOffset", 0) > 0) {
          if (localCurrent)
            cJSON_DeleteItemFromObjectCaseSensitive(lit, NM_PROGRESS_EDIT);
          else
            nv_stamp(lit, NM_PROGRESS_EDIT, 0);
        }
        cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
        cJSON_AddNumberToObject(s, "timeOffset", 0);
      }
  }
  free(flags);
  if (numberedMarked) {
    const cJSON *meta = sb_meta_cached(js_str(lit, "type", "series"), js_str(lit, "_id", ""));
    nm_status_activity(lit, nm_now_ms(), sb_series_ended(meta) == 1 && lib_series_watched(lit, videos));
  }
  lib_save(lit);
}
void lib_set_movie_watched(cJSON *lit, int on) {
  cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
  if (!s)
    return;
  if (acct_is_nuvio()) {
    if (on || lib_movie_watched(lit))
      nv_watched_stamp(lit, NM_WATCHED_TITLE, on);
    if (on)
      nm_status_activity(lit, nm_now_ms(), 1);
  }
  if (on) {
    double tw = js_num(s, "timesWatched", 0) + 1;
    char iso[40];
    now_iso(iso, sizeof iso);
    history_show(js_str(lit, "_id", ""));
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
    cJSON_AddNumberToObject(s, "timesWatched", tw);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "lastWatched");
    cJSON_AddStringToObject(s, "lastWatched", iso);
    if (acct_is_nuvio() && js_num(s, "timeOffset", 0) > 0)
      nv_stamp(lit, NM_PROGRESS_EDIT, 0);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timeOffset");
    cJSON_AddNumberToObject(s, "timeOffset", 0);
  } else {
    cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
    cJSON_AddNumberToObject(s, "timesWatched", 0);
    cJSON_DeleteItemFromObjectCaseSensitive(s, "flaggedWatched");
    cJSON_AddNumberToObject(s, "flaggedWatched", 0);
  }
  cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
  lib_save(lit);
}
int lib_movie_watched(const cJSON *l) {
  const cJSON *s = js_obj(l, "state");
  if (!s)
    return 0;
  if (js_num(s, "timesWatched", 0) > 0)
    return 1;
  const cJSON *we = js_arr(s, "watchedEpisodes"), *e;
  const char *id = js_str(l, "_id", "");
  if (we)
    cJSON_ArrayForEach(e, we)
      if (cJSON_IsString(e) && !strcmp(e->valuestring, id))
        return 1;
  return 0;
}
/* an episode that counts for "seen them all": a real season's, not out later (a future date or TBA; one with no date
   counts, as the title page shows it playable). The same rule for the check and for marking a series watched, so the
   two always agree */
static int ep_aired(const cJSON *v) {
  /* a missing season is left out here too (not only season 0): it is not a special, but it does not count for "seen
     them all" either, and that is kept as it was */
  return cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(v, "season")) && !sb_video_special(v) &&
         !sb_video_unreleased(v);
}
int lib_series_watched(const cJSON *l, const cJSON *videos) {
  const cJSON *s = js_obj(l, "state");
  if (!s || (!js_str(s, "watched", "")[0] && !js_arr(s, "watchedEpisodes") &&
             !js_arr(s, NV_LOCAL_WATCHED) && !cJSON_GetArraySize(js_arr(s, "nvEps"))))
    return 0;
  if (!videos || !cJSON_GetArraySize(videos))
    return 0;
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc(nv ? nv : 1, sizeof *flags);
  if (!flags)
    return 0;
  lib_ep_watched_map(l, videos, flags);
  /* every aired episode watched. (A Stremio account's bitfield reaches the first 1024 episodes: a longer series is never
     "seen them all" there, as before; nothing is left uncounted to say otherwise) */
  int k = 0, n = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    if (ep_aired(v)) {
      n++;
      if (!flags[k]) {
        n = 0;
        break;
      }
    }
    k++;
  }
  free(flags);
  return n > 0;
}
/* the Watched button's side: every aired episode the account can keep marked is marked. A Stremio account's bitfield
   reaches the first 1024 episodes (in order), so on a longer series this is true once those are, and the button then
   offers to unmark them; the badge (lib_series_watched) still never calls such a series seen */
int lib_series_marked_all(const cJSON *l, const cJSON *videos) {
  if (acct_is_nuvio() || cJSON_GetArraySize(videos) <= 1024)
    return lib_series_watched(l, videos);
  const cJSON *s = js_obj(l, "state");
  if (!s)
    return 0;
  int nv = cJSON_GetArraySize(videos);
  int *flags = calloc((size_t)nv, sizeof *flags);
  const cJSON **vp = malloc(sizeof *vp * (size_t)nv);
  static const cJSON *ord[1024];
  if (!flags || !vp) {
    free(flags);
    free(vp);
    return 0;
  }
  lib_ep_watched_map(l, videos, flags);
  int k = 0, n = 0;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) vp[k++] = v;
  int no = sb_ordered_videos(videos, ord, 1024);
  for (int i = 0; i < no; i++) {
    if (!ep_aired(ord[i]))
      continue;
    int at = -1;
    for (int j = 0; j < nv && at < 0; j++)
      if (vp[j] == ord[i])
        at = j;
    if (at < 0)
      continue;
    n++;
    if (!flags[at]) {
      n = 0;
      break;
    }
  }
  free(vp);
  free(flags);
  return n > 0;
}
/* the badge is asked for every card in every frame and a series' answer decodes its bitfield against every episode:
   it is kept per title until the library or the metadata cache moves (a series: also each minute, it counts only
   the episodes aired by now). A hit touches the metadata as the lookup did, so the titles on screen stay cached. */
typedef struct {
  char id[64];
  unsigned char series, on, caught;
  unsigned lv, mv;
  long mn;
  int slot;
} WMemo;
static WMemo wMemo[256];
/* has the series ended? 1 yes, 0 still going, -1 can't tell. An announced episode (a future date or TBA) means it
   goes on; else the addon's "status" (Cinemeta: Continuing / Ended; Kitsu: current / finished); else releaseInfo's
   range ("2022-" still going, "2008-2013" over). A bare year says nothing. */
int sb_series_ended(const cJSON *meta) {
  if (!meta)
    return -1;
  const cJSON *v;
  int tba = 0;
  cJSON_ArrayForEach(v, js_arr(meta, "videos")) {
    /* a missing season is skipped as well as season 0 (kept as it was; see ep_aired) */
    if (!cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(v, "season")) || sb_video_special(v) ||
        !sb_video_unreleased(v))
      continue;
    time_t at;
    if (!sb_video_is_tba(v) || (sb_video_release_at(v, &at) && at > time(NULL)))
      return 0; /* an episode with a date still to come (also one still named TBA) */
    tba = 1; /* a TBA placeholder: weaker than the addon's own "Ended" (they linger), stronger than a year range */
  }
  static const char *END[] = { "ended", "canceled", "cancelled", "finished", "concluded", "completed" },
                    *ON[] = { "continuing", "returning series", "returning", "in production", "planned", "pilot",
                              "upcoming",   "current",          "airing",    "ongoing",       "releasing" };
  const char *st = js_str(meta, "status", "");
  for (size_t i = 0; i < sizeof END / sizeof *END; i++)
    if (!strcasecmp(st, END[i]))
      return 1;
  for (size_t i = 0; i < sizeof ON / sizeof *ON; i++)
    if (!strcasecmp(st, ON[i]))
      return 0;
  if (tba)
    return 0;
  const char *r = js_str(meta, "releaseInfo", "");
  while (*r == ' ')
    r++;
  for (int i = 0; i < 4; i++)
    if (r[i] < '0' || r[i] > '9')
      return -1;
  r += 4;
  while (*r == ' ')
    r++;
  if (*r == '-')
    r++;
  else if (!strncmp(r, "\xe2\x80\x93", 3) || !strncmp(r, "\xe2\x80\x94", 3))
    r += 3; /* an en or em dash */
  else
    return -1;
  while (*r == ' ')
    r++;
  if (!*r)
    return 0;
  return r[0] >= '0' && r[0] <= '9' && r[1] >= '0' && r[1] <= '9' && r[2] >= '0' && r[2] <= '9' && r[3] >= '0' &&
                 r[3] <= '9'
             ? 1
             : -1;
}
/* a series' last answer given from its episode list, by title: its own table (the memo's slots are shared by every
   card), 16 places looked at per title; when all are taken the oldest-hashed one is reused */
typedef struct {
  char id[64];
  unsigned stamp; /* the library item's _mtime, hashed: a change to that title (or another profile's copy) ends it */
  unsigned char on, caught;
  long long nextAir; /* the next episode's release (0: none known): past it, the kept answer no longer holds */
} SKeep;
static SKeep sKeep[2048];
/* what the watched answer rests on, hashed: the item's _mtime and its watched marks (a Nuvio sync changes "nvEps"
   without the _mtime) */
static unsigned stamp_str(unsigned h, const char *p) {
  for (; p && *p; p++)
    h = (h ^ (unsigned char)*p) * 16777619u;
  return (h ^ 0xff) * 16777619u;
}
static unsigned lib_stamp(const cJSON *l) {
  const cJSON *m = cJSON_GetObjectItemCaseSensitive(l, "_mtime"), *s = js_obj(l, "state"), *e;
  char b[64];
  if (cJSON_IsNumber(m))
    snprintf(b, sizeof b, "%.0f", m->valuedouble);
  else
    snprintf(b, sizeof b, "%s", cJSON_IsString(m) && m->valuestring ? m->valuestring : "");
  unsigned h = stamp_str(2166136261u, b);
  h = stamp_str(h, js_str(s, "watched", ""));
  cJSON_ArrayForEach(e, js_arr(s, "nvEps"))
    h = stamp_str(h, cJSON_IsString(e) ? e->valuestring : "");
  cJSON_ArrayForEach(e, js_arr(s, "watchedEpisodes"))
    h = stamp_str(h, cJSON_IsString(e) ? e->valuestring : "");
  cJSON_ArrayForEach(e, js_arr(s, NV_LOCAL_WATCHED))
    h = stamp_str(h, cJSON_IsString(e) ? e->valuestring : "");
  snprintf(b, sizeof b, "%.0f|%.0f", js_num(s, "timesWatched", 0), js_num(s, "flaggedWatched", 0));
  h = stamp_str(h, b);
  return h ? h : 1;
}
static SKeep *skeep_at(const char *id) {
  unsigned h = 2166136261u;
  for (const char *p = id; *p; p++)
    h = (h ^ (unsigned char)*p) * 16777619u;
  for (int k = 0; k < 16; k++) {
    SKeep *e = &sKeep[(h + k) & 2047];
    if (!e->id[0] || !strcmp(e->id, id))
      return e;
  }
  return &sKeep[h & 2047];
}
static WMemo *lib_item_memo(const Item *it, const cJSON *l) { /* l: its library item when at hand, else looked up */
  int series = !strcmp(it->type, "series");
  long mn = series ? (long)(time(NULL) / 60) : 0;
  unsigned h = 2166136261u;
  for (const char *p = it->id; *p; p++)
    h = (h ^ (unsigned char)*p) * 16777619u;
  WMemo *w = NULL;
  for (int k = 0; k < 8; k++) {
    WMemo *e = &wMemo[(h + k) & 255];
    if (!e->id[0] || (!strcmp(e->id, it->id) && e->series == series)) {
      w = e;
      break;
    }
  }
  if (!w)
    w = &wMemo[h & 255];
  if (w->id[0] && w->lv == libVer && w->mv == metaVer && w->mn == mn && !strcmp(w->id, it->id) && w->series == series) {
    if (w->slot >= 0)
      metaMem[w->slot].use = ++metaUse;
    return w;
  }
  if (!l)
    l = lib_get(it->id);
  int on = 0, caught = 0, slot = -1;
  SKeep *kp = series ? skeep_at(it->id) : NULL;
  if (l && kp && !strcmp(kp->id, it->id) && kp->stamp == lib_stamp(l) && meta_slot("series", it->id) < 0 &&
      (!kp->nextAir || (long long)time(NULL) < kp->nextAir)) {
    /* its episode list left memory, the library did not move: the last answer stands (a list gone says nothing about
       what was watched) */
    copy_str(w->id, sizeof w->id, it->id);
    w->series = 1;
    w->on = kp->on;
    w->caught = kp->caught;
    w->lv = libVer;
    w->mv = metaVer;
    w->mn = -1; /* (never a memo hit: each ask looks at the kept answer again, its next episode may just have aired) */
    w->slot = -1;
    return w;
  }
  long long nextAir = 0;
  if (l) {
    if (series) {
      slot = meta_slot("series", it->id);
      const cJSON *m = slot >= 0 ? metaMem[slot].meta : NULL;
      /* the next episode to air, read BEFORE the check with one clock: one airing in between counts in both (then the
         kept answer is looked at again at once). Specials count for nothing; a TBA with a date counts, as in the
         ended check */
      time_t now0 = time(NULL);
      const cJSON *v;
      cJSON_ArrayForEach(v, js_arr(m, "videos")) {
        time_t at;
        /* js_num with 0: a missing season is skipped here as well as season 0 (not sb_video_special on purpose) */
        if (js_num(v, "season", 0) && sb_video_release_at(v, &at) && at > now0 &&
            (!nextAir || (long long)at < nextAir))
          nextAir = (long long)at;
      }
      if (lib_series_watched(l, js_arr(m, "videos"))) {
        on = sb_series_ended(m) == 1; /* a show still going (or one we can't tell) is never "watched" */
        caught = !on;
      }
    } else
      on = lib_movie_watched(l);
  }
  copy_str(w->id, sizeof w->id, it->id);
  w->series = (unsigned char)series;
  w->on = (unsigned char)on;
  w->caught = (unsigned char)caught;
  if (kp && slot >= 0) { /* answered from the list: kept for when it leaves memory */
    copy_str(kp->id, sizeof kp->id, it->id);
    kp->stamp = lib_stamp(l);
    kp->on = (unsigned char)on;
    kp->caught = (unsigned char)caught;
    kp->nextAir = nextAir;
  }
  w->lv = libVer;
  w->mv = metaVer;
  w->mn = mn;
  w->slot = slot;
  return w;
}
int lib_item_watched(const Item *it) {
  return lib_item_memo(it, NULL)->on;
}
int lib_item_caught_up(const Item *it) {
  return lib_item_memo(it, NULL)->caught;
}
int lib_standing(const cJSON *l, const Item *it, CwInfo *place) {
  const WMemo *w = lib_item_memo(it, l);
  const cJSON *s = js_obj(l, "state");
  double to = js_num(s, "timeOffset", 0), times = js_num(s, "timesWatched", 0);
  int film = !strcmp(it->type, "movie"), out = cw_info_of(l, it, place) ? LIB_PLACE : 0;
  if (w->on || (film && saved_done(l))) /* (a film left in its credits was seen, marked or not) */
    return out | LIB_WATCHED;
  if (w->caught)
    return out | LIB_CAUGHT_UP;
  int marked = !film && episodes_marked(s);
  if (!film && acct_is_nuvio() && times > 0 && !marked && !(to > 0))
    return out | LIB_WATCHED; /* the phone's mark on the show as a whole */
  return to > 0 || marked || (!film && times > 0) ? out | LIB_BEGUN : out;
}
/* a series' "Mark as watched" / "unwatched": every episode that has aired (not the specials) */
void lib_set_series_aired(cJSON *lit, const cJSON *videos, int on) {
  int nv = cJSON_GetArraySize(videos), n = 0;
  const char **ids = nv ? malloc(sizeof *ids * (size_t)nv) : NULL;
  if (nv && !ids)
    return;
  int clearTitle = 0, clearLocal = 0;
  if (!on) { /* unwatched: an older whole-title mark (a phone's Watched once set it as for a film) goes too */
    cJSON *s = cJSON_GetObjectItemCaseSensitive(lit, "state");
    if (s) {
      clearTitle = acct_is_nuvio() && js_num(s, "timesWatched", 0) > 0;
      if (clearTitle)
        nv_watched_stamp(lit, NM_WATCHED_TITLE, 0);
      clearLocal = acct_is_nuvio() && js_arr(s, NV_LOCAL_WATCHED);
      if (clearLocal)
        nv_local_watched_clear(lit, s, NULL);
      cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
      cJSON_AddNumberToObject(s, "timesWatched", 0);
      cJSON_DeleteItemFromObjectCaseSensitive(s, "flaggedWatched");
      cJSON_AddNumberToObject(s, "flaggedWatched", 0);
    }
  }
  /* a Stremio account keeps marks for the first 1024 episodes (in order) only: the rest are left alone (marking one
     would also drop its resume point for a mark that is never saved) */
  static const cJSON *ord[1024];
  int no = !acct_is_nuvio() && nv > 1024 ? sb_ordered_videos(videos, ord, 1024) : -1;
  const cJSON *v;
  cJSON_ArrayForEach(v, videos) {
    /* a missing season is skipped as well as season 0 (not sb_video_special on purpose) */
    if (!js_num(v, "season", 0))
      continue;
    if (on && !ep_aired(v))
      continue;
    int in = no < 0;
    for (int i = 0; i < no && !in; i++)
      in = ord[i] == v;
    if (in)
      ids[n++] = js_str(v, "id", "");
  }
  if (n)
    lib_set_eps_watched(lit, videos, ids, n, on);
  else if (clearTitle || clearLocal)
    lib_save(lit);
  free(ids);
}
static int lib_watched_is_episode(const Item *it) {
  if (acct_is_nuvio() && !strcmp(it->type, "anime"))
    return it->videoId[0] && strcmp(it->videoId, it->id);
  return !strcmp(it->type, "series") && strchr(it->videoId, ':');
}

int lib_is_marked_watched(const Item *it) {
  cJSON *l = lib_get(it->id);
  if (!l)
    return 0;
  if (lib_watched_is_episode(it)) {
    if (nv_local_watched_entry(js_obj(l, "state"), it->videoId))
      return 1;
    cJSON *m = sb_meta_cached(it->type, it->id);
    const cJSON *videos = js_arr(m, "videos");
    if (!videos)
      return 0;
    int nv = cJSON_GetArraySize(videos);
    int *flags = calloc(nv ? nv : 1, sizeof *flags);
    if (!flags)
      return 0;
    lib_ep_watched_map(l, videos, flags);
    int k = 0;
    const cJSON *v;
    cJSON_ArrayForEach(v, videos) {
      if (!strcmp(js_str(v, "id", ""), it->videoId)) {
        int on = flags[k];
        free(flags);
        return on;
      }
      k++;
    }
    free(flags);
    return 0;
  }
  return lib_movie_watched(l);
}
void lib_toggle_watched(const Item *it, const cJSON *videos) {
  cJSON *l = lib_get(it->id);
  if (!l)
    l = lib_new_item(it);
  int on = !lib_is_marked_watched(it);
  if (lib_watched_is_episode(it)) {
    const char *ids[1] = { it->videoId };
    if (videos || (!on && nv_local_watched_entry(js_obj(l, "state"), it->videoId)))
      lib_set_eps_watched(l, videos, ids, 1, on);
  } else
    lib_set_movie_watched(l, on);
}

/* the series' episode list from the memory or the disk copy of its metadata (any age); *own = what to free */
static const cJSON *videos_cached(const char *id, cJSON **own) {
  *own = NULL;
  cJSON *m = sb_meta_cached("series", id);
  if (m)
    return js_arr(m, "videos");
  char ck[128];
  snprintf(ck, sizeof ck, "meta:series_%s", id);
  size_t cl;
  unsigned char *t = cache_read(ck, 0, &cl);
  if (!t)
    return NULL;
  *own = cJSON_Parse((const char *)t);
  free(t);
  const cJSON *mo = js_obj(*own, "meta");
  return js_arr(mo ? mo : *own, "videos");
}
/* one-time fixes for items older builds wrote: the private watched list goes into the shared bitfield, and
   removed:false + temp:true (which every app shows in the Library) becomes the official removed:true + temp:true */
static int lib_migrate_legacy(void) {
  cJSON *lib = lib_arr(), *it;
  int ch = 0;
  cJSON_ArrayForEach(it, lib) {
    cJSON *s = cJSON_GetObjectItemCaseSensitive(it, "state");
    if (cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(it, "removed")) &&
        cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(it, "temp"))) {
      set_bool(it, "removed", 1);
      lib_save(it);
      ch = 1;
    }
    const cJSON *we = js_arr(s, "watchedEpisodes");
    if (!we || !cJSON_GetArraySize(we))
      continue;
    const char *id = js_str(it, "_id", "");
    if (!strcmp(js_str(it, "type", ""), "series")) {
      cJSON *own;
      const cJSON *vids = videos_cached(id, &own);
      int n = cJSON_GetArraySize(vids);
      if (!vids || !n) {
        cJSON_Delete(own);
        continue;
      }
      int *flags = calloc(n ? n : 1, sizeof *flags);
      if (!flags) {
        cJSON_Delete(own);
        continue;
      }
      lib_ep_watched_map(it, vids, flags);
      ep_encode(s, vids, flags);
      free(flags);
      cJSON_Delete(own);
    } else {
      int mine = 0;
      const cJSON *e;
      cJSON_ArrayForEach(e, we)
        if (cJSON_IsString(e) && !strcmp(e->valuestring, id))
          mine = 1;
      if (mine && !(js_num(s, "timesWatched", 0) > 0)) {
        cJSON_DeleteItemFromObjectCaseSensitive(s, "timesWatched");
        cJSON_AddNumberToObject(s, "timesWatched", 1);
      }
    }
    cJSON_DeleteItemFromObjectCaseSensitive(s, "watchedEpisodes");
    lib_save(it);
    ch = 1;
  }
  return ch;
}
unsigned sb_lib_sync_age(void) {
  if (acct_is_nuvio())
    return nv_lib_sync_age();
  return libSyncT ? SDL_GetTicks() - libSyncT : 0xffffffffu;
}

/* two-way sync with the account, newest _mtime wins */
typedef struct {
  void (*cb)(int, void *);
  void *ud;
  int changed, gen;
  char ids[500][64];
  int nwant, at;
} PullReq;
static void pull_next(PullReq *r);
static void on_pull_get(int st, const unsigned char *b, size_t n, void *ud) {
  PullReq *r = ud;
  if (r->gen != acctGen) {
    if (r->cb)
      r->cb(0, r->ud);
    free(r);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *items = js_arr(j, "result"), *it;
  if (items)
    cJSON_ArrayForEach(it, items) {
      const char *id = js_str(it, "_id", NULL);
      if (id) {
        cJSON_DeleteItemFromObjectCaseSensitive(lib_arr(), id);
        cJSON_AddItemToObject(lib_arr(), id, cJSON_Duplicate(it, 1));
        r->changed = 1;
      }
    }
  net_json_free(j);
  pull_next(r);
}
static void pull_next(PullReq *r) {
  if (r->at >= r->nwant) {
    if (lib_migrate_legacy())
      r->changed = 1;
    if (r->changed) {
      libVer++;
      store_set_node("lib", store_node("lib"));
      store_flush();
    }
    libSyncing = 0;
    if (r->cb)
      r->cb(r->changed, r->ud);
    free(r);
    return;
  }
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", sb_auth_key());
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON *ids = cJSON_CreateArray();
  for (int k = 0; k < 100 && r->at < r->nwant; k++, r->at++)
    cJSON_AddItemToArray(ids, cJSON_CreateString(r->ids[r->at]));
  cJSON_AddItemToObject(o, "ids", ids);
  cJSON_AddBoolToObject(o, "all", 0);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  net_post_json(STREMIO_API "/api/datastoreGet", body, on_pull_get, r);
  free(body);
}
static void on_pull_meta(int st, const unsigned char *b, size_t n, void *ud) {
  PullReq *r = ud;
  if (r->gen != acctGen) {
    if (r->cb)
      r->cb(0, r->ud);
    free(r);
    return;
  }
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *rows = js_arr(j, "result");
  if (!rows) {
    net_json_free(j);
    libSyncing = 0;
    int ch = lib_migrate_legacy();
    if (r->cb)
      r->cb(ch, r->ud);
    free(r);
    return;
  }
  cJSON *lib = lib_arr();
  const cJSON *row;
  cJSON *remote = cJSON_CreateObject();
  /* what the account has newer than us */
  typedef struct {
    char id[64];
    double mt;
  } Want;
  static Want wants[2000];
  int nw = 0;
  cJSON_ArrayForEach(row, rows) {
    if (!cJSON_IsArray(row) || cJSON_GetArraySize(row) < 2)
      continue;
    const char *id = cJSON_GetArrayItem(row, 0)->valuestring;
    double mt = tms(cJSON_GetArrayItem(row, 1));
    if (!id)
      continue;
    cJSON_AddNumberToObject(remote, id, mt);
    cJSON *loc = cJSON_GetObjectItemCaseSensitive(lib, id);
    if ((!loc || tms(cJSON_GetObjectItemCaseSensitive(loc, "_mtime")) < mt) && nw < 2000) {
      copy_str(wants[nw].id, 64, id);
      wants[nw].mt = mt;
      nw++;
    }
  }
  /* what we have newer than the account (or it never saw) */
  cJSON *push = cJSON_CreateArray();
  int np = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, lib) {
    const char *id = js_str(it, "_id", NULL);
    if (!id || !strcmp(js_str(it, "type", ""), "other"))
      continue;
    const cJSON *rm = cJSON_GetObjectItemCaseSensitive(remote, id);
    int go = rm ? tms(cJSON_GetObjectItemCaseSensitive(it, "_mtime")) > rm->valuedouble
                : (!js_bool(it, "removed", 0) || js_bool(it, "temp", 0));
    if (go && np < 100) {
      cJSON_AddItemToArray(push, cJSON_Duplicate(it, 1));
      np++;
    }
  }
  if (np) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddStringToObject(o, "authKey", sb_auth_key());
    cJSON_AddStringToObject(o, "collection", "libraryItem");
    cJSON_AddItemToObject(o, "changes", push);
    char *body = cJSON_PrintUnformatted(o);
    cJSON_Delete(o);
    net_post_json(STREMIO_API "/api/datastorePut", body, NULL, NULL);
    free(body);
  } else
    cJSON_Delete(push);
  cJSON_Delete(remote);
  /* newest first, at most 500 */
  for (int i = 1; i < nw; i++) {
    Want w = wants[i];
    int k = i - 1;
    while (k >= 0 && wants[k].mt < w.mt) {
      wants[k + 1] = wants[k];
      k--;
    }
    wants[k + 1] = w;
  }
  r->nwant = nw > 500 ? 500 : nw;
  for (int i = 0; i < r->nwant; i++)
    copy_str(r->ids[i], 64, wants[i].id);
  r->at = 0;
  net_json_free(j);
  pull_next(r);
}
void sb_pull_library(void (*cb)(int, void *), void *ud) {
  if (acct_is_nuvio()) {
    nv_sync_library(cb, ud);
    return;
  }
  const char *ak = sb_auth_key();
  if (!ak || libSyncing || sp_local_only()) { /* (a local profile has nothing to pull and nothing to give) */
    if (cb)
      cb(0, ud);
    return;
  }
  libSyncing = 1;
  libSyncT = SDL_GetTicks();
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", ak);
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  PullReq *r = calloc(1, sizeof *r);
  r->cb = cb;
  r->ud = ud;
  r->gen = acctGen;
  net_post_json(STREMIO_API "/api/datastoreMeta", body, on_pull_meta, r);
  free(body);
}
void sb_account_moved(void) {
  streams_scope_moved();
  acctGen++;
  libSyncing = 0;
}

/* ---- streams ------------------------------------------------------------------------------- */
/* the subtitles stream objects carried (stream.subtitles), by the stream's address: the player asks for them */
typedef struct {
  unsigned long long h;
  SubEntry *subs;
  int n;
  unsigned scope;
} StreamSubs;
static StreamSubs ssubs[128];
static int ssubsAt;
static unsigned long long str_hash(const char *s) {
  unsigned long long h = 1469598103934665603ULL;
  for (; s && *s; s++)
    h = (h ^ (unsigned char)*s) * 1099511628211ULL;
  return h;
}
static void stream_subs_keep(const char *key, const cJSON *arr, const char *addon) {
  int n = cJSON_GetArraySize(arr);
  if (!key[0] || n <= 0)
    return;
  if (n > 40)
    n = 40;
  unsigned long long h = str_hash(key);
  StreamSubs *e = NULL;
  for (int i = 0; i < 128; i++)
    if (ssubs[i].h == h)
      e = &ssubs[i];
  if (!e) {
    e = &ssubs[ssubsAt];
    ssubsAt = (ssubsAt + 1) % 128;
  }
  free(e->subs);
  e->h = h;
  e->scope = store_stream_scope();
  e->subs = calloc(n, sizeof *e->subs);
  e->n = 0;
  if (!e->subs)
    return;
  const cJSON *x;
  cJSON_ArrayForEach(x, arr) {
    if (e->n >= n)
      break;
    const char *u = js_str(x, "url", NULL);
    if (!u || !*u)
      continue;
    SubEntry *o = &e->subs[e->n++];
    copy_str(o->url, sizeof o->url, u);
    copy_str(o->lang, sizeof o->lang, js_str(x, "lang", "und"));
    copy_str(o->label, sizeof o->label, js_str(x, "label", ""));
    copy_str(o->addon, sizeof o->addon, addon);
    o->from = SUB_STREAM;
    o->n = e->n;
  }
}
int sb_stream_subs(const Stream *s, SubEntry **out) {
  *out = NULL;
  unsigned long long h = str_hash(s->url[0] ? s->url : s->ext);
  for (int i = 0; i < 128; i++)
    if (ssubs[i].h == h && ssubs[i].n && ssubs[i].scope == store_stream_scope()) {
      *out = malloc(ssubs[i].n * sizeof **out);
      if (!*out)
        return 0;
      memcpy(*out, ssubs[i].subs, ssubs[i].n * sizeof **out);
      return ssubs[i].n;
    }
  return 0;
}
static void hdr_lines(const cJSON *o, char *out, size_t cap) { /* {"User-Agent": "x"} -> "User-Agent: x\n" */
  out[0] = 0;
  size_t l = 0;
  const cJSON *h;
  if (cJSON_IsObject(o))
    cJSON_ArrayForEach(h, o) {
      if (!cJSON_IsString(h) || !h->string || strpbrk(h->string, "\r\n:") || strpbrk(h->valuestring, "\r\n"))
        continue; /* no header smuggling */
      int k = snprintf(out + l, cap - l, "%s: %s\n", h->string, h->valuestring);
      if (k < 0 || (size_t)k >= cap - l) {
        out[l] = 0;
        break;
      }
      l += (size_t)k;
    }
}
/* a magnet link as the engine's address: its hash and trackers */
static int magnet_url(const char *m, char *out, size_t cap) {
  const char *x = strstr(m, "xt=urn:btih:");
  if (!x)
    return 0;
  x += 12;
  int n = 0;
  while (n < 40 && ((x[n] >= '0' && x[n] <= '9') || (x[n] >= 'a' && x[n] <= 'f') || (x[n] >= 'A' && x[n] <= 'F')))
    n++;
  if (n != 40)
    return 0;
  int o = snprintf(out, cap, "p2p://%.40s/?", x), nt = 0;
  for (const char *t = strstr(m, "tr="); t && nt < 12; t = strstr(t + 3, "tr=")) {
    if (t[-1] != '&' && t[-1] != '?')
      continue;
    size_t l = strcspn(t + 3, "&");
    if (o + l + 5 < cap) {
      o += snprintf(out + o, cap - o, "%str=%.*s", nt ? "&" : "", (int)l, t + 3);
      nt++;
    }
  }
  return 1;
}
/* one stream object as the app keeps it; 0 when it has nothing to play or open */
static int stream_parse(Stream *o, const cJSON *s, const char *addon, int keepSubs) {
  memset(o, 0, sizeof *o);
  if (!cJSON_IsObject(s))
    return 0;
  const cJSON *fileIdx = cJSON_GetObjectItemCaseSensitive(s, "fileIdx");
  int file = cJSON_IsNumber(fileIdx) && fileIdx->valueint >= 0 && fileIdx->valuedouble == fileIdx->valueint
                 ? fileIdx->valueint : -1;
  const char *url = js_str(s, "url", NULL), *yt = js_str(s, "ytId", NULL), *ih = js_str(s, "infoHash", NULL),
             *ext = js_str(s, "externalUrl", NULL);
  if (url && !strncmp(url, "magnet:", 7)) {
    if (!magnet_url(url, o->url, sizeof o->url))
      return 0;
    o->p2p = 1;
  } else if (url && *url) {
    if (strlen(url) >= sizeof o->url) {
      fprintf(stderr, "[streams] a %u-byte address is too long to keep, left out\n", (unsigned)strlen(url));
      return 0;
    }
    copy_str(o->url, sizeof o->url, url);
  } /* cut short it would only ever 404 */
  else if (yt && *yt)
    snprintf(o->url, sizeof o->url, "ytid:%s", yt); /* played through the trailers' YouTube path */
  else if (ih && *ih) {
    if (strlen(ih) != 40 || strspn(ih, "0123456789abcdefABCDEF") != 40 ||
        (cJSON_IsNumber(fileIdx) && file < 0 && fileIdx->valuedouble != -1))
      return 0;
    size_t o2 = file >= 0 ? (size_t)snprintf(o->url, sizeof o->url, "p2p://%s/%d?", ih, file)
                          : (size_t)snprintf(o->url, sizeof o->url, "p2p://%s/?", ih);
    const cJSON *src = js_arr(s, "sources"), *t;
    int nt = 0;
    if (src)
      cJSON_ArrayForEach(t, src) {
        if (nt >= 12 || !cJSON_IsString(t))
          continue;
        if (!strncmp(t->valuestring, "tracker:", 8)) {
          char e[512];
          if (!urlenc(t->valuestring + 8, e, sizeof e) || o2 + strlen(e) + 5 > sizeof o->url)
            continue; /* don't truncate a tracker or lose a later one that would fit */
          o2 += (size_t)snprintf(o->url + o2, sizeof o->url - o2, "%str=%s", nt ? "&" : "", e);
          nt++;
        }
      }
    o->p2p = 1;
  } else if (ext && *ext)
    copy_str(o->ext, sizeof o->ext, ext); /* a web page (or a stremio:// link): another device opens it */
  else
    return 0;
  o->p2p = sb_playback_p2p(o);
  /* Drop blocked entries before they occupy a place in the 40-row
     display window. This also applies when re-parsing a warm reply. */
  if (o->p2p && sb_debrid_only())
    return 0;
  copy_str(o->addon, sizeof o->addon, addon);
  addon_stream_labels(s, o);
  if (ih && strlen(ih) == 40 && strspn(ih, "0123456789abcdefABCDEF") == 40 && file >= 0)
    snprintf(o->releaseFile, sizeof o->releaseFile, "%s/%d", ih, file);
  const cJSON *bh = js_obj(s, "behaviorHints");
  const cJSON *data = js_obj(s, "streamData");
  const cJSON *cached = cJSON_GetObjectItemCaseSensitive(bh, "cached");
  if (!cJSON_IsBool(cached))
    cached = cJSON_GetObjectItemCaseSensitive(js_obj(data, "service"), "cached");
  if (sb_stream_is_debrid_link(o)) {
    if (cJSON_IsBool(cached)) {
      o->cache = cJSON_IsTrue(cached) ? STREAM_CACHE_READY : STREAM_CACHE_PENDING;
      o->debridVerified = 1;
    } else
      o->cache = best_stream_cache(o, NULL, 0);
  }
  copy_str(o->binge, sizeof o->binge, js_str(bh, "bingeGroup", ""));
  o->notWeb = js_bool(bh, "notWebReady", 0);
  o->size = sane_size(js_numstr(bh, "videoSize", 0));
  copy_str(o->hash, sizeof o->hash, js_str(bh, "videoHash", ""));
  const cJSON *ph = js_obj(bh, "proxyHeaders");
  if (sb_stream_is_debrid_link(o)) {
    hdr_lines(js_obj(ph, "request"), o->hdrs, sizeof o->hdrs);
    hdr_lines(js_obj(ph, "response"), o->rhdrs, sizeof o->rhdrs);
  }
  const cJSON *subs = js_arr(s, "subtitles");
  o->nsubs = subs ? cJSON_GetArraySize(subs) : 0;
  if (keepSubs && o->nsubs)
    stream_subs_keep(o->url[0] ? o->url : o->ext, subs, addon);
  return 1;
}
/* an addon saying its rate limit is reached, as a stream entry (ElfHosted's "public rate-limit exceeded") */
static int ci_has(const char *s, const char *w) {
  size_t n = strlen(w);
  for (; *s; s++)
    if (!strncasecmp(s, w, n))
      return 1;
  return 0;
}
int sb_stream_is_limit(const Stream *s) {
  const char *f[] = { s->name, s->title, s->filename };
  for (int i = 0; i < 3; i++)
    if (ci_has(f[i], "rate-limit") || ci_has(f[i], "rate limit") || ci_has(f[i], "too many requests"))
      return 1;
  return 0;
}
typedef struct StreamReq {
  struct StreamReq *next;
  unsigned tok, scope;
  int pending, total, cancelled, count;
  StreamPartCb part;
  StreamDoneCb done;
  StreamAnsCb ans;
  StreamReplyCb reply;
  void *ud;
  cJSON *own;
  int bg;
  char vid[80];
  unsigned ids[ADDONS_MAX];
} StreamReq;
static StreamReq *streamRequests;
/* Preview addons that gave no answer twice running are left out for ten minutes. */
static struct {
  char name[96];
  int fails;
  time_t until;
} deadAd[16];
static int addon_dead(const char *nm) {
  for (int i = 0; i < 16; i++)
    if (!strcmp(deadAd[i].name, nm))
      return deadAd[i].until > time(NULL);
  return 0;
}
static void addon_outcome(const char *nm, int index, int ok) {
  int k = -1;
  for (int i = 0; i < 16 && k < 0; i++)
    if (!strcmp(deadAd[i].name, nm))
      k = i;
  if (k < 0) {
    if (ok)
      return;
    for (int i = 0; i < 16 && k < 0; i++)
      if (!deadAd[i].name[0] || deadAd[i].until < time(NULL) - 3600)
        k = i;
    if (k < 0)
      return;
    memset(&deadAd[k], 0, sizeof deadAd[k]);
    copy_str(deadAd[k].name, sizeof deadAd[k].name, nm);
  }
  if (ok) {
    deadAd[k].fails = 0;
    return;
  }
  if (++deadAd[k].fails >= 2) {
    deadAd[k].fails = 0;
    deadAd[k].until = time(NULL) + 600;
    fprintf(stderr, "[addon] addon %d left out of previews for 10 min (no answer twice)\n", index + 1);
  }
}
typedef struct StreamPart {
  struct StreamPart *next;
  StreamReq *req;
  int idx;
  char name[96];
  unsigned long long addonKey;
  cJSON *warm;
  double started;
  AddonReply reply;
} StreamPart;
static unsigned long long stream_addon_key(const cJSON *addon) {
  const char *url = js_str(addon, "transportUrl", "");
  return url[0] ? str_hash(url) : 0;
}
/* Main thread. One record per transport, including multiple configurations of
   the same addon. Account changes discard them, ordinary addon refreshes do not. */
static AddonHealth activity[ADDONS_MAX];
static unsigned activityNext, activityScope;
static void check_activity_scope(void) {
  if (activityScope != store_scope_serial()) {
    activityScope = store_scope_serial();
    memset(activity, 0, sizeof activity);
    activityNext = 0;
  }
}
static AddonHealth *activity_for(unsigned long long key, int create) {
  check_activity_scope();
  if (!key)
    return NULL;
  for (int i = 0; i < ADDONS_MAX; i++)
    if (activity[i].key == key)
      return &activity[i];
  if (!create)
    return NULL;
  AddonHealth *a = &activity[activityNext++ % ADDONS_MAX];
  *a = (AddonHealth){ .key = key };
  return a;
}
AddonHealth sb_addon_stats(unsigned long long key) {
  const AddonHealth *a = activity_for(key, 0);
  return a ? *a : (AddonHealth){0};
}
int sb_addon_health(StreamAddon *addons, int max) {
  check_activity_scope();
  const cJSON *ad;
  int n = 0;
  cJSON_ArrayForEach(ad, sb_addons_account()) {
    if (n == max)
      break;
    addons[n].key = stream_addon_key(ad);
    copy_str(addons[n].name, sizeof addons[n].name, addon_name(ad));
    n++;
  }
  /* A first manifest can fail before an addon even has an installed name.
     Keep its failure visible without exposing any part of its address. */
  for (int i = 0; i < ADDONS_MAX && n < max; i++) {
    if (activity[i].manifest.last.state < ADDON_INVALID)
      continue;
    int j = 0;
    while (j < n && addons[j].key != activity[i].key)
      j++;
    if (j == n) {
      addons[n].key = activity[i].key;
      snprintf(addons[n].name, sizeof addons[n].name, "%s %d", T("Addon"), n + 1);
      n++;
    }
  }
  return n;
}
static AddonReply record_reply(unsigned long long key, int manifest, int status, int valid, int results,
                               double elapsed) {
  AddonState state = status != 200 ? (!status && net_addon_timed_out() ? ADDON_TIMEOUT : ADDON_FAILED)
                     : !valid ? ADDON_INVALID : !manifest && !results ? ADDON_EMPTY : ADDON_OK;
  AddonReply reply = {state, status, results, elapsed};
  AddonHealth *a = activity_for(key, status >= 0);
  if (a && status >= 0) {
    AddonStats *stats = manifest ? &a->manifest : &a->streams;
    stats->last = reply;
    stats->requests++;
    if (state == ADDON_OK || state == ADDON_EMPTY) {
      stats->succeeded++;
      stats->empty += state == ADDON_EMPTY;
      stats->lastSuccess = time(NULL);
    }
  }
  return reply;
}
void sb_manifest_health(const char *url, int status, int valid, double elapsed) {
  if (url && *url)
    record_reply(str_hash(url), 1, status, valid, 0, elapsed);
}
static AddonReply stream_reply(unsigned long long key, int status, const cJSON *arr, double started) {
  int n = cJSON_GetArraySize(arr);
  if (n == 1) {
    Stream notice = {0};
    addon_stream_labels(arr->child, &notice);
    if (sb_stream_is_limit(&notice))
      status = 429;
  }
  return record_reply(key, 0, status, arr != NULL, n, app_now() - started);
}
static unsigned streamTok;
/* the saved record of a remembered stream: one reader and one writer, used by resume, remember and the refresh */
static void stream_from_saved(Stream *out, const cJSON *s) {
  memset(out, 0, sizeof *out);
  copy_str(out->url, sizeof out->url, js_str(s, "url", ""));
  copy_str(out->name, sizeof out->name, js_str(s, "name", ""));
  copy_str(out->addon, sizeof out->addon, js_str(s, "addon", ""));
  copy_str(out->title, sizeof out->title, js_str(s, "title", ""));
  out->p2p = js_bool(s, "p2p", 0) || sb_playback_p2p_url(out->url);
  copy_str(out->labelTitle, sizeof out->labelTitle, js_str(s, "labelTitle", ""));
  out->addonKey = strtoull(js_str(s, "addonKey", ""), NULL, 16);
  out->debridVerified = js_bool(s, "debrid", 0);
  int cache = (int)js_num(s, "cache", STREAM_CACHE_UNKNOWN);
  if (cache == STREAM_CACHE_READY || cache == STREAM_CACHE_PENDING)
    out->cache = cache;
  else if (sb_stream_is_debrid_link(out))
    out->cache = best_stream_cache(out, NULL, 0);
  copy_str(out->hdrs, sizeof out->hdrs, js_str(s, "hdrs", ""));
  copy_str(out->rhdrs, sizeof out->rhdrs, js_str(s, "rhdrs", ""));
  copy_str(out->binge, sizeof out->binge, js_str(s, "binge", ""));
  copy_str(out->filename, sizeof out->filename, js_str(s, "filename", ""));
  copy_str(out->hash, sizeof out->hash, js_str(s, "hash", ""));
  copy_str(out->videoTrack, sizeof out->videoTrack, js_str(s, "videoTrack", ""));
  copy_str(out->audioTrack, sizeof out->audioTrack, js_str(s, "audioTrack", ""));
  copy_str(out->companionTrack, sizeof out->companionTrack, js_str(s, "companionTrack", ""));
  out->hasAtmosTrack = js_bool(s, "hasAtmosTrack", 0);
  StreamAudioHints *audio = &out->audioHints;
  audio->incomplete = js_bool(s, "audioHintsIncomplete", 0);
  const cJSON *track;
  cJSON_ArrayForEach(track, js_arr(s, "audioHints")) {
    if (audio->count >= STREAM_AUDIO_MAX || !cJSON_IsObject(track)) {
      audio->incomplete = 1;
      break;
    }
    StreamAudioTrack *t = &audio->tracks[audio->count++];
    copy_str(t->label, sizeof t->label, js_str(track, "label", ""));
    const char *lang = js_str(track, "lang", "");
    if (strlen(lang) < sizeof t->lang)
      copy_str(t->lang, sizeof t->lang, lang);
    double flags = js_num(track, "flags", 0), channels = js_num(track, "channels", 0);
    if (flags >= 0 && flags <= (STREAM_AUDIO_DEFAULT | STREAM_AUDIO_SELECTED | STREAM_AUDIO_EXTRA))
      t->flags = (unsigned char)flags;
    if (channels >= 1 && channels <= 32)
      t->channels = (unsigned char)channels;
  }
  out->size = sane_size(js_num(s, "size", 0));
  copy_str(out->editionLabel, sizeof out->editionLabel, js_str(s, "editionLabel", ""));
  double day = js_num(s, "uploadDay", 0);
  if (day >= 19700101 && day <= 99991231)
    out->uploadDay = (int)day;
}
static void stream_to_saved(const Stream *s, cJSON *o) {
  cJSON_AddStringToObject(o, "url", s->url);
  cJSON_AddStringToObject(o, "name", s->name);
  cJSON_AddStringToObject(o, "addon", s->addon);
  cJSON_AddStringToObject(o, "title", s->title);
  if (s->p2p)
    cJSON_AddBoolToObject(o, "p2p", 1);
  if (s->labelTitle[0])
    cJSON_AddStringToObject(o, "labelTitle", s->labelTitle);
  if (s->addonKey) {
    char key[17];
    snprintf(key, sizeof key, "%llx", s->addonKey);
    cJSON_AddStringToObject(o, "addonKey", key);
  }
  if (s->cache != STREAM_CACHE_UNKNOWN)
    cJSON_AddNumberToObject(o, "cache", s->cache);
  if (s->debridVerified)
    cJSON_AddBoolToObject(o, "debrid", 1);
  /* what the stream needs again to play the same way: its headers, its group for the next episode, its file's facts */
  if (s->hdrs[0])
    cJSON_AddStringToObject(o, "hdrs", s->hdrs);
  if (s->rhdrs[0])
    cJSON_AddStringToObject(o, "rhdrs", s->rhdrs);
  if (s->binge[0])
    cJSON_AddStringToObject(o, "binge", s->binge);
  if (s->filename[0])
    cJSON_AddStringToObject(o, "filename", s->filename);
  if (s->hash[0])
    cJSON_AddStringToObject(o, "hash", s->hash);
  if (s->videoTrack[0])
    cJSON_AddStringToObject(o, "videoTrack", s->videoTrack);
  if (s->audioTrack[0])
    cJSON_AddStringToObject(o, "audioTrack", s->audioTrack);
  if (s->companionTrack[0])
    cJSON_AddStringToObject(o, "companionTrack", s->companionTrack);
  if (s->hasAtmosTrack)
    cJSON_AddBoolToObject(o, "hasAtmosTrack", 1);
  if (s->audioHints.incomplete)
    cJSON_AddBoolToObject(o, "audioHintsIncomplete", 1);
  if (s->audioHints.count) {
    cJSON *tracks = cJSON_AddArrayToObject(o, "audioHints");
    for (int i = 0; i < s->audioHints.count; i++) {
      const StreamAudioTrack *t = &s->audioHints.tracks[i];
      cJSON *track = cJSON_CreateObject();
      if (!track || !cJSON_AddItemToArray(tracks, track)) {
        cJSON_Delete(track);
        break;
      }
      cJSON_AddStringToObject(track, "label", t->label);
      if (t->lang[0])
        cJSON_AddStringToObject(track, "lang", t->lang);
      if (t->flags)
        cJSON_AddNumberToObject(track, "flags", t->flags);
      if (t->channels)
        cJSON_AddNumberToObject(track, "channels", t->channels);
    }
  }
  if (s->size > 0)
    cJSON_AddNumberToObject(o, "size", s->size);
  if (s->editionLabel[0])
    cJSON_AddStringToObject(o, "editionLabel", s->editionLabel);
  if (s->uploadDay)
    cJSON_AddNumberToObject(o, "uploadDay", s->uploadDay);
}
static unsigned resumeVer;
unsigned sb_resume_version(void) {
  return resumeVer;
}
/* The remembered stream of this video (Resume last stream, Continue Watching) keeps what its addon said when it was
   chosen: "[AD download]" for a file AllDebrid still had to fetch. When that same file comes back in a fresh answer, the
   saved copy takes the fresh cached state and words, or it would show (and be judged) as not ready forever. */
static void resume_refresh(const char *vid, const StreamGroup *g) {
  cJSON *all = vid[0] ? store_branch("streams", 0) : NULL;
  if (!all)
    return;
  size_t vl = strlen(vid);
  int changed = 0;
  for (cJSON *o = all->child; o; o = o->next) {
    size_t kl = o->string ? strlen(o->string) : 0;
    if (kl <= vl || o->string[kl - vl - 1] != '_' || strcmp(o->string + kl - vl, vid))
      continue;
    Stream old;
    stream_from_saved(&old, o);
    if (!sb_stream_refresh_first(&old, g->items, g->n))
      continue; /* the first listing of this stream decides; nothing to store when it did not change */
    fprintf(stderr, "[resume] %s: the addon now says %s: remembered copy updated\n", o->string,
            old.cache == STREAM_CACHE_READY ? "ready" : old.cache == STREAM_CACHE_PENDING ? "still downloading" : "no flag");
    cJSON *n = cJSON_CreateObject();
    stream_to_saved(&old, n);
    cJSON_AddStringToObject(n, "acct", js_str(o, "acct", ""));
    char key[200];
    snprintf(key, sizeof key, "%s", o->string);
    cJSON_ReplaceItemInObjectCaseSensitive(all, key, n); /* same place in the object; o is freed */
    o = n;
    changed = 1;
  }
  if (changed) {
    resumeVer++;
    store_set_node("streams", all);
  }
}
/* Keep evidence for both Dolby codecs before the picker evaluates the selected output. */
static unsigned display_tags(const Stream *s, unsigned seen) {
  enum { ATMOS = 1u << EDITION_COUNT, DD_ATMOS = ATMOS << 1, DV_DD_ATMOS = ATMOS << 2,
         TRUEHD_ATMOS = ATMOS << 3, COMPLETE = DV_DD_ATMOS | TRUEHD_ATMOS };
  unsigned tags = best_edition(s);
  if (!*s->url || (seen & COMPLETE) == COMPLETE)
    return tags;
  StreamFormat fmt;
  best_stream_format(s, &fmt);
  if (fmt.fileAtmos)
    tags |= ATMOS;
  if (!strncmp(fmt.audio, "TrueHD Atmos", 12))
    tags |= TRUEHD_ATMOS;
  if (!strncmp(fmt.audio, "EAC3 Atmos", 10) || !strncmp(fmt.companion, "EAC3 Atmos", 10)) {
    tags |= DD_ATMOS;
    if (!strncmp(fmt.hdr, "DV", 2))
      tags |= DV_DD_ATMOS;
  }
  return tags;
}
/* Bound the display list without losing editions or Atmos tracks buried under ordinary encodes.
   Reserve at most eight tail slots, keeping the provider's first 32 playable results intact. */
static int display_streams(const cJSON *arr, const char *addon, Stream *items, int cap, int subs, int filtered,
                           int original) {
  const cJSON *entry;
  int n = 0, extra = 0;
  unsigned seen = 0, preferred = 0, protected = 0;
  Stream tail;
  cJSON_ArrayForEach(entry, arr) {
    if (n == cap) {
      if (original || cap != 40 || ++extra > 256)
        break;
      if (extra == 1) {
        BestOrder order;
        best_order_load(&order);
        preferred = best_edition_mask(&order);
        for (int i = 0; i < cap; i++) {
          unsigned tags = display_tags(&items[i], seen);
          if (!tags || best_stream_cache(&items[i], NULL, 0) == STREAM_CACHE_PENDING)
            continue;
          if (i >= 32 && (tags & ~seen))
            protected |= 1u << (i - 32);
          seen |= tags;
        }
      }
    }
    Stream *s = n < cap ? &items[n] : &tail;
    if (!stream_parse(s, entry, addon, n < cap && subs) || (filtered && best_stream_hidden(s)))
      continue;
    if (n < cap) {
      n++;
      continue;
    }
    unsigned tags = display_tags(s, seen);
    if (!(tags & ~seen) || best_stream_cache(s, NULL, 0) == STREAM_CACHE_PENDING)
      continue;
    /* Reserve one row per new format or edition. A preferred cut can displace a non-preferred one. */
    int slot = cap - 1;
    while (slot >= 32 && (protected & (1u << (slot - 32))))
      slot--;
    if (slot < 32 && (tags & preferred & ~seen)) {
      slot = cap - 1;
      while (slot >= 32 && (best_edition(&items[slot]) & preferred))
        slot--;
    }
    if (slot < 32)
      continue;
    if (subs && s->nsubs)
      stream_subs_keep(s->url[0] ? s->url : s->ext, js_arr(entry, "subtitles"), addon);
    items[slot] = *s;
    protected |= 1u << (slot - 32);
    seen |= tags;
  }
  return n;
}
static void streams_answer(StreamPart *p, const cJSON *arr) {
  StreamReq *r = p->req;
  StreamGroup g;
  copy_str(g.name, sizeof g.name, p->name);
  int na = arr ? cJSON_GetArraySize(arr) : 0;
  if (!r->ans && na > 40)
    na = 40; /* the best-stream pick reads all of them, as the web does: a 4K-first addon lists its 1080p files late */
  g.items = calloc(na ? na : 1, sizeof(Stream));
  if (!g.items)
    return;
  int original = r->reply && !strcmp(store_get("preserveAddonOrder", "false"), "true");
  g.n = display_streams(arr, p->name, g.items, na, !r->bg, 0, original);
  for (int i = 0; i < g.n; i++)
    g.items[i].addonKey = p->addonKey;
  for (int i = 0; i < g.n; i++)
    if (sb_stream_is_limit(&g.items[i])) {
      bgt_addons_limited(p->idx, "said so in its list");
      break;
    }
  if (r->reply && p->reply.status == 429 && g.n == 1 && sb_stream_is_limit(g.items))
    g.n = 0; /* Keep a rate-limit notice out of the playable rows. */
  r->total += g.n;
  /* a title's own streams (meta.videos[].streams) carry no addon identity to match; previews and the background pick
     are not looking at the Resume row, so they do not write the store */
  if (g.n && !r->own && !r->bg)
    resume_refresh(r->vid, &g);
  if (g.n)
    r->part(&g, p->idx, r->ud);
  else
    free(g.items);
}
static void stream_part_done(StreamPart *p) {
  StreamReq *r = p->req;
  --r->pending;
  r->ids[p->idx] = 0;
  if (!r->cancelled && r->reply)
    r->reply(p->idx, p->reply, r->ud);
  if (!r->cancelled && r->ans)
    r->ans(r->pending, r->count, p->idx, r->ud);
  if (r->pending <= 0) {
    if (!r->cancelled)
      r->done(r->total, r->ud);
    StreamReq **link = &streamRequests;
    while (*link != r)
      link = &(*link)->next;
    *link = r->next;
    cJSON_Delete(r->own);
    free(r);
  }
  free(p);
}
static void on_streams(int st, const unsigned char *b, size_t n, void *ud) {
  StreamPart *p = ud;
  StreamReq *r = p->req;
  if (r->scope != store_stream_scope())
    r->cancelled = 1;
  if (!r->cancelled && st == 429)
    bgt_addons_limited(p->idx, "HTTP 429");
  if (!r->cancelled && r->bg && st != -1)
    addon_outcome(p->name, p->idx, st == 200);
  if (!r->cancelled) {
    cJSON *j = st == 200 ? net_json(b) : NULL;
    if (st != 200 || !j)
      fprintf(stderr, "[addon] addon %d stream request: %s%s\n", p->idx + 1,
              st == 200 ? "not JSON"
              : st > 0  ? "HTTP error"
                        : "no answer",
              r->bg ? " (preview)" : "");
    const cJSON *arr = js_arr(j, "streams");
    p->reply = stream_reply(p->addonKey, st, arr, p->started);
    streams_answer(p, arr);
    net_json_free(j);
  }
  stream_part_done(p);
}
/* a title's own video streams (meta.videos[].streams): they replace the addons' for that video, as the official apps do
 */
static const cJSON *video_streams(const char *type, const char *vid) {
  for (int i = 0; i < 40; i++) {
    const cJSON *m = metaMem[i].meta;
    if (!m || strncmp(metaMem[i].key, type, strlen(type)) || metaMem[i].key[strlen(type)] != '_')
      continue;
    const cJSON *v;
    cJSON_ArrayForEach(v, js_arr(m, "videos"))
      if (!strcmp(js_str(v, "id", ""), vid)) {
        const cJSON *ss = js_arr(v, "streams");
        if (ss && cJSON_GetArraySize(ss))
          return ss;
      }
  }
  return NULL;
}
static void on_own_streams(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)n;
  StreamPart *p = ud;
  if (p->req->scope != store_stream_scope())
    p->req->cancelled = 1;
  if (!p->req->cancelled && st != -1)
    streams_answer(p, p->req->own);
  stream_part_done(p);
}
/* All ownership and delivery is on the main thread. An in-flight listing can have
   several foreground readers and one optional owner on the detail page. */
typedef struct StreamLookup {
  struct StreamLookup *next;
  StreamPart *waiters;
  unsigned id, scope;
  int warm, backgroundAttempt, dispatching;
  unsigned long long addonKey;
  AddonReply reply;
  double at, started;
  char type[16], vid[80], addon[96];
  cJSON *root;
  char url[];
} StreamLookup;
static StreamLookup *streamLookups;
static struct {
  unsigned version, scope;
  char type[16], vid[80];
  StreamLookup *group[PREFETCH_STREAMS];
} warmStreams;

static int lookup_wanted(const StreamLookup *q) {
  if (q->scope != store_stream_scope())
    return 0;
  for (const StreamPart *p = q->waiters; p; p = p->next)
    if (!p->req->cancelled)
      return 1;
  return 0;
}
static void lookup_free(StreamLookup *q) {
  StreamLookup **link = &streamLookups;
  while (*link != q)
    link = &(*link)->next;
  *link = q->next;
  net_json_free(q->root);
  free(q);
}
static void lookup_prune(StreamLookup *q) {
  if (q->dispatching || q->warm || lookup_wanted(q))
    return;
  if (q->id)
    net_cancel(q->id);
  else
    lookup_free(q);
}
void sb_streams_warm_clear(void) {
  for (int i = 0; i < PREFETCH_STREAMS; i++) {
    StreamLookup *q = warmStreams.group[i];
    if (!q)
      continue;
    warmStreams.group[i] = NULL;
    q->warm = 0;
    lookup_prune(q);
  }
  warmStreams.type[0] = warmStreams.vid[0] = 0;
  warmStreams.scope = 0;
  warmStreams.version++;
}
unsigned sb_streams_warm_version(void) {
  if (warmStreams.scope && warmStreams.scope != store_stream_scope())
    sb_streams_warm_clear();
  return warmStreams.version;
}
static int warm_matches(const char *type, const char *vid) {
  return warmStreams.scope == store_stream_scope() && !strcmp(type, warmStreams.type) && !strcmp(vid, warmStreams.vid);
}
static const cJSON *warm_items(const StreamLookup *q) {
  return q && q->root && app_now() - q->at < 75 ? js_arr(q->root, "streams") : NULL;
}
static void on_lookup(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  StreamLookup *q = ud;
  q->id = 0;
  int current = q->scope == store_stream_scope();
  if (q->backgroundAttempt && status == 0 && net_addon_timed_out() && lookup_wanted(q)) {
    q->backgroundAttempt = 0;
    q->id = net_addon_get(q->url, 12000, 0, 2 * 1024 * 1024, on_lookup, q);
    if (q->id) {
      net_promote_queued(q->id);
      return;
    }
  }
  cJSON *root = current && status == 200 && (q->warm || lookup_wanted(q)) ? net_json(body) : NULL;
  const cJSON *arr = js_arr(root, "streams");
  if (current && (q->warm || lookup_wanted(q)))
    q->reply = stream_reply(q->addonKey, status, arr, q->started);
  q->dispatching = 1;
  if (q->warm) {
    if (arr) {
      q->root = root;
      root = NULL;
      q->at = app_now();
      warmStreams.version++;
    } else {
      for (int i = 0; i < PREFETCH_STREAMS; i++)
        if (warmStreams.group[i] == q)
          warmStreams.group[i] = NULL;
      q->warm = 0;
    }
  }
  while (q->waiters) {
    StreamPart *p = q->waiters;
    q->waiters = p->next;
    if (q->scope != store_stream_scope())
      p->req->cancelled = 1;
    if (!p->req->cancelled) {
      p->reply = q->reply;
      if (status == 429)
        bgt_addons_limited(p->idx, "HTTP 429");
      if (arr)
        streams_answer(p, arr);
      else
        fprintf(stderr, "[addon] addon %d stream request: %s\n", p->idx + 1,
                status == 200 ? "invalid stream list" : status > 0 ? "HTTP error" : "no answer");
    }
    stream_part_done(p);
  }
  net_json_free(root);
  q->dispatching = 0;
  lookup_prune(q);
}
static StreamLookup *lookup_find(const char *type, const char *vid, const char *url) {
  unsigned scope = store_stream_scope();
  for (StreamLookup *q = streamLookups; q; q = q->next)
    if (q->scope == scope && (warm_items(q) || (q->id && (q->warm || lookup_wanted(q)))) &&
        !strcmp(q->type, type) && !strcmp(q->vid, vid) && !strcmp(q->url, url))
      return q;
  return NULL;
}
static StreamLookup *lookup_start(const char *type, const char *vid, const char *url, const char *addon,
                                  unsigned long long key, int warm) {
  size_t n = strlen(url) + 1;
  StreamLookup *q = calloc(1, sizeof *q + n);
  if (!q)
    return NULL;
  copy_str(q->type, sizeof q->type, type);
  copy_str(q->vid, sizeof q->vid, vid);
  copy_str(q->addon, sizeof q->addon, addon);
  memcpy(q->url, url, n);
  q->scope = store_stream_scope();
  q->warm = q->backgroundAttempt = warm;
  q->addonKey = key;
  q->started = app_now();
  q->id = warm ? prefetch_addon(url, 512 * 1024, on_lookup, q)
               : net_addon_get(url, 45000, 0, 0, on_lookup, q);
  if (!q->id) {
    free(q);
    return NULL;
  }
  q->next = streamLookups;
  streamLookups = q;
  return q;
}
static int stream_lookup_only(const cJSON *ad) {
  return js_bool(js_obj(js_obj(ad, "manifest"), "behaviorHints"), "streamLookupOnly", 1);
}
void sb_streams_warm(const char *type, const char *vid) {
  if (warm_matches(type, vid))
    return;
  sb_streams_warm_clear();
  if (strlen(type) >= sizeof warmStreams.type || strlen(vid) >= sizeof warmStreams.vid)
    return;
  copy_str(warmStreams.type, sizeof warmStreams.type, type);
  copy_str(warmStreams.vid, sizeof warmStreams.vid, vid);
  warmStreams.scope = store_stream_scope();
  if (video_streams(type, vid))
    return;
  const cJSON *ad, *addons = sb_addons();
  int n = 0;
  cJSON_ArrayForEach(ad, addons) {
    if (n == PREFETCH_STREAMS)
      break;
    if (!addon_serves(ad, "stream", type, vid) || addon_dead(addon_name(ad)) || !stream_lookup_only(ad))
      continue;
    char base[ADDON_URL_MAX], url[ADDON_URL_MAX + 512];
    addon_base(ad, base, sizeof base);
    addon_url(url, sizeof url, base, "stream", type, vid, NULL);
    if (lookup_find(type, vid, url))
      continue;
    StreamLookup *q = lookup_start(type, vid, url, addon_name(ad), stream_addon_key(ad), 1);
    if (!q)
      break;
    warmStreams.group[n++] = q;
  }
}
static void on_warm_cached(int st, const unsigned char *b, size_t n, void *ud) {
  (void)b;
  (void)n;
  StreamPart *p = ud;
  if (p->req->scope != store_stream_scope())
    p->req->cancelled = 1;
  if (!p->req->cancelled && st != -1)
    streams_answer(p, p->warm);
  cJSON_Delete(p->warm);
  stream_part_done(p);
}
void sb_streams_warm_badges(const char *type, const char *vid, int durMin, const BestLangs *langs, char *out,
                           size_t cap) {
  if (!cap)
    return;
  out[0] = 0;
  if (!warm_matches(type, vid))
    return;
  const cJSON *own = video_streams(type, vid);
  const Stream *picks[PREFETCH_STREAMS];
  Stream best[PREFETCH_STREAMS];
  FmtFactsInput in = fmtfacts_setup(durMin, langs->pri);
  in.audioFallback = langs->fb;
  int n = 0;
  Stream *items = calloc(40, sizeof *items);
  if (!items)
    return;
  for (int i = 0; i < (own ? 1 : PREFETCH_STREAMS); i++) {
    const cJSON *arr = own ? own : warm_items(warmStreams.group[i]);
    const Stream *list[40];
    int count = display_streams(arr, own || !arr ? "" : warmStreams.group[i]->addon, items, 40, 0, 1, 0);
    for (int j = 0; j < count; j++)
      list[j] = &items[j];
    const Stream *pick = best_pick_for_setup(list, count, &in, langs);
    if (pick) {
      best[n] = *pick;
      picks[n] = &best[n];
      n++;
    }
  }
  free(items);
  const Stream *pick = best_pick_for_setup(picks, n, &in, langs);
  if (pick) {
    FmtFacts f;
    fmtfacts(pick, &in, &f);
    fmtfacts_badges(&f, out, cap);
  }
}
unsigned sb_streams(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  return sb_streams_ex(type, vid, part, done, NULL, ud);
}
unsigned sb_streams_retry(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  return sb_streams_sources(type, vid, -1, 1, part, done, NULL, ud);
}
static unsigned streams_req(const char *type, const char *vid, int only, StreamPartCb part, StreamDoneCb done,
                            StreamAnsCb ans, void *ud, int bg, StreamReplyCb reply);
unsigned sb_streams_sources(const char *type, const char *vid, int only, int refresh, StreamPartCb part,
                            StreamDoneCb done, StreamReplyCb reply, void *ud) {
  if (refresh && warm_matches(type, vid)) {
    if (only < 0)
      sb_streams_warm_clear();
    else {
      StreamAddon providers[ADDONS_MAX];
      if (only < sb_stream_addons(type, vid, providers, ADDONS_MAX))
        for (int i = 0; i < PREFETCH_STREAMS; i++) {
          StreamLookup *q = warmStreams.group[i];
          if (q && q->addonKey == providers[only].key) {
            warmStreams.group[i] = NULL;
            warmStreams.version++;
            q->warm = 0;
            lookup_prune(q);
          }
        }
    }
  }
  return streams_req(type, vid, only, part, done, NULL, ud, 0, reply);
}
unsigned sb_streams_bg(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, void *ud) {
  return streams_req(type, vid, -1, part, done, NULL, ud, 1, NULL);
}
void sb_streams_cancel(unsigned tok) {
  if (!tok)
    return;
  for (StreamReq *r = streamRequests; r; r = r->next) {
    if (r->tok != tok || r->cancelled)
      continue;
    r->cancelled = 1;
    for (int k = 0; k < ADDONS_MAX; k++)
      if (r->ids[k])
        net_cancel(r->ids[k]);
    for (StreamLookup *q = streamLookups, *next; q; q = next) {
      next = q->next;
      lookup_prune(q);
    }
    break;
  }
}
static void streams_scope_moved(void) {
  memset(activity, 0, sizeof activity);
  activityNext = 0;
  sb_streams_warm_clear();
  for (StreamReq *r = streamRequests; r; r = r->next)
    sb_streams_cancel(r->tok);
  for (int i = 0; i < 128; i++) {
    free(ssubs[i].subs);
    ssubs[i] = (StreamSubs){0};
  }
}
unsigned sb_streams_ex(const char *type, const char *vid, StreamPartCb part, StreamDoneCb done, StreamAnsCb ans,
                       void *ud) {
  return streams_req(type, vid, -1, part, done, ans, ud, 0, NULL);
}
unsigned sb_streams_one(const char *type, const char *vid, int which, StreamPartCb part, StreamDoneCb done, void *ud) {
  return streams_req(type, vid, which, part, done, NULL, ud, 0, NULL);
}
int sb_stream_addons(const char *type, const char *vid, StreamAddon *out, int max) {
  if (video_streams(type, vid)) {
    if (out && max > 0) {
      copy_str(out[0].name, sizeof out[0].name, T("This title"));
      out[0].key = 0;
    }
    return max > 0;
  }
  cJSON *a = sb_addons();
  const cJSON *ad;
  int n = 0;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (n >= max)
        break;
      if (!addon_serves(ad, "stream", type, vid))
        continue;
      if (out) {
        copy_str(out[n].name, sizeof out[n].name, addon_name(ad));
        out[n].key = stream_addon_key(ad);
      }
      n++;
    }
  return n;
}
/* only >= 0: that one of the addons serving the video (in the user's order), alone */
static unsigned streams_req(const char *type, const char *vid, int only, StreamPartCb part, StreamDoneCb done,
                            StreamAnsCb ans, void *ud, int bg, StreamReplyCb reply) {
  sb_streams_warm_version();
  cJSON *a = sb_addons();
  StreamReq *r = calloc(1, sizeof *r);
  if (!r) {
    done(0, ud);
    return 0;
  }
  r->scope = store_stream_scope();
  r->tok = ++streamTok;
  r->part = part;
  r->done = done;
  r->ans = ans;
  r->reply = reply;
  r->ud = ud;
  copy_str(r->vid, sizeof r->vid, vid);
  r->bg = bg;
  const cJSON *own = video_streams(type, vid);
  if (own && only > 0)
    own = NULL, a = NULL; /* (its own list is the one group) */
  if (own) {
    StreamPart *p = calloc(1, sizeof *p);
    r->own = cJSON_Duplicate(own, 1);
    if (p && r->own) {
      p->req = r;
      copy_str(p->name, sizeof p->name, T("This title"));
      r->ids[0] = net_file("", on_own_streams, p);
      if (r->ids[0]) {
        r->pending = r->count = 1;
        r->next = streamRequests;
        streamRequests = r;
        return r->tok;
      }
    }
    free(p);
    cJSON_Delete(r->own);
    free(r);
    done(0, ud);
    return 0;
  }
  int idx = 0;
  const cJSON *ad;
  if (a)
    cJSON_ArrayForEach(ad, a) {
      if (idx >= ADDONS_MAX)
        break;
      if (!addon_serves(ad, "stream", type, vid))
        continue;
      if (only >= 0 && idx != only) {
        idx++;
        continue;
      }
      if (r->bg && addon_dead(addon_name(ad))) {
        idx++;
        continue;
      } /* (a preview: an addon that keeps failing is not waited for) */
      int group = idx++;
      StreamPart *p = calloc(1, sizeof *p);
      if (!p)
        continue;
      p->req = r;
      p->idx = group;
      copy_str(p->name, sizeof p->name, addon_name(ad));
      p->addonKey = stream_addon_key(ad);
      p->started = app_now();
      char base[ADDON_URL_MAX], url[ADDON_URL_MAX + 512];
      addon_base(ad, base, sizeof base);
      addon_url(url, sizeof url, base, "stream", type, vid, NULL);
      int lookup = stream_lookup_only(ad);
      unsigned id = 0;
      if (!bg && lookup && strlen(type) < sizeof warmStreams.type && strlen(vid) < sizeof warmStreams.vid) {
        StreamLookup *q = lookup_find(type, vid, url);
        const cJSON *cached = warm_items(q);
        if (cached) {
          p->warm = cJSON_Duplicate(cached, 1);
          p->reply = q->reply;
        }
        if (p->warm)
          id = net_file("", on_warm_cached, p);
        else {
          if (!q || !q->id)
            q = lookup_start(type, vid, url, p->name, p->addonKey, 0);
          if (q) {
            if (!q->waiters)
              net_promote_queued(q->id);
            p->next = q->waiters;
            q->waiters = p;
            r->pending++;
            continue;
          }
        }
      } else if (lookup) {
        id = net_addon_get(url, bg ? 5000 : 45000, bg, 0, on_streams, p);
        if (id && !bg)
          net_promote_queued(id);
      } else
        id = bg ? net_get_bg(url, 5000, on_streams, p) : net_get_timeout(url, 45000, on_streams, p);
      if (!id) {
        cJSON_Delete(p->warm);
        free(p);
        continue;
      }
      r->pending++;
      r->ids[group] = id;
    }
  r->count = r->pending;
  if (!r->pending) {
    done(0, ud);
    free(r);
    return 0;
  }
  r->next = streamRequests;
  streamRequests = r;
  return r->tok;
}
void sb_stream_info(const Stream *s, char *out, size_t cap) {
  best_stream_info(s, out, cap);
}
/* a remembered stream is only offered again to the account that played it, and only while the addon it came from is
   still installed and on (another account's, an older one's or a removed addon's streams never come back) */
static int resume_valid(const cJSON *s) {
  const char *acct = js_str(s, "acct", NULL);
  if (!acct || strcmp(acct, sb_user_id()))
    return 0;
  const char *an = js_str(s, "addon", "");
  cJSON *a = sb_addons();
  const cJSON *ad;
  if (!a || !an[0])
    return 0;
  cJSON_ArrayForEach(ad, a)
    if (sb_addon_on(ad) && !strcmp(addon_name(ad), an))
      return 1;
  return 0;
}
ResumeStream sb_resume_lookup(const char *id, const char *vid, Stream *out) {
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  const cJSON *all = store_node("streams"), *s = all ? cJSON_GetObjectItemCaseSensitive(all, k) : NULL;
  if (!s)
    return RESUME_UNAVAILABLE;
  if (!resume_valid(s)) {
    fprintf(stderr, "[resume] remembered stream's account or addon is unavailable\n");
    return RESUME_UNAVAILABLE;
  }
  stream_from_saved(out, s);
  if (!sb_playback_allows(out))
    return RESUME_P2P_BLOCKED;
  /* a stream this device can't play (a 4K or AV1 file remembered from a choice made by hand, a device that changed) is
     not resumed: the best stream for this device is chosen instead */
  {
    const TvCaps *c = best_caps();
    if (out->url[0] && c && !best_rate(out, c, -1, 100, NULL)) {
      fprintf(stderr, "[resume] %s: the remembered stream does not suit this device (%dp max): choosing again\n", k,
              c->maxRes);
      return RESUME_UNAVAILABLE;
    }
  }
  if (out->url[0] && best_stream_hidden(out)) { /* the audio language is not one of "Sources in these languages only" */
    fprintf(stderr, "[resume] %s: the remembered stream is in a language the sources are limited away from: choosing again\n", k);
    return RESUME_UNAVAILABLE;
  }
  return out->url[0] ? RESUME_PLAYABLE : RESUME_UNAVAILABLE;
}
int sb_resume_stream(const char *id, const char *vid, Stream *out) {
  return sb_resume_lookup(id, vid, out) == RESUME_PLAYABLE;
}
void sb_remember_stream(const char *id, const char *vid, const Stream *s) {
  if (!s->url[0])
    return;
  cJSON *all = store_branch("streams", 0);
  if (!all)
    return;
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  cJSON_DeleteItemFromObjectCaseSensitive(all, k);
  cJSON *o = cJSON_CreateObject();
  stream_to_saved(s, o);
  cJSON_AddStringToObject(o, "acct", sb_user_id()); /* whose it is */
  cJSON_AddItemToObject(all, k, o);
  if (cJSON_GetArraySize(all) > 60)
    cJSON_DeleteItemFromArray(all, 0);
  store_set_node("streams", all);
}

/* A rejected automatic load must not evict a different choice, a refreshed
   URL or a different account's remembered stream. Watch progress lives separately. */
void sb_forget_rejected_stream(const char *id, const char *vid, const char *url) {
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  const cJSON *saved = cJSON_GetObjectItemCaseSensitive(store_node("streams"), k);
  if (saved && url && *url && !strcmp(js_str(saved, "url", ""), url) && resume_valid(saved)) {
    sb_forget_stream(id, vid);
    resumeVer++;
  }
}

void sb_forget_stream(const char *id, const char *vid) {
  cJSON *all = store_node("streams");
  char k[200];
  snprintf(k, sizeof k, "%s_%s", id, vid);
  if (!cJSON_IsObject(all) || !cJSON_GetObjectItemCaseSensitive(all, k))
    return;
  cJSON_DeleteItemFromObjectCaseSensitive(all, k);
  store_set_node("streams", all);
}

/* ---- search suggestions (IMDb's autocomplete) ----------------------------------------------- */
typedef struct {
  void (*cb)(ItemList *, char[6][128], int, void *);
  void *ud;
} SugReq;
static void on_sug(int st, const unsigned char *b, size_t n, void *ud) {
  SugReq *r = ud;
  cJSON *j = st == 200 ? net_json(b) : NULL;
  const cJSON *d = js_arr(j, "d"), *x;
  ItemList *l = calloc(1, sizeof *l);
  if (!l || !(l->items = calloc(16, sizeof(Item)))) {
    free(l);
    net_json_free(j);
    r->cb(NULL, NULL, 0, r->ud);
    free(r);
    return;
  }
  char names[6][128];
  int nn = 0;
  if (d)
    cJSON_ArrayForEach(x, d) {
      if (l->n >= 12)
        break;
      const char *id = js_str(x, "id", ""), *qid = js_str(x, "qid", "");
      if (strncmp(id, "tt", 2))
        continue;
      const char *type = (!strcmp(qid, "tvSeries") || !strcmp(qid, "tvMiniSeries")) ? "series"
                         : (!strcmp(qid, "movie") || !strcmp(qid, "tvMovie") || !strcmp(qid, "tvSpecial") ||
                            !strcmp(qid, "short") || !strcmp(qid, "video"))
                             ? "movie"
                             : NULL;
      if (!type)
        continue;
      Item *it = &l->items[l->n++];
      memset(it, 0, sizeof *it);
      copy_str(it->id, sizeof it->id, id);
      copy_str(it->type, sizeof it->type, type);
      copy_str(it->name, sizeof it->name, js_str(x, "l", ""));
      const char *img = js_str(js_obj(x, "i"), "imageUrl", NULL);
      if (img) {
        copy_str(it->poster, sizeof it->poster, img);
        char *v = strstr(it->poster, "._V1_.");
        if (v) {
          char ext[8];
          copy_str(ext, sizeof ext, v + 5);
          snprintf(v, sizeof it->poster - (v - it->poster), "._V1_QL75_UX300_%s", ext);
        }
      } else
        snprintf(it->poster, sizeof it->poster, "https://images.metahub.space/poster/medium/%s/img", id);
      double y = js_num(x, "y", 0);
      if (y)
        snprintf(it->metaLine, sizeof it->metaLine, "%d", (int)y);
      double rank = js_num(x, "rank", 0); /* 1 is the most looked up. On the scale of TMDB's popularity, as addons use */
      if (rank >= 1) {
        it->catalog.popularity = 3000 / sqrt(rank);
        it->catalog.hasPopularity = 1;
      }
      if (nn < 6) {
        int dup = 0;
        for (int i = 0; i < nn; i++)
          if (!strcasecmp(names[i], it->name))
            dup = 1;
        if (!dup)
          copy_str(names[nn++], 128, it->name);
      }
    }
  if (!d)
    l->total = -1; /* no answer */
  net_json_free(j);
  r->cb(l, names, nn, r->ud);
  free(r);
}
unsigned sb_suggest(const char *q, void (*cb)(ItemList *, char[6][128], int, void *), void *ud) {
  char s[128];
  copy_str(s, sizeof s, q);
  for (char *p = s; *p; p++)
    if (*p >= 'A' && *p <= 'Z')
      *p += 32;
  char first = (s[0] >= 'a' && s[0] <= 'z') || (s[0] >= '0' && s[0] <= '9') ? s[0] : 'x';
  char enc[400];
  urlenc(s, enc, sizeof enc);
  char url[600];
  const char *host = "https://v3.sg.media-imdb.com";
#if SB_PREVIEW
  const char *fixture = getenv("SB_IMDB"); /* screenshots: tools/shot-noir.py */
  if (fixture && getenv("SB_CLEAN_SHOT") && !strncmp(fixture, "http://127.0.0.1:", 17))
    host = fixture;
#endif
  snprintf(url, sizeof url, "%.80s/suggestion/%c/%s.json", host, first, enc);
  SugReq *r = malloc(sizeof *r);
  if (r) {
    r->cb = cb;
    r->ud = ud;
    unsigned id = net_get_timeout(url, 8000, on_sug, r);
    if (id)
      return id;
    free(r);
  }
  cb(NULL, NULL, 0, ud);
  return 0;
}
