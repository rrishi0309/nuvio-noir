/* My List: saved titles, channel grid, profile status and time filters. */
#include "screens/board.h"
#include "screens/calendar.h"
#include "screens/tonight.h"
#include "screens/tvmix.h"
#include "screens/lib.h"
#include "core/keys.h"
#include "core/nuvio_merge.h"
#include "core/reltime.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/store.h"
#include "ui/shared.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "screens/art.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "core/hit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stddef.h>

#define NF 7
#define IN_PROGRESS 3
#define WATCHED 4
#define CHANNELS (NF - 1)
#define HISTORY_MAX 600 /* titles played but never saved: the ones seen last */
#define SORTS 5
#define NB (NF + 1) /* the categories, then the sort */
#define COLS 5
#define LW 300.0f /* the posters */
#define LH (L.tab == CHANNELS ? LW : 450.0f)
#define LSTEP 352.0f
#define LROWH (LH + 36.0f)
#define GRID_X 62.0f
#define GRID_TOP 336.0f
#define ROW0_Y (GRID_TOP + 36)
#define RAIL_X 48.0f
#define RAIL_Y 212.0f
#define PILL_H 60.0f /* as the top bar's */
static const char *F_LB[NF] = { "All", "Movies", "Shows", "In progress", "Watched", "Not watched", "Channels" };
static const char *S_KEY[SORTS] = { "added", "watched", "az", "year", "imdb" };
static const char *S_LB[SORTS] = { "Recently added", "Recently watched", "A\xe2\x80\x93Z", "Newest", "Highest IMDb rating" };
static const char *const statusLabel[NM_STATUS_COUNT] = {
  "All statuses", "Watching", "Plan to Watch", "On Hold", "Completed", "Dropped"
};
static const int limits[] = { 0, 90, 120, 150 };
enum { FILTER_STATUS, FILTER_RUNTIME, TONIGHT, TV_MIX, CALENDAR };

typedef struct {
  Item it;
  NmStatus status;
  int year, cw, done, begun; /* begun: some of it seen, and more to come (or every episode aired so far) */
  int hist; /* never saved: it is here for having been played, under In progress and Watched only */
  double added, seen;
  float pct, left;
  char poster[512];
} LibIt; /* poster: the address the card draws */
/* the head's words: its facts (they can come a moment later than the title, then they crossfade in place); mp and
   lftW: the meta line and the time left, measured when the facts are made */
typedef struct {
  int left;
  float pct;
  char meta[200], gen[200], bits[120], lft[80], desc[1024];
  int measured;
  float lftW;
  MetaParts mp;
} Facts;
#define FACTS_WORDS offsetof(Facts, measured) /* what is compared: the words, not their measures */
typedef struct {
  Item it;
  int on;
  char logo[512];
  Facts f;
} Head;
static struct {
  Tween sortDot; /* the lit dot of the sort pill (glides to the order chosen) */
  int built, visited;
  unsigned ver;
  LibIt *all;
  int nall;
  int *items;
  int n;
  int counts[NF];
  int zone; /* 0 the rail, 1 the grid, 2 the header buttons */
  int header, limit, nuvio, railPx;
  NmStatus status;
  unsigned scope;
  int tab, ri, idx;
  /* the rail: each button glides to its place, its label fades in as it opens; three pills (current, sort, focus) */
  float lw[NB];
  char lbl[NB][96], cnt[NF][12];
  Tween bx[NB], la[NB], bw[NB]; /* bw: each button's width, gliding as it opens into a pill with its name */
  Pill pc, ps, pf;
  Timer1 press;
  Nudge nudge;
  int laid;
  /* the grid */
  Tween gridY, fsc, osc;
  int fcur, fold;
  Timer1 ringPop, gridIn;
  Tween ringA; /* the focused poster lifts (1.05), the one left settles back */
  /* the head: what is shown, what it replaces (held until the crossfade is over), and what comes next */
  Head cur, prev;
  Facts fprev;
  Timer1 headIn, factsIn;
  char hLogo[512];
  char wantId[64], shownId[64];
  int wantIdx, wantStage;
  double wantAt, logoDeadline, metaDeadline;
  LibIt remIt;
  int remIdx;
  double remAt; /* one just taken out: it fades and shrinks where it was while the ones after move back a place */
} L;

/* ---- the data ---- */
static double iso_ms(const cJSON *v) {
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
/* Keep compact facts even when a long series pushes an earlier title out of
   the 40-entry metadata cache. Discard them with the profile. */
static void read_metrics(Item *it) {
  CatalogMetrics m;
  const cJSON *meta = sb_meta_cached(it->type, it->id);
  if (meta) {
    if (!it->poster[0]) /* (a title the phone played comes without one) */
      snprintf(it->poster, sizeof it->poster, "%s", js_str(meta, "poster", ""));
    catalog_metrics_read(&m, meta);
    if (m.imdbScore > 0)
      it->catalog.imdbScore = m.imdbScore;
    if (m.runtime > 0)
      it->catalog.runtime = m.runtime;
  }
}
/* how far the viewer got with it; 1 when that changed */
static int read_standing(LibIt *o, const cJSON *l) {
  CwInfo ci = { 0 };
  int st = lib_standing(l, &o->it, &ci), cw = o->cw, done = o->done, begun = o->begun;
  o->cw = (st & LIB_PLACE) != 0;
  o->done = (st & LIB_WATCHED) != 0;
  o->begun = (st & (LIB_CAUGHT_UP | LIB_BEGUN)) != 0;
  o->it.progress = o->pct = ci.pct;
  o->it.left = o->left = ci.leftMin;
  return cw != o->cw || done != o->done || begun != o->begun;
}
static void load(void) {
  L.nuvio = acct_is_nuvio();
  if (L.scope != store_scope_serial()) {
    L.limit = L.tab = L.ri = L.idx = 0;
    L.remAt = 0;
    L.scope = store_scope_serial();
    L.status = NM_UNSET;
    L.header = CALENDAR;
  }
  free(L.all);
  L.all = NULL;
  L.nall = 0;
  cJSON *lib = store_node("lib");
  if (!cJSON_IsObject(lib))
    return;
  int cap = cJSON_GetArraySize(lib);
  if (!cap)
    return;
  L.all = calloc(cap, sizeof *L.all);
  if (!L.all)
    return;
  const cJSON *x, *played[HISTORY_MAX];
  int np = lib_history(played, HISTORY_MAX), k = 0; /* (in the library's order: one pass meets them all) */
  cJSON_ArrayForEach(x, lib) {
    int hist = k < np && played[k] == x;
    k += hist;
    if (!hist && (js_bool(x, "removed", 0) || js_bool(x, "temp", 0) || !js_str(x, "name", "")[0]))
      continue;
    LibIt *o = &L.all[L.nall++];
    o->hist = hist;
    Item *it = &o->it;
    const cJSON *st = js_obj(x, "state");
    snprintf(it->id, sizeof it->id, "%s", js_str(x, "_id", ""));
    snprintf(it->type, sizeof it->type, "%s", js_str(x, "type", "movie"));
    snprintf(it->name, sizeof it->name, "%s", js_str(x, "name", ""));
    snprintf(it->poster, sizeof it->poster, "%s", js_str(x, "poster", ""));
    snprintf(it->background, sizeof it->background, "%s", js_str(x, "background", ""));
    snprintf(it->logo, sizeof it->logo, "%s", js_str(x, "logo", ""));
    const char *vid = js_str(st, "video_id", "");
    snprintf(it->videoId, sizeof it->videoId, "%s", *vid ? vid : it->id);
    o->year = atoi(js_str(x, "year", ""));
    if (!o->year)
      o->year = atoi(js_str(x, "releaseInfo", ""));
    o->status = L.nuvio && !hist && nm_status_allowed(it->type, NM_PLAN) ? nm_status(x) : NM_UNSET;
    catalog_metrics_read(&it->catalog, x);
    read_metrics(it);
    double duration = js_num(st, "duration", 0);
    if (!it->catalog.runtime && duration >= 60000 && duration <= 86400000)
      it->catalog.runtime = (short)ceil(duration / 60000);
    o->added = js_num(x, "nvAddedAt", iso_ms(cJSON_GetObjectItemCaseSensitive(x, "_ctime")));
    if (!o->added)
      o->added = iso_ms(cJSON_GetObjectItemCaseSensitive(x, "_mtime"));
    read_standing(o, x); /* (a series whose list left memory keeps its last answer: lib_item_watched) */
    /* saving a title stamps it as watched too: only one that was has a place in that order */
    o->seen = o->cw || o->done || o->begun ? lib_seen_at(x) : 0;
    if (hist)
      o->added = o->seen;
    if (!strcmp(it->type, "tv"))
      snprintf(o->poster, sizeof o->poster, "%s", it->logo[0] ? it->logo : it->poster);
    else
      sb_poster_of(it, o->poster, sizeof o->poster);
  }
}
static int pass(const LibIt *o, int f) {
  if (!strcmp(o->it.type, "tv") || f == CHANNELS)
    return f == CHANNELS && !strcmp(o->it.type, "tv");
  if ((L.status && o->status != L.status) || (o->hist && f != IN_PROGRESS && f != WATCHED))
    return 0;
  int runtime = o->it.catalog.runtime;
  if (L.limit && (runtime <= 0 || runtime > limits[L.limit]))
    return 0;
  switch (f) {
  case 0:
    return 1;
  case 1:
    return !strcmp(o->it.type, "movie");
  case 2:
    return !strcmp(o->it.type, "series") || !strcmp(o->it.type, "anime");
  case IN_PROGRESS:
    return o->cw || o->begun;
  case WATCHED:
    return o->done;
  default:
    return !o->done && !o->cw && !o->begun;
  }
}
static int sort_key(void) {
  const char *s = store_get("libSort", NULL);
  for (int i = 0; s && i < SORTS; i++)
    if (!strcmp(s, S_KEY[i]))
      return i;
  return L.tab == IN_PROGRESS || L.tab == WATCHED; /* never chosen: what was played, by when; the rest, by when saved */
}
static int g_sk;
static int cmp(const void *a, const void *b) {
  const LibIt *x = &L.all[*(const int *)a], *y = &L.all[*(const int *)b];
  double d;
  int az = g_sk == 2 ? strcasecmp(x->it.name, y->it.name) : 0;
  if (az)
    return az;
  if (g_sk == 4 && x->it.catalog.imdbScore != y->it.catalog.imdbScore)
    return x->it.catalog.imdbScore > y->it.catalog.imdbScore ? -1 : 1;
  if (g_sk == 3 && y->year != x->year)
    return y->year - x->year;
  if (g_sk == 1 && (d = y->seen - x->seen) != 0)
    return d > 0 ? 1 : -1;
  d = y->added - x->added;
  return d > 0 ? 1 : d < 0 ? -1 : (x > y) - (x < y); /* (even: always in the same order) */
}
static void head_want(void);
static void render(void) {
  free(L.items);
  L.items = NULL;
  L.n = 0;
  g_sk = sort_key();
  for (int t = 0; t < NF; t++) {
    L.counts[t] = 0;
    for (int j = 0; j < L.nall; j++)
      if (pass(&L.all[j], t))
        L.counts[t]++;
    snprintf(L.cnt[t], sizeof L.cnt[t], "%d", L.counts[t]);
  }
  int *tmp = malloc((L.nall ? L.nall : 1) * sizeof *tmp), m = 0;
  if (!tmp)
    return;
  for (int j = 0; j < L.nall; j++)
    if (pass(&L.all[j], L.tab))
      tmp[m++] = j;
  qsort(tmp, m, sizeof *tmp, cmp);
  L.n = m;
  L.items = tmp;
  if (L.idx > L.n - 1)
    L.idx = L.n ? L.n - 1 : 0;
  timer_start(&L.gridIn, 0.3f + 0.12f);
  /* (the pill row keeps its motion: a filter applied on the move must not snap it) */ /* a new filter or order: the
                                                                                          cards rise into place one
                                                                                          column after another */
}
static const LibIt *at(int i) {
  return i >= 0 && i < L.n ? &L.all[L.items[i]] : NULL;
}

/* The grid was made again: the focus stays on the title it was on, wherever that is now; when it left (watched to the
   end, taken out), on the next one along that is still here, else the one before. was[order[..]]: the grid before. */
static void keep_focus(const LibIt *was, const int *order, int n, int idx) {
  for (int k = 0; k < 64; k++) {
    int i = k < 32 ? idx + k : idx - (k - 31);
    if (i < 0 || i >= n)
      continue;
    const Item *it = &was[order[i]].it;
    for (int j = 0; j < L.n; j++)
      if (!strcmp(at(j)->it.id, it->id) && !strcmp(at(j)->it.type, it->type)) {
        L.idx = j;
        return;
      }
  }
}
/* the library moved: read again, the focus kept */
static void reload(void) {
  LibIt *was = L.all;
  int *order = L.items, n = L.n, idx = L.idx;
  unsigned scope = L.scope;
  Timer1 rise = L.gridIn;
  L.all = NULL;
  L.items = NULL;
  L.ver = lib_version();
  load();
  render();
  L.gridIn = rise; /* (the cards rise for a new filter or order, not because something was synced) */
  if (L.scope == scope && n) {
    if (L.visited && L.zone == 1)
      keep_focus(was, order, n, idx);
    if (L.n == n - 1) { /* one taken out and nothing else moved: it fades where it was */
      int i = 0, j;
      while (i < L.n && !strcmp(at(i)->it.id, was[order[i]].it.id))
        i++;
      for (j = i; j < L.n && !strcmp(at(j)->it.id, was[order[j + 1]].it.id);)
        j++;
      if (j == L.n) {
        L.remIt = was[order[i]];
        L.remIdx = i;
        L.remAt = app_now();
      }
    }
  }
  free(was);
  free(order);
}

/* ---- the rail ---- */
static void rail_labels(void) {
  for (int i = 0; i < NB; i++)
    snprintf(L.lbl[i], sizeof L.lbl[i], "%s", T(i < NF ? F_LB[i] : S_LB[sort_key()]));
  for (L.railPx = 26; ; L.railPx--) {
    float total = 16 * (NB - 1);
    for (int i = 0; i < NB; i++) {
      L.lw[i] = text_width(L.lbl[i], L.railPx, 500, 0) +
                (i < NF ? 46 + text_width(L.cnt[i], L.railPx, 500, 0) : 82);
      total += L.lw[i];
    }
    if (total <= SB_W - 2 * RAIL_X)
      break;
    if (L.railPx == 18) {
      float ratio = (SB_W - 2 * RAIL_X - 16 * (NB - 1)) / (total - 16 * (NB - 1));
      for (int i = 0; i < NB; i++)
        L.lw[i] *= ratio;
      break;
    }
  }
}
static int is_open(int i) {
  (void)i;
  return 1;
} /* every pill shows its words (3.0.0: no icon-only filters) */
static float btn_w(int i) {
  return L.lw[i];
}
static void rail_paint(int snap) {
  rail_labels();
  float x = 0;
  int fi = L.zone == 0 ? L.ri : -1; /* the bar taking the focus leaves the pill where it was, as the page does */
  float px[NB], pw[NB];
  for (int i = 0; i < NB; i++) {
    float w = btn_w(i);
    if (i == NB - 1)
      x = SB_W - 2 * RAIL_X - w; /* the order sits apart at the far end: it sorts, it does not filter */
    px[i] = x;
    pw[i] = w;
    if (snap || !L.laid) {
      tween_set(&L.bx[i], x);
      tween_set(&L.bw[i], w);
    } else {
      tween_to(&L.bx[i], x, GLIDE_DUR, GLIDE_EASE);
      tween_to(&L.bw[i], w, GLIDE_DUR, GLIDE_EASE);
    }
    tween_to(&L.la[i], is_open(i) ? 1 : 0, snap ? 0 : 0.18f, EASE_IN_OUT);
    if (snap || !L.laid)
      tween_set(&L.la[i], is_open(i) ? 1 : 0);
    x += w + 16;
  }
  L.laid = 1;
  if (fi != L.tab)
    pill_to(&L.pc, px[L.tab], RAIL_Y, pw[L.tab], PILL_H);
  else
    pill_hide(&L.pc);
  if (fi != NB - 1)
    pill_to(&L.ps, px[NB - 1], RAIL_Y, pw[NB - 1], PILL_H);
  else
    pill_hide(&L.ps);
  if (fi >= 0)
    pill_to(&L.pf, px[fi], RAIL_Y, pw[fi], PILL_H);
  else
    pill_hide(&L.pf);
}

/* ---- 3.0.0: My List has no head (a title's backdrop and details over the grid); the grid is the page ---- */
static void head_want(void) {
  L.cur.on = L.prev.on = 0;
  L.wantStage = 0;
}
/* ---- the screen ---- */
static void lift(int i) {
  if (i == L.fcur)
    return;
  L.fold = L.fcur;
  tween_set(&L.osc, L.fsc.v);
  tween_to(&L.osc, 1, 0.24f, EASE_OUT);
  L.fcur = i;
  tween_set(&L.fsc, 1);
  if (i >= 0) {
    tween_to(&L.fsc, 1.05f, 0.24f, EASE_OUT);
    static double last;
    if (focus_pops(&last))
      timer_start(&L.ringPop, 0.2f);
    else
      L.ringPop.on = 0;
  }
} /* held: no pop, the outline stays lit on the poster */
static void paint(void) {
  rail_paint(0);
  head_want();
  lift(L.zone == 1 ? L.idx : -1);
  tween_to(&L.ringA, L.zone == 1 ? 1 : 0, 0.16f, EASE_IN_OUT);
  int row = L.zone == 1 ? L.idx / COLS : 0;
  if (!app_scroll_hold())
    tween_to(&L.gridY, -row * LROWH, 0.32f, EASE_OUT);
} /* (a desktop's hover: the grid stays put) */
static void enter(const void *p) {
  (void)p;
  int keep = L.built && L.ver == lib_version() && L.scope == store_scope_serial();
  if (!L.built)
    L.zone = 1; /* the first visit opens on the grid */
  L.built = 1;
  if (!keep) {
    reload();
    L.remAt = 0;
  }
  L.visited = 1;
  L.pc.dur = L.ps.dur = L.pf.dur = GLIDE_DUR;
  bg_set(NULL, 0, NULL); /* no backdrop behind My List */
  L.cur.on = L.cur.on && L.shownId[0];
  L.prev.on = 0;
  L.headIn.on = L.factsIn.on = 0;
  rail_paint(1);
  if (!L.n) {
    L.zone = 0;
    L.ri = L.tab;
  }
  L.fcur = L.fold = -1;
  paint();
  tween_set(&L.gridY, L.gridY.to);
  timer_start(&L.gridIn, 0.3f + 0.12f);
  if (L.cur.on)
    timer_start(&L.headIn, 0.35f); /* every visit: the cards rise in and the head fades up again, not only the first */
}
/* before the first visit: the titles sorted, the first two rows of posters (as drawn) and the first title's
   backdrop, logo and details */
int lib_warm(void) {
  if (SCR == SCR_LIB)
    return 1;
  if (!L.built) {
    L.zone = 1;
    L.built = 1;
    reload();
    return 0;
  }
  int ok = 1;
  if (img_budget_mb() < 80) {
    const LibIt *o = at(0);
    return !o || sb_meta_cached(o->it.type, o->it.id) != NULL;
  } /* a small picture budget: the data only (see board_warm) */
  for (int i = 0; i < COLS * 2 && i < L.n; i++) {
    const char *src = at(i)->poster;
    if (!src[0])
      continue;
    img_get_shaped(src, (int)LW, (int)LH, CARD_R, 0);
    if (!img_shaped_loaded(src, (int)LW, (int)LH, CARD_R, 0) && !img_shaped_failed(src, (int)LW, (int)LH, CARD_R, 0))
      ok = 0;
  }
  const LibIt *o = at(0);
  if (!o)
    return ok;
  char bu[512];
  const char *b = sb_bg_mid(&o->it, bu, sizeof bu);
  if (b && *b) {
    img_get(b, 1280, 720, NULL);
    if (!img_loaded(b) && !img_failed(b))
      ok = 0;
  }
  return ok && sb_meta_cached(o->it.type, o->it.id) != NULL;
}
void lib_from_bar(void) {
  if (L.zone != 2) {
    L.zone = 0;
    L.ri = L.tab;
  }
  paint();
}
static const Item *focused(void) {
  const LibIt *o = L.zone == 1 ? at(L.idx) : NULL;
  return o ? &o->it : NULL;
}
/* Keep an identity, never a pointer into a library that can change while the chooser is open. */
static Screen chooser;
static struct {
  char id[64], type[16], title[256];
  unsigned scope;
  Scr screen;
  NmStatus choices[NM_STATUS_COUNT], current;
  int n, pos;
} picker;
static void status_close(int a, int b) {
  (void)a;
  (void)b;
  if (app_overlay == &chooser)
    app_overlay = NULL;
}
static int status_valid(void) {
  if (app_overlay == &chooser && store_scope_serial() == picker.scope && SCR == picker.screen &&
      acct_is_nuvio() && lib_has(picker.id) && !strcmp(picker.type, js_str(lib_get(picker.id), "type", "")))
    return 1;
  status_close(0, 0);
  return 0;
}
static void status_hover(int i, int b) {
  (void)b;
  if (i >= 0 && i < picker.n)
    picker.pos = i;
}
static void status_apply(int i, int b) {
  (void)b;
  if (!status_valid() || i < 0 || i >= picker.n)
    return;
  cJSON *item = lib_get(picker.id);
  NmStatus status = picker.choices[i];
  status_close(0, 0);
  if (nm_status_choose(item, status, nm_now_ms())) {
    lib_save(item);
    toast(T(statusLabel[status]), 1600, NULL);
  }
}
static int status_key(int k) {
  if (!status_valid())
    return 1;
  if (k == K_BACK)
    status_close(0, 0);
  else if (k == K_OK)
    status_apply(picker.pos, 0);
  else if (k == K_UP && picker.pos > 0)
    picker.pos--;
  else if (k == K_DOWN && picker.pos + 1 < picker.n)
    picker.pos++;
  return 1;
}
static void status_draw(void) {
  if (!status_valid())
    return;
  int rtl = app_rtl();
  float w = 750, h = 172 + picker.n * 78, x = (SB_W - w) / 2, y = (SB_H - h) / 2;
  noir_scrim(0.75f);
  hit_act(0, 0, SB_W, SB_H, status_close, 0, 0);
  noir_card_frame(NULL, x, y, w, h, 36);
  hit_shield(x, y, w, h);
  float tx = rtl ? x + w - 52 : x + 52;
  text_draw(T("List status"), tx, y + 28, 36, TEXT_DISPLAY, WHITE_A(255), -0.6f, w - 104, ALIGN_START);
  text_draw(picker.title, tx, y + 82, 26, 400, WHITE_A(195), 0, w - 104, ALIGN_START);
  noir_divider(x + 52, y + 120, w - 104, 0.9f);
  for (int i = 0; i < picker.n; i++) {
    float top = y + 136 + i * 78;
    int focus = i == picker.pos;
    int current = picker.choices[i] == picker.current;
    uint32_t ink = focus ? NOIR_INK : WHITE_A(242);
    noir_pill(x + 24, top, w - 48, 70, 20, focus, current && !focus);
    text_draw(T(statusLabel[picker.choices[i]]), tx, top + 35 - text_line_height(28) / 2,
              28, focus ? 650 : 500, ink, 0, w - 170, ALIGN_START);
    if (current) {
      uint32_t chk = focus ? NOIR_INK : ACC2;
      icon_draw("check", rtl ? x + 52 : x + w - 84, top + 19, 32, chk);
    }
    hit_add(x + 24, top, w - 48, 70, status_hover, status_apply, i, 0);
  }
}
static Screen chooser = { .key = status_key, .draw = status_draw, .instantClose = 1 };
void lib_status_show(const Item *it) {
  if (!it || app_overlay || !acct_is_nuvio() || !lib_has(it->id) || !nm_status_allowed(it->type, NM_PLAN))
    return;
  memset(&picker, 0, sizeof picker);
  picker.scope = store_scope_serial();
  picker.screen = SCR;
  snprintf(picker.id, sizeof picker.id, "%s", it->id);
  snprintf(picker.type, sizeof picker.type, "%s", it->type);
  snprintf(picker.title, sizeof picker.title, "%s", it->name);
  picker.current = nm_status(lib_get(it->id));
  for (int i = NM_WATCHING; i < NM_STATUS_COUNT; i++)
    if (nm_status_allowed(it->type, (NmStatus)i)) {
      if (picker.current == (NmStatus)i)
        picker.pos = picker.n;
      picker.choices[picker.n++] = (NmStatus)i;
    }
  app_overlay = &chooser;
}
static int key(int k) {
  if (k == K_BLUE && focused()) {
    lib_status_show(focused());
    return 1;
  }
  if (k == K_YELLOW || (L.zone == 2 && L.header == CALENDAR && k == K_OK)) {
    calendar_show();
    return 1;
  }
  if (L.zone == 2) {
    if (k == K_BACK)
      return 0;
    if (k == K_UP)
      topnav_focus();
    if (k == K_LEFT && L.header > (L.nuvio ? FILTER_STATUS : FILTER_RUNTIME))
      L.header--;
    if (k == K_RIGHT && L.header < CALENDAR)
      L.header++;
    if (k == K_OK) {
      if (L.header == TONIGHT || L.header == TV_MIX) {
        if (L.header == TONIGHT)
          tonight_show();
        else
          tvmix_show();
        return 1;
      }
      if (L.header == FILTER_STATUS)
        L.status = (NmStatus)((L.status + 1) % NM_STATUS_COUNT);
      else
        L.limit = (L.limit + 1) % 4;
      if (L.tab == CHANNELS)
        L.tab = L.ri = 0;
      L.idx = 0;
      render();
      paint();
    }
    if (k == K_DOWN) {
      L.zone = 0;
      paint();
    }
    return 1;
  }
  if (L.zone == 0) {
    if (k == K_RIGHT) {
      if (L.ri < NB - 1)
        L.ri++;
      else
        nudge_start(&L.nudge, k);
    } else if (k == K_LEFT) {
      if (L.ri > 0)
        L.ri--;
      else
        nudge_start(&L.nudge, k);
    }
    /* Moving to the sort button must leave the selected category intact. */
    if (k == K_UP) {
      L.zone = 2;
      rail_paint(0);
      return 1;
    } else if (k == K_OK && L.ri == NB - 1) {
      int si = (sort_key() + 1) % SORTS;
      store_set("libSort", S_KEY[si]);
      L.idx = 0;
      timer_start(&L.press, 0.25f);
      render();
      paint();
      return 1;
    } /* OK on the sort: the next order */
    else if (k == K_OK && L.ri < NF && L.ri != L.tab) {
      L.tab = L.ri;
      L.idx = 0;
      render();
    } else if (k == K_DOWN || (k == K_OK && L.ri < NF)) {
      if (L.ri < NF && L.ri != L.tab) {
        L.tab = L.ri;
        L.idx = 0;
        render();
      }
      L.ri = L.tab;
      if (L.n)
        L.zone = 1;
      else
        nudge_start(&L.nudge, k);
    } /* down (or OK) into the titles */
    else if (k == K_BACK)
      return 0;
    paint();
    return 1;
  }
  int i0 = L.idx;
  if (k == K_RIGHT) {
    if (L.idx % COLS < COLS - 1 && L.idx < L.n - 1)
      L.idx++;
    else
      nudge_start(&L.nudge, k);
  } else if (k == K_LEFT) {
    if (L.idx % COLS > 0)
      L.idx--;
    else
      nudge_start(&L.nudge, k);
  } else if (k == K_DOWN) {
    if (L.idx + COLS < L.n)
      L.idx += COLS;
    else if (L.idx / COLS < (L.n - 1) / COLS)
      L.idx = L.n - 1;
    else
      nudge_start(&L.nudge, k);
  } else if (k == K_UP) {
    if (L.idx >= COLS)
      L.idx -= COLS;
    else {
      L.zone = 0;
      L.ri = L.tab;
    }
  } else if (k == K_BACK)
    return 0;
  (void)i0;
  paint();
  return 1;
}
/* a series' episode list came after the grid was made (or left): its watched / caught-up state may have changed, which
   moves it between the filters. Looked at every 2 s at most when the metadata moved; rebuilt only if a state differs */
static void lib_meta_moved(void) {
  static unsigned seen;
  static long minute;
  static double at;
  long mn = (long)(time(NULL) / 60); /* (an episode airing moves a series too: looked at each minute) */
  if (!L.built || L.scope != store_scope_serial() || L.ver != lib_version() ||
      (seen == sb_meta_version() && minute == mn) || app_now() - at < 2)
    return;
  seen = sb_meta_version();
  minute = mn;
  at = app_now();
  int moved = 0, i = 0;
  const cJSON *l;
  cJSON_ArrayForEach(l, lib_all()) { /* (L.all is in the library's order: one pass, no lookups) */
    LibIt *o = i < L.nall ? &L.all[i] : NULL;
    if (!o || strcmp(js_str(l, "_id", ""), o->it.id))
      continue;
    i++;
    CatalogMetrics before = o->it.catalog;
    int bare = !o->it.poster[0];
    read_metrics(&o->it);
    if (bare && o->it.poster[0] && strcmp(o->it.type, "tv"))
      sb_poster_of(&o->it, o->poster, sizeof o->poster);
    if (before.runtime != o->it.catalog.runtime || before.imdbScore != o->it.catalog.imdbScore)
      moved = 1;
    /* (a series whose list left memory answers as the badges do: lib_item_watched keeps its last state) */
    if (!strcmp(o->it.type, "series") && read_standing(o, l))
      moved = 1;
  }
  if (moved) {
    int *order = L.items, n = L.n, idx = L.idx;
    Timer1 rise = L.gridIn;
    L.items = NULL;
    render();
    L.gridIn = rise;
    if (L.visited && L.zone == 1)
      keep_focus(L.all, order, n, idx);
    free(order);
    if (!L.n && L.zone == 1)
      L.zone = 0;
    if (SCR == SCR_LIB)
      paint();
  }
}
/* its metadata is fetched, unless it was less than `again` seconds ago */
static int warm(const Item *it, double again) {
  static struct {
    char id[64];
    double at;
  } tried[256]; /* the titles fetched lately (by id) */
  static int nt;
  static unsigned scope;
  if (scope != L.scope) {
    nt = 0;
    scope = L.scope;
  }
  int k = -1;
  for (int j = 0; j < nt && k < 0; j++)
    if (!strcmp(tried[j].id, it->id))
      k = j;
  if (k >= 0 && app_now() - tried[k].at < again)
    return 0;
  if (k < 0)
    k = nt < 256 ? nt++ : (int)(app_now() * 7) % 256; /* (full: one replaced) */
  snprintf(tried[k].id, sizeof tried[k].id, "%s", it->id);
  tried[k].at = app_now();
  sb_meta_warm(it->type, it->id);
  return 1;
}
/* a series whose episode list is not in memory (after a start) has no watched answer: its list is fetched, two every
   2 s, each again after 10 minutes at the soonest; its answer is then kept (lib_item_watched) when the list leaves memory again */
static void lib_series_warm(void) {
  static double last;
  if (!L.built || L.scope != store_scope_serial() || app_now() - last < 2)
    return;
  last = app_now();
  int n = 0;
  for (int i = 0; i < L.nall && n < 2; i++) {
    const Item *it = &L.all[i].it;
    if (L.all[i].hist)
      continue;
    int movie = !strcmp(it->type, "movie");
    if (movie && !((L.limit && !it->catalog.runtime) || (g_sk == 4 && !it->catalog.imdbScore) ||
                   (L.n && L.items[L.idx] == i && !it->catalog.runtime)))
      continue;
    if ((!movie && strcmp(it->type, "series")) || sb_meta_cached(it->type, it->id))
      continue;
    n += warm(it, 600);
  }
  /* a show never saved: only while it is on the screen, and once, to tell the finished ones from those in progress */
  int row = L.idx / COLS, from = (row - 1) * COLS, to = (row + 2) * COLS;
  for (int i = from < 0 ? 0 : from; SCR == SCR_LIB && i < to && i < L.n && n < 2; i++) {
    const LibIt *o = at(i);
    if (o->hist && !strcmp(o->it.type, "series") && !sb_meta_cached(o->it.type, o->it.id))
      n += warm(&o->it, 1e9);
  }
}
static void tick(float dt) {
  lib_series_warm();
  lib_meta_moved();
  if (L.built && (L.ver != lib_version() || L.scope != store_scope_serial())) {
    reload();
    if (!L.n && L.zone == 1) {
      L.zone = 0;
      L.ri = L.tab;
    }
    paint();
  } /* the library changed (the card menu, a sync) */
  for (int i = 0; i < NB; i++) {
    tween_tick(&L.bx[i], dt);
    tween_tick(&L.la[i], dt);
    tween_tick(&L.bw[i], dt);
  }
  pill_tick(&L.pc, dt);
  pill_tick(&L.ps, dt);
  pill_tick(&L.pf, dt);
  timer_tick(&L.press, dt);
  nudge_tick(&L.nudge, dt);
  tween_tick(&L.gridY, dt);
  tween_tick(&L.sortDot, dt);
  tween_tick(&L.fsc, dt);
  tween_tick(&L.osc, dt);
  tween_tick(&L.ringA, dt);
  timer_tick(&L.ringPop, dt);
  timer_tick(&L.gridIn, dt);
  timer_tick(&L.headIn, dt);
  timer_tick(&L.factsIn, dt);
}
static float col_x(int c) {
  float x = GRID_X + c * LSTEP;
  return app_rtl() ? SB_W - x - LW : x;
}
static void header_focus(int i, int b) {
  L.header = i;
  (void)b;
  topnav_leave();
  if (L.zone != 2) {
    L.zone = 2;
    paint();
  }
}
/* the pointer: on a category or the sort, on a poster */
static void rail_focus(int i, int b) {
  (void)b;
  int was = topNav.active;
  topnav_leave();
  if (was || L.zone != 0 || L.ri != i) {
    L.zone = 0;
    L.ri = i;
    paint();
  }
}
static void card_focus(int i, int b) {
  (void)b;
  int was = topNav.active;
  topnav_leave();
  if (was || L.zone != 1 || L.idx != i) {
    L.zone = 1;
    L.idx = i;
    paint();
  }
}
static void draw_card(const LibIt *o, float x, float y, int load) {
  const char *src = o->poster;
  if (L.tab == CHANNELS) {
    gfx_rrect_v(x, y, LW, LH, CARD_R, NOIR_OBS_TOP, NOIR_OBS_BASE);
    gfx_rrect_v(x, y, LW, LH * 0.42f, CARD_R, WHITE_A(16), WHITE_A(0));
    gfx_ring(x, y, LW, LH, CARD_R, 1.2f, WHITE_A(34));
    float aspect = 1;
    GLuint logo = src[0] && (load || img_loaded(src)) ? img_get(src, 240, 180, &aspect) : 0;
    if (logo && aspect > 0) {
      float w = fminf(248, 176 * aspect), h = w / aspect;
      gfx_image(logo, x + (LW - w) / 2, y + 118 - h / 2, w, h, 0, WHITE_A(255), 0, 0, 1, 1);
    }
    text_draw(o->it.name, x + LW / 2, y + (logo ? 226 : 130), 26, 500, WHITE_A(242), 0, LW - 32, ALIGN_CENTER);
    return;
  }
  GLuint t = src[0] && (load || img_shaped_loaded(src, (int)LW, (int)LH, CARD_R, 0))
                 ? img_get_shaped(src, (int)LW, (int)LH, CARD_R, 0)
                 : 0;
  int failed = !t && (!src[0] || img_shaped_failed(src, (int)LW, (int)LH, CARD_R, 0));
  if (!failed)
    ph_picture(t, x, y, LW, LH, CARD_R,
               WHITE_A(255)); /* the waiting look until the poster has faded in over it (corners are in the picture) */
  else {
    ph_surface(x, y, LW, LH, CARD_R);
    text_draw_wrapped(o->it.name, app_rtl() ? x + LW - 16 : x + 16, y + 16, LW - 32, 6, 28, 400, WHITE_A(230), 0,
                      ALIGN_START, 28 * 1.3f);
  } /* the title only when the art failed */
  if (o->done) {
    float bx = app_rtl() ? x + 12 : x + LW - 12 - 46;
    gfx_shadow(bx, y + 14, 46, 46, 23, 12, BLACK_A(155));
    gfx_rrect_v(bx, y + 12, 46, 46, 23, ACC2, ACC);
    gfx_ring(bx, y + 12, 46, 46, 23, 1.5f, WHITE_A(110));
    icon_draw("check", bx + 9, y + 12 + 9, 28, ACC_FG);
  }
  if (o->cw) {
    gfx_rrect(x + 12, y + LH - 12 - 6, LW - 24, 6, 3.0f, WHITE_A(56));
    float pw = (LW - 24) * clampf(o->pct, 0, 1);
    if (pw > 1) {
      int rtl = app_rtl();
      gfx_rrect_h(rtl ? x + LW - 12 - pw : x + 12, y + LH - 12 - 6, pw, 6, 3.0f,
                  rtl ? NOIR_PEARL_TOP : ACC2, rtl ? ACC2 : NOIR_PEARL_TOP);
    }
  }
}
static void status_click(int a, int b) {
  (void)a;
  (void)b;
  lib_status_show(focused());
}
static int finish_time(const LibIt *o, time_t now, char *out, size_t cap) {
  double minutes = o->cw && o->left > 0 ? o->left : o->it.catalog.runtime;
  if (!(minutes > 0 && minutes <= 1440))
    return 0;
  time_t end = now + (time_t)ceil(minutes * 60);
  struct tm local;
  if (!localtime_r(&end, &local))
    return 0;
  sb_fmt_clock(&local, !strcmp(i18n_lang(), "en"), out, cap);
  return 1;
}
static void focused_facts(void) {
  const LibIt *o = L.zone == 1 ? at(L.idx) : NULL;
  if (!o)
    return;
  int rtl = app_rtl();
  char rt[64] = "", rating[32] = "", end[40], facts[512];
  if (o->it.catalog.runtime > 0)
    sb_fmt_runtime(o->it.catalog.runtime, rt, sizeof rt);
  if (o->it.catalog.imdbScore > 0)
    snprintf(rating, sizeof rating, "IMDb %.1f", o->it.catalog.imdbScore);
  const char *finish = finish_time(o, time(NULL), end, sizeof end) ? T1("Ends at {t}", "t", end) : "";
  const char *part[] = { o->hist ? T("Not in Library") : "", rating, rt, finish };
  /* (right-to-left marks around the dots: a rating's digits must not draw the next fact's number to their side) */
  const char *dot = rtl ? "  \xe2\x80\x8f·\xe2\x80\x8f  " : "  ·  ";
  facts[0] = 0;
  for (size_t i = 0, n = 0; i < sizeof part / sizeof *part; i++)
    if (part[i][0] && n < sizeof facts)
      n += (size_t)snprintf(facts + n, sizeof facts - n, "%s%s", n ? dot : "", part[i]);
  gfx_rrect_v(RAIL_X, 284, SB_W - 2 * RAIL_X, 50, 16, RGBA(255, 255, 255, 16), RGBA(255, 255, 255, 7));
  gfx_ring(RAIL_X, 284, SB_W - 2 * RAIL_X, 50, 16, 1.0f, WHITE_A(28));
  float pad = 18;
  float right = SB_W - RAIL_X - pad;
  if (o->status) {
    const char *label = T(statusLabel[o->status]);
    float width = fminf(400, text_width(label, 22, 600, 0) + 52);
    float x = rtl ? RAIL_X + pad : right - width;
    noir_pill(x, 291, width, 36, 18, 0, 1);
    gfx_circle(rtl ? x + width - 18 : x + 18, 309, 4.5f, ACC2);
    text_draw(label, rtl ? x + width - 34 : x + 34, 309 - text_line_height(22) / 2, 22, 600,
              WHITE_A(246), 0, width - 50, ALIGN_START);
    hit_act(x, 284, width, 50, status_click, 0, 0);
    right -= width + 28;
  }
  float fw = fminf(820, text_width(facts, 23, 500, 0));
  if (fw > 0)
    text_draw(facts, rtl ? SB_W - right : right, 309 - text_line_height(23) / 2, 23, 500,
              WHITE_A(218), 0, fw + 2, rtl ? ALIGN_LEFT : ALIGN_RIGHT);
  float titleW = right - fw - (RAIL_X + pad) - 28;
  if (titleW > 40)
    text_draw(o->it.name, rtl ? SB_W - RAIL_X - pad : RAIL_X + pad, 309 - text_line_height(27) / 2, 27, 650,
              WHITE_A(250), 0, titleW, ALIGN_START);
}
static void header_draw(void) {
  int rtl = app_rtl();
  float edge = RAIL_X;
  char runtime[96];
  if (L.limit) {
    char n[12];
    snprintf(n, sizeof n, "%d", limits[L.limit]);
    snprintf(runtime, sizeof runtime, "≤ %s", T1("{m}min", "m", n));
  } else
    snprintf(runtime, sizeof runtime, "%s", T("Any runtime"));
  const char *labels[] = { T(statusLabel[L.status]), runtime, T("Pick for tonight"), T("TV Mix"), T("Release calendar") };
  const char *icons[] = { NULL, NULL, "g_spark", "shuffle", "lib_calendar" };
  int first = L.nuvio ? FILTER_STATUS : FILTER_RUNTIME;
  int px = 26;
  float widths[CALENDAR + 1];
  float available = SB_W - 2 * RAIL_X - fminf(text_width(T("My List"), 44, TEXT_DISPLAY, -0.8f), 305) - 40;
  float total;
  for (;; px -= 2) {
    total = 0;
    for (int i = CALENDAR; i >= first; i--) {
      /* Reserve the focused label's weight before moving the highlight. */
      widths[i] = fmaxf(text_width(labels[i], px, 500, 0), text_width(labels[i], px, 650, 0)) +
                  (icons[i] ? 42 : 0) + 64;
      total += widths[i];
    }
    if (total <= available || px <= 22)
      break;
  }
  float shrink = fminf(1, available / total);
  for (int i = CALENDAR; i >= first; i--) {
    const char *label = labels[i];
    float icon = icons[i] ? 42 : 0;
    float width = widths[i] * shrink - 16;
    float x = rtl ? edge : SB_W - edge - width;
    int active = L.zone == 2 && L.header == i && !topNav.active;
    int selected = (i == FILTER_STATUS && L.status) || (i == FILTER_RUNTIME && L.limit);
    uint32_t ink = active ? NOIR_INK : WHITE_A(242);
    uint32_t iconInk = active ? NOIR_INK : ACC2;
    noir_pill(x, 116, width, PILL_H, PILL_H / 2, active, selected);
    if (icon)
      icon_draw(icons[i], rtl ? x + width - 54 : x + 24, 131, 30, iconInk);
    text_draw(label, rtl ? x + width - 24 - icon : x + 24 + icon, 146 - text_line_height(px) / 2, px,
              active ? 650 : 500, ink, 0, width - icon - 46, ALIGN_START);
    hit_add(x, 116, width, PILL_H, header_focus, NULL, i, 0);
    edge += width + 16;
  }
  text_draw(T("My List"), rtl ? SB_W - RAIL_X : RAIL_X, 118, 44, TEXT_DISPLAY, WHITE_A(255), -0.8f, SB_W - edge - RAIL_X,
            ALIGN_START);
}
static void draw(void) {
  int rtl = app_rtl();
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  header_draw();
  focused_facts();
  /* the rail: pills under the buttons */
  float nx = L.zone == 0 ? nudge_x(&L.nudge) : 0, ny = L.zone == 0 ? nudge_y(&L.nudge) : 0;
#define RX(px, w) (rtl ? SB_W - RAIL_X - (px) - (w) : RAIL_X + (px))
  {
    const Pill *ps[2] = { &L.pc, &L.ps };
    for (int k = 0; k < 2; k++) {
      const Pill *p = ps[k];
      if (p->a.v > 0.001f) {
        gfx_opacity_push(p->a.v);
        noir_pill(RX(p->x.v, p->w.v), RAIL_Y, p->w.v, PILL_H, PILL_H / 2, 0, k == 0);
        gfx_opacity_pop();
      }
    }
  }
  if (L.pf.a.v > 0.001f) {
    float pk = L.press.on ? (timer_x(&L.press) < 0.36f ? 1 - 0.04f * timer_x(&L.press) / 0.36f
                                                       : 0.96f + 0.04f * (timer_x(&L.press) - 0.36f) / 0.64f)
                          : 1; /* OK: the highlight gives under the press */
    float px = RX(L.pf.x.v, L.pf.w.v) + nx;
    gfx_opacity_push(L.pf.a.v);
    gfx_scale_push(pk, pk, px, RAIL_Y + PILL_H / 2);
    noir_pill(px, RAIL_Y + ny, L.pf.w.v, PILL_H, PILL_H / 2, 1, 0);
    gfx_scale_pop();
    gfx_opacity_pop();
  }
  for (int i = 0; i < NB; i++) {
    int f = L.zone == 0 && i == L.ri, open = is_open(i);
    float w = L.bw[i].v > 1 ? L.bw[i].v : btn_w(i), x = RX(L.bx[i].v, w), bxn = f ? nx : 0, byn = f ? ny : 0;
    hit_add(x, RAIL_Y, w, PILL_H, rail_focus, NULL, i, 0);
    (void)open;
    uint32_t fg = f ? NOIR_INK : WHITE_A(238);
    float pad = 18, ty = RAIL_Y + PILL_H / 2 - text_line_height(L.railPx) / 2.0f + byn;
    if (i == NB - 1) { /* the sort: its icon, then the order in words (OK moves to the next order) */
      icon_draw("lib_sort", (rtl ? x + w - 24 - 30 : x + 24) + bxn, RAIL_Y + 15 + byn, 30, f ? NOIR_INK : ACC2);
      pad = 24 + 30 + 10;
    }
    gfx_clip_push(x, RAIL_Y, w, PILL_H);
    float tx = (rtl ? x + w - pad : x + pad) + bxn;
    float tw = text_draw(L.lbl[i], tx, ty, L.railPx, f ? 650 : 500, fg, 0, 0, al);
    if (i < NF)
      text_draw(L.cnt[i], rtl ? tx - tw - 10 : tx + tw + 10, ty, L.railPx, 500,
                f ? NOIR_INK_SUB : col_alpha(fg, 0.6f), 0, 0, al);
    gfx_clip_pop();
  }
#undef RX
  /* the grid: the focused row on top, the rows around it */
  gfx_clip_push(34, GRID_TOP, SB_W - 34, SB_H - GRID_TOP);
  if (!L.n) {
    float y = GRID_TOP + 330;
    int any = L.nall > 0;
    empty_art(SB_ART_EMPTY_LIST, SB_W / 2, y - 280, 340);
    text_draw(any ? T("Nothing here yet") : T("Your library is empty."), SB_W / 2, y, 40, TEXT_DISPLAY,
              WHITE_A(243), 0, SB_W - 96, ALIGN_CENTER);
    text_draw_wrapped(any ? T("Try another filter") : T("Hold OK on any title (or use + Library) to add it here."),
                      SB_W / 2, y + text_line_height(40) + 12, 1240, 3, 27, TEXT_READING, WHITE_A(194), 0,
                      ALIGN_CENTER, 38);
  }

  float gy = L.gridY.v;
  int r0 = (int)(-gy / LROWH + 0.5f), fr = L.idx / COLS, rows = (L.n + COLS - 1) / COLS;
  float gx = L.zone == 1 ? nudge_x(&L.nudge) : 0, gyn = L.zone == 1 ? nudge_y(&L.nudge) : 0, y0;
  float rk = L.remAt > 0 ? (float)((app_now() - L.remAt) / 0.4) : 1;
  int rem = rk < 1;
  if (rem)
    rk = 1 - powf(1 - rk, 3);
  else
    L.remAt = 0;
  if (rem) {
    int j = L.remIdx;
    float sx = col_x(j % COLS), sy = ROW0_Y + (j / COLS) * LROWH + gy,
          s = 0.86f + 0.14f * (1 - rk); /* the one taken out, fading and shrinking where it was */
    gfx_opacity_push(1 - rk);
    gfx_scale_push(s, s, sx + LW / 2, sy + LH / 2);
    draw_card(&L.remIt, sx, sy, 0);
    gfx_scale_pop();
    gfx_opacity_pop();
  }
  for (int pass = 0; pass < 2; pass++) /* the focused poster last, over its neighbours as it grows */
    for (int r = r0 - 1; r < rows; r++) {
      if (r < 0)
        continue;
      float y = ROW0_Y + r * LROWH + gy;
      if (y > SB_H)
        break;
      if (y + LH < GRID_TOP)
        continue;
      int near = r >= fr - 1 && r <= fr + 3;
      for (int c = 0; c < COLS; c++) {
        int i = r * COLS + c;
        if (i >= L.n)
          break;
        const LibIt *o = at(i);
        float x = col_x(c);
        if (rem && i >= L.remIdx) {
          int j = i + 1;
          float ox = col_x(j % COLS), oy = ROW0_Y + (j / COLS) * LROWH + gy;
          x = ox + (x - ox) * rk;
          y0 = oy + (y - oy) * rk;
        } else
          y0 = y; /* (one taken out before it: from its old place to its new one) */
        int isF = L.zone == 1 && i == L.idx;
        if (isF != pass)
          continue;
        hit_add(x, y0, LW, LH, card_focus, NULL, i, 0);
        float ia = 1, iy = 0;
        if (L.gridIn.on) {
          float t = L.gridIn.t - (c < 4 ? c * 0.03f : 0.12f);
          float k = clampf(t / 0.3f, 0, 1);
          k = 1 - powf(1 - k, 5);
          ia = k;
          iy = 26 * (1 - k);
        }
        if (ia < 1)
          gfx_opacity_push(ia);
        float hold = isF ? app_hold_progress() : 0;
        unsigned long long lk = lift_key(&L, i);
        gfx_offset_push(isF ? gx : 0, (isF ? gyn : 0) + iy);
        lift_begin(lk, isF, hold, x, y0, LW, LH, CARD_R);
        draw_card(o, x, y0, isF || near);
        if (hold > 0)
          hold_trace_draw(x, y0, LW, LH, CARD_R, ease_apply(EASE_IN_OUT, hold));
        lift_end(lk, x, y0, LW, LH, CARD_R);
        gfx_offset_pop();
        if (ia < 1)
          gfx_opacity_pop();
      }
    }
  gfx_clip_pop();
}
static int origin(float *x, float *y) {
  if (L.zone != 1 || !L.n || topNav.active)
    return 0;
  int c = L.idx % COLS, r = L.idx / COLS;
  *x = col_x(c) + LW / 2;
  *y = ROW0_Y + r * LROWH + L.gridY.v + LH / 2;
  return 1;
}
#ifndef SB_LIB_TEST
Screen libScreen = { enter, NULL, key, tick, draw, focused, NULL, NULL, origin };
#endif

/* ---- phones (screens/phone_lib.c): the same titles, filters and orders, read as data ---- */
void lib_ph_refresh(void) {
  lib_series_warm();
  lib_meta_moved();
  if (!L.built || L.ver != lib_version() || L.scope != store_scope_serial()) {
    L.built = 1;
    reload();
  }
}
int lib_ph_count(void) {
  return L.n;
}
const Item *lib_ph_item(int i) {
  const LibIt *o = at(i);
  return o ? &o->it : NULL;
}
int lib_ph_filter(void) {
  return L.tab;
}
void lib_ph_set_filter(int f) {
  if (f >= 0 && f < NF && f != L.tab) {
    L.tab = f;
    render();
  }
}
int lib_ph_filters(const char **labels, int *counts, int max) {
  int n = 0;
  for (int i = 0; i < NF && n < max; i++) {
    labels[n] = T(F_LB[i]);
    counts[n] = L.counts[i];
    n++;
  }
  return n;
}
int lib_ph_sort(void) {
  return sort_key();
}
void lib_ph_next_sort(void) {
  int si = (sort_key() + 1) % SORTS;
  store_set("libSort", S_KEY[si]);
  render();
}
const char *lib_ph_sort_label(void) {
  return T(S_LB[sort_key()]);
}
