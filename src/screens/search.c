/* Search shows suggestions and results alongside the platform's available text input.
   IMDb answers first, then the installed catalogues. */
#include "screens/search.h"
#include "core/keys.h"
#include "core/store.h"
#include "core/recent.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "screens/art.h"
#include "ui/text.h"
#include "ui/img.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "ui/tedit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/hit.h"
#include "core/httpd.h"
#include "core/tmdb.h"
#include "ui/qr.h"
#include "core/net.h"
#include "platform/plat.h"
#include "core/form.h"
#include "core/gamepad.h"
#if SB_WEBOS
#include "platform/webos/search_ime.h"
static int manualKeys, echoKey;
static double echoUntil;
#endif

#define SKEYS SEARCH_KEYS
#define NK SEARCH_NK
#define SMAX 24
#define NCAT 16
#define SGC 4
#define SPITCH 450.0f /* poster, focus lift and two lines for names of sequels */
#define LEFT_X 72.0f
#define TOP_Y 132.0f
#define RIGHT_X (72.0f + 620)
#define GRID_W (SB_W - 72 - RIGHT_X)
enum { QUERY_FIELD = 3, HISTORY };
static Recent recent;
static int recentOff, recentIdx, recentDelete;
static unsigned searchScope;
static void history_save(void) {
  cJSON *a = cJSON_CreateArray();
  if (!a)
    return;
  for (int i = 0; i < recent.n; ++i)
    cJSON_AddItemToArray(a, cJSON_CreateString(recent.q[i]));
  store_set_node("searchHistory", a);
}
static void history_add(const char *q) {
  if (recentOff || !q[0] || searchScope != store_scope_serial())
    return;
  if (recent.n && !strcmp(recent.q[0], q))
    return; /* Submitting the query may have saved it before a poster was opened. */
  recent_commit(&recent, q);
  history_save();
}
static int history_last(void) {
  return recent.n ? recent.n + 1 : 0; /* Clear all when populated, then the history switch */
}
static struct {
  int zone; /* 0 keyboard, 1 suggestions, 2 results, 3 native input field */
  int kr, kc, si, ri;
  char q[48];
  unsigned tok;
  int built;
  ItemList items;
  char sug[6][128];
  int nsug;
  int loading, final;
  ItemList top, cat[NCAT];
  int topDone, ncat, catDone[NCAT], topFail, catFail[NCAT], allFailed;
  double liveAt, catAt;
  int livePending, catPending;
  Tween kfx, kfy, kfw, caretX;
  double caretAt;
  int caretSeen; /* (the text cursor's glide and breath) */
  Tween sugX;
  Ring ring;
  Tween gridY;
  Timer1 in;
  Timer1 gridIn;
  Nudge nudge;
  int kfShown;
  int drawn; /* a search ran once: the hint line speaks from then on */
  char qrUrl[300];
  int qrOk;
  double qrAt, typedAt;
  int seq; /* most recent phone query seen during this visit */
  int focusResults; /* explicitly submitted while results were still loading */
  char pu[SMAX][512]; /* each result's poster address, resolved when the results change */
  unsigned reqSug,
      reqCat[NCAT]; /* the requests out for the query asked (dropped from their queues when a newer one is asked) */
  char askedQ[48]; /* the query those answers are for */
  int catGone; /* its catalogs were asked (until then it is not whole) */
  int tImdb, tFirst, tCats, tSlow, slowC,
      nEmpty; /* for the one line each search leaves in the log (ms after the last key) */
} S;
#define TYPE_PAUSE 0.15 /* IMDb is asked once the typing pauses this long (it answers in ~0.2 s and costs little) */
#define CAT_PAUSE \
  0.35 /* the catalogs (up to 16 addons) once it pauses this long: not on every letter of a word being typed */
/* SB_SLOWLOG: how long each part of a search took, counted from the key that made the query */
static double qAt;
static int qLogged;
static int slowlog(void) {
  static int v = -1;
  if (v < 0)
    v = getenv("SB_SLOWLOG") != NULL;
  return v;
}
#define SSTAT(...)                                                          \
  do {                                                                      \
    if (slowlog()) {                                                        \
      fprintf(stderr, "[sstat] +%4d ms ", (int)((app_now() - qAt) * 1000)); \
      fprintf(stderr, __VA_ARGS__);                                         \
      fputc('\n', stderr);                                                  \
    }                                                                       \
  } while (0)
/* the keyboard (search.h): where each row starts in SEARCH_KEYS, and how far in it sits, in keys */
static const int KROW0[SEARCH_KROWS + 1] = { 0, 10, 20, 29, 36 };
static const float KOFF[SEARCH_KROWS] = { 0, 0, 0.5f, 1.0f };
int search_key_row_len(int r) {
  return r < SEARCH_KROWS ? KROW0[r + 1] - KROW0[r] : 3;
}
int search_key_index(int r, int c) {
  return r < SEARCH_KROWS ? KROW0[r] + c : NK + c;
}
void search_key_rc(int ki, int *r, int *c) {
  if (ki >= NK) {
    *r = SEARCH_KROWS;
    *c = ki - NK;
    return;
  }
  int k = 0;
  while (k + 1 < SEARCH_KROWS && ki >= KROW0[k + 1])
    k++;
  *r = k;
  *c = ki - KROW0[k];
}
void search_key_pos(int ki, float *x, float *y, float *w) {
  int r, c;
  search_key_rc(ki, &r, &c);
  if (r < SEARCH_KROWS) {
    *x = (KOFF[r] + c) * SEARCH_KPITCH;
    *w = SEARCH_KW;
  } else {
    float bw = (9 * SEARCH_KPITCH + SEARCH_KW - 2 * 8) / 3;
    *x = c * (bw + 8);
    *w = bw;
  } /* Space, Backspace, Clear: a third each */
  *y = r * SEARCH_KROWH;
}
static int rows_of(void) {
  return SEARCH_KROWS;
}
static int key_at(int r, int c) {
  return search_key_index(r, c);
}
/* Up or Down: the key in row r whose middle is nearest mx */
static int key_near(int r, float mx) {
  int best = 0;
  float bd = 1e9f;
  for (int c = 0; c < search_key_row_len(r); c++) {
    float x, y, w;
    search_key_pos(search_key_index(r, c), &x, &y, &w);
    float d = fabsf(x + w / 2 - mx);
    if (d < bd) {
      bd = d;
      best = c;
    }
  }
  return best;
}
static void live(void);
/* ---- the searches of this session, kept in memory: Backspace and a query typed again show their results at once ----
 */
typedef struct {
  char q[48];
  Item *items;
  int n;
  char sug[6][128];
  int nsug;
  double at;
} SMem;
static SMem smem[12];
static int smemN = -1;
static void q_key(const char *q, char *out, size_t cap) { /* trimmed, lower case */
  while (*q == ' ')
    q++;
  size_t n = 0;
  for (; *q && n + 1 < cap; q++)
    out[n++] = (*q >= 'A' && *q <= 'Z') ? *q + 32 : *q;
  while (n && out[n - 1] == ' ')
    n--;
  out[n] = 0;
}
static void smem_put(const char *q, const ItemList *l) {
  if (smemN < 0) {
    int mb = plat_mem_total_mb();
    smemN = mb > 0 && mb < 1200 ? 6 : 12;
  } /* about 85 KB each; a Firestick keeps half */
  char k[48];
  q_key(q, k, sizeof k);
  if (!*k || !l->n)
    return;
  int at = 0;
  for (int i = 0; i < smemN; i++) {
    if (!strcmp(smem[i].q, k)) {
      at = i;
      break;
    }
    if (smem[i].at < smem[at].at)
      at = i;
  } /* the same query, else the oldest */
  SMem *m = &smem[at];
  free(m->items);
  m->items = malloc(l->n * sizeof(Item));
  if (!m->items)
    return;
  memcpy(m->items, l->items, l->n * sizeof(Item));
  m->n = l->n;
  snprintf(m->q, sizeof m->q, "%s", k);
  memcpy(m->sug, S.sug, sizeof m->sug);
  m->nsug = S.nsug;
  m->at = app_now();
}
static const SMem *smem_get(const char *q) {
  char k[48];
  q_key(q, k, sizeof k);
  if (!*k)
    return NULL;
  for (int i = 0; i < 12; i++)
    if (smem[i].items && !strcmp(smem[i].q, k) && app_now() - smem[i].at < 600)
      return &smem[i];
  return NULL;
} /* (10 minutes) */
/* a name holding every word of the query (any case): what is kept on screen while the new answers are on their way */
static int ci_has(const char *s, const char *w, size_t L) {
  for (; *s; s++)
    if (!strncasecmp(s, w, L))
      return 1;
  return 0;
}
static int name_fits(const char *name, const char *q) {
  for (const char *p = q; *p;) {
    while (*p == ' ')
      p++;
    const char *e = p;
    while (*e && *e != ' ')
      e++;
    if (e > p && !ci_has(name, p, (size_t)(e - p)))
      return 0;
    p = e;
  }
  return 1;
}
static void results_draw_state(void);
static void keep_fitting(void) {
  int k = 0;
  for (int i = 0; i < S.items.n; i++)
    if (name_fits(S.items.items[i].name, S.q)) {
      if (k != i) {
        S.items.items[k] = S.items.items[i];
        memcpy(S.pu[k], S.pu[i], sizeof S.pu[k]);
      }
      k++;
    }
  S.items.n = k;
  int j = 0;
  for (int i = 0; i < S.nsug; i++)
    if (name_fits(S.sug[i], S.q)) {
      if (j != i)
        memcpy(S.sug[j], S.sug[i], sizeof S.sug[j]);
      j++;
    }
  S.nsug = j;
  results_draw_state();
}
static void cancel_asked(void) {
  if (S.reqSug)
    net_cancel_queued(S.reqSug);
  S.reqSug = 0;
  for (int c = 0; c < S.ncat && c < NCAT; c++) {
    if (S.reqCat[c])
      net_cancel_queued(S.reqCat[c]);
    S.reqCat[c] = 0;
  }
}
static void history_profile(void) {
  if (searchScope == store_scope_serial())
    return;
  searchScope = store_scope_serial();
  cancel_asked();
  unsigned tok = S.tok + 1;
  itemlist_clear(&S.items);
  itemlist_clear(&S.top);
  for (int i = 0; i < NCAT; ++i)
    itemlist_clear(&S.cat[i]);
  memset(&S, 0, sizeof S);
  S.tok = tok;
  for (int i = 0; i < 12; i++)
    free(smem[i].items);
  memset(smem, 0, sizeof smem);
  recent = (Recent){0};
  recentIdx = recentDelete = 0;
  recentOff = !strcmp(store_get("searchHistoryOff", "false"), "true");
  const cJSON *a = store_node("searchHistory");
  if (!recentOff && cJSON_IsArray(a)) {
    int n = cJSON_GetArraySize(a);
    for (int i = (n < RECENT_MAX ? n : RECENT_MAX) - 1; i >= 0; --i) {
      const cJSON *v = cJSON_GetArrayItem(a, i);
      if (cJSON_IsString(v))
        recent_commit(&recent, v->valuestring);
    }
  }
}
static int from_memory(void) {
  const SMem *m = smem_get(S.q);
  if (!m)
    return 0;
  cancel_asked();
  S.tok++;
  itemlist_clear(&S.top);
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  S.ncat = 0;
  S.livePending = S.catPending = 0;
  itemlist_clear(&S.items);
  S.items.items = malloc(m->n * sizeof(Item));
  if (!S.items.items)
    return 0;
  memcpy(S.items.items, m->items, m->n * sizeof(Item));
  S.items.n = m->n;
  for (int i = 0; i < m->n && i < SMAX; i++)
    sb_poster_of(&S.items.items[i], S.pu[i], sizeof S.pu[i]);
  memcpy(S.sug, m->sug, sizeof S.sug);
  S.nsug = m->nsug;
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.topDone = 1;
  S.topFail = 0;
  S.allFailed = 0;
  S.final = 1;
  S.loading = 0;
  S.drawn = 1;
  timer_start(&S.gridIn, 0.3f);
  results_draw_state();
  qLogged |= 5;
  SSTAT("from memory, %d results", m->n);
  return 1;
}
static size_t query_prefix(const char *text, size_t limit) {
  size_t len = strnlen(text, limit);
  while (len && ((unsigned char)text[len] & 0xc0) == 0x80)
    len--;
  return len;
}
static void copy_query(const char *query) {
  size_t len = query_prefix(query, 40);
  memcpy(S.q, query, len);
  S.q[len] = 0;
}
static void set_q(const char *q) {
  S.focusResults = 0;
  if (S.zone == HISTORY)
    S.zone = 0;
  copy_query(q);
  qAt = app_now();
  qLogged = 0;
  if (!S.q[0]) {
    /* Invalidate any replies still in flight before showing history. */
    S.livePending = S.catPending = 0;
    live();
    return;
  }
  if (from_memory())
    return;
  keep_fitting();
  S.liveAt = app_now() + TYPE_PAUSE;
  S.livePending = 1;
  S.catPending = 0;
} /* (live() asks for the catalogs again) */
static void type_key(int ki) {
  char q[64];
  snprintf(q, sizeof q, "%s", S.q);
  size_t n = strlen(q);
  if (ki < NK) {
    if (n < 40) {
      q[n] = SKEYS[ki];
      q[n + 1] = 0;
    }
  } else if (ki == NK) {
    if (n && n < 40 && q[n - 1] != ' ') {
      q[n] = ' ';
      q[n + 1] = 0;
    }
  } /* space */
  else if (ki == NK + 1) {
    if (n) {
      n--;
      while (n && ((unsigned char)q[n] & 0xc0) == 0x80)
        n--;
      q[n] = 0;
    }
  } /* backspace */
  else if (ki == NK + 2)
    q[0] = 0; /* clear */
  set_q(q);
}
/* a keyboard: typed text goes straight into the query, Backspace ("\b") takes off a character; Enter after typing goes
   to the results instead of pressing the on-screen key under the highlight */
static int kbTyped;
static int nativeTyped; /* text came in since the system keyboard was opened */
static int native_field(void) {
#if SB_WEBOS
  return 1;
#elif SB_SEARCH_IME
  return !form_touch() && SDL_HasScreenKeyboardSupport();
#else
  return 0;
#endif
}
static int show_keys(void) {
#if SB_WEBOS
  return manualKeys;
#elif SB_KEYS_NEED_GAMEPAD
  return gamepad_connected();
#else
  return 1;
#endif
}
/* the query box is the focus target (zone 3), not a row of keys: the system keyboard types it, or no keys are shown */
static int query_is_field(void) {
  return native_field() || !show_keys();
}
#if SB_WEBOS
/* Only explicit Search actions request the system keyboard. Returning from a
   title or moving the pointer over the Search tab keeps the previous focus. */
void search_open_keyboard(void) {
  echoKey = S.focusResults = kbTyped = 0;
  S.zone = QUERY_FIELD;
  manualKeys = 0;
  if (!webos_ime_open(S.q, app_now())) {
    manualKeys = 1;
    S.zone = 0;
  }
}
#endif
static void native_input(void) {
#if SB_WEBOS
  search_open_keyboard();
#else
  SDL_Rect rect = { 0, 0, 10, 10 };
  SDL_SetTextInputRect(&rect);
  nativeTyped = 0;
  SDL_StartTextInput();
#endif
}
static void focus_results(void) {
  S.focusResults = !S.items.n && S.loading;
  if (S.items.n) {
    S.zone = 2;
    S.ri = 0;
  }
}
static void submit_query(void) {
  history_add(S.q);
  kbTyped = 0;
  search_now();
  focus_results();
}

/* Select All picks the whole query (the arrows here move over the keys, so there is no caret): the next typed text or
   Backspace replaces it, Copy and Cut take it. It holds only while the query is as it was when it was picked */
static char qSelQ[64];
static int qSel;
static int sel_on(void) {
  return qSel && S.q[0] && !strcmp(qSelQ, S.q);
}
static void text_in(const char *s) {
#if SB_WEBOS
  if (webos_ime_active())
    return; /* The same key can arrive as a text_model commit and an SDL event. */
#endif
  if (S.zone == HISTORY)
    S.zone = 0;
  if (s[0] == '\b') {
    if (sel_on()) {
      set_q("");
      kbTyped = 1;
      return;
    }
    type_key(NK + 1);
    kbTyped = 1;
    return;
  }
  char q[64];
  size_t n = sel_on() ? 0 : strlen(S.q), m = 0;
  while (m < 40 - n && (unsigned char)s[m] >= ' ')
    m++;
  m = query_prefix(s, m);
  if (!m)
    return;
  snprintf(q, sizeof q, "%.*s%.*s", (int)n, S.q, (int)m, s);
  set_q(q);
  S.zone = (native_field() && SDL_IsTextInputActive()) || !show_keys() ? QUERY_FIELD : 0; /* (a hardware keyboard on
                                                                                             Android TV still lands on the keys) */
  kbTyped = 1;
  nativeTyped = 1;
}
static int edit(int cmd) {
  char c[256];
  switch (cmd & ~TE_SEL) {
  case TE_PROBE:
    return 1;
  case TE_SELALL:
    if (S.q[0]) {
      qSel = 1;
      snprintf(qSelQ, sizeof qSelQ, "%s", S.q);
    }
    return 1;
  case TE_COPY:
  case TE_CUT:
    if (sel_on()) {
      SDL_SetClipboardText(S.q);
      if ((cmd & ~TE_SEL) == TE_CUT)
        text_in("\b");
    }
    return 1;
  case TE_PASTE: {
    if (!tedit_clipboard(c, sizeof c))
      return 1;
    size_t room = sel_on() ? 40 : 40 - strlen(S.q), m = strlen(c);
    if (m > room) { /* what fits, whole characters */
      m = room;
      while (m && ((unsigned char)c[m] & 0xc0) == 0x80)
        m--;
      c[m] = 0;
    }
    if (m)
      text_in(c);
    return 1;
  }
  case TE_BACKSPACE:
    text_in("\b");
    return 1;
  case TE_DELETE:
    if (sel_on())
      text_in("\b");
    return 1;
  case TE_DEL_LINE:
    set_q("");
    return 1;
  case TE_DEL_WORD: { /* the last word, or the whole selection (Command+A first) */
    if (sel_on()) {
      text_in("\b");
      return 1;
    }
    char q[64];
    snprintf(q, sizeof q, "%s", S.q);
    size_t n = strlen(q);
    while (n && q[n - 1] == ' ')
      n--;
    while (n && q[n - 1] != ' ')
      n--;
    q[n] = 0;
    set_q(q);
    return 1;
  }
  default:
    return 0; /* (the arrows move over the keys) */
  }
}
void search_start_typing(const char *s) {
#if SB_WEBOS
  webos_ime_close();
#endif
  history_profile();
  S.q[0] = 0;
  qSel = 0;
  text_in(s);
} /* (typing on a tab opened Search) */
static void results_draw_state(void) {
  if (S.ri >= S.items.n)
    S.ri = S.items.n ? S.items.n - 1 : 0;
  if (S.si >= S.nsug)
    S.si = S.nsug ? S.nsug - 1 : 0;
  if (S.zone == 2 && !S.items.n)
    S.zone = 0;
  if (S.zone == 1 && !S.nsug)
    S.zone = 0;
  if (S.zone == 0 && !show_keys())
    S.zone = QUERY_FIELD; /* (no keys drawn: a gamepad was unplugged, or the focus came back from the results) */
}
/* the same title from two sources (an IMDb id and another addon's id): the same kind, name and year */
static int same_title(const Item *a, const Item *b) {
  return !strcmp(a->id, b->id) ||
         (!strcmp(a->type, b->type) && !strcasecmp(a->name, b->name) && !strncmp(a->metaLine, b->metaLine, 4));
}
/* a notice an addon sends as a result (its search failing, a missing key): not a title. Its id says so, or a name
   saying so on an id that is no title's */
static int has_word(const char *s, const char *const *w, int n) { /* w lower-case */
  for (int i = 0; i < n; i++) {
    size_t L = strlen(w[i]);
    for (const char *p = s; *p; p++)
      if (!strncasecmp(p, w[i], L))
        return 1;
  }
  return 0;
}
static int notice_item(const Item *it) {
  static const char *const ID[] = { "error", "unavailable", "notice", "placeholder", "failed" },
                           *NM[] = { "unavailable", "error", "failed", "api key", "not configured", "try again" };
  static const char *const TP[] = { "tt", "tmdb:", "tvdb:", "kitsu:", "mal:", "anilist:", "anidb:", "imdb" };
  if (has_word(it->id, ID, 5))
    return 1;
  for (int i = 0; i < 8; i++)
    if (!strncmp(it->id, TP[i], strlen(TP[i])) && (i || (it->id[2] >= '0' && it->id[2] <= '9')))
      return 0;
  return has_word(it->name, NM, 6);
}
static void merge(void) {
  Item *out = calloc(SMAX, sizeof(Item));
  if (!out) {
    S.focusResults = S.loading = 0;
    S.allFailed = !S.items.n;
    return;
  }
  int n = 0;
#define ADD(it)                          \
  do {                                   \
    int dup = notice_item(it);           \
    for (int d = 0; d < n; d++)          \
      if (same_title(&out[d], (it)))     \
        dup = 1;                         \
    if (!dup && (it)->id[0] && n < SMAX) \
      out[n++] = *(it);                  \
  } while (0)
  for (int i = 0; i < S.top.n && n < SMAX; i++)
    ADD(&S.top.items[i]);
  for (int j = 0; j < 40 && n < SMAX; j++)
    for (int c = 0; c < S.ncat && n < SMAX; c++)
      if (j < S.cat[c].n)
        ADD(&S.cat[c].items[j]); /* the catalogs take turns */
#undef ADD
  if (strcmp(S.askedQ, S.q)) {
    int k = 0;
    for (int i = 0; i < n; i++)
      if (name_fits(out[i].name, S.q))
        out[k++] = out[i];
    n = k;
  } /* typed on since: what still fits */
  int changed = n != S.items.n;
  for (int i = 0; !changed && i < n; i++)
    if (strcmp(out[i].id, S.items.items[i].id))
      changed = 1;
  /* IMDb and catalogues can finish in either order. Keep the selected
     poster under OK even if a new row arrives ahead of it. */
  if (changed && S.zone == 2 && S.ri < S.items.n) {
    const Item *selected = &S.items.items[S.ri];
    for (int i = 0; i < n; ++i)
      if (same_title(selected, &out[i])) {
        S.ri = i;
        break;
      }
  }
  itemlist_clear(&S.items);
  S.items.items = out;
  S.items.n = n;
  for (int i = 0; i < n; i++)
    sb_poster_of(&out[i], S.pu[i], sizeof S.pu[i]);
  if (changed && n)
    timer_start(&S.gridIn, 0.3f); /* new results fade in */
  int all = S.topDone && S.catGone;
  for (int c = 0; c < S.ncat; c++)
    all = all && S.catDone[c];
  S.final = all;
  S.loading = !S.final;
  int mine = !strcmp(S.askedQ, S.q); /* answers for the query on screen (not one typed over since) */
  if (mine && n && !(qLogged & 4)) {
    qLogged |= 4;
    S.tFirst = (int)((app_now() - qAt) * 1000);
    SSTAT("first results on screen, %d", n);
  }
  if (mine && all && !(qLogged & 1)) {
    qLogged |= 1;
    SSTAT("all answered, %d results", n);
    /* one line per search, always (Share logs): where the time went, counted from the last key */
    fprintf(
        stderr,
        "[search] took: imdb %d ms, first results %d ms, %d catalogs asked at %d ms, %d empty or failed, slowest %d ms (catalog %d), %d results (%d MB device)\n",
        S.tImdb, S.tFirst, S.ncat, S.tCats, S.nEmpty, S.tSlow, S.slowC, n, plat_mem_total_mb());
  }
  if (mine && all && !S.topFail)
    smem_put(S.q, &S.items);
  int failed = all && S.topFail;
  for (int c = 0; c < S.ncat; c++)
    failed = failed && S.catFail[c];
  S.allFailed = failed && !n; /* every source failed: said in the hint line, never as a card */
  if (mine && S.focusResults && (n || all)) {
    S.focusResults = 0;
    if (SCR == SCR_SEARCH && !topNav.active && !app_overlay)
      focus_results();
  }
  results_draw_state();
}
static void on_sug(ItemList *l, char names[6][128], int nn, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok) {
    if (l)
      itemlist_free(l);
    return;
  }
  itemlist_clear(&S.top);
  S.topFail = !l || l->total < 0;
  if (l) {
    S.top = *l;
    free(l);
  }
  S.nsug = 0;
  for (int i = 0; i < nn && S.nsug < 6; i++) {
    int dup = 0;
    for (int k = 0; k < S.nsug; k++)
      if (!strcasecmp(S.sug[k], names[i]))
        dup = 1;
    if (!dup && names[i][0])
      snprintf(S.sug[S.nsug++], 128, "%s", names[i]);
  }
  SSTAT("imdb %s, %d titles", S.topFail ? "failed" : "answered", S.top.n);
  S.tImdb = (int)((app_now() - qAt) * 1000);
  S.topDone = 1;
  merge();
}
/* a catalog's answer: the query's token above, the catalog's place in the low 5 bits */
static void on_cat(ItemList *l, int cached, void *ud) {
  (void)cached;
  uintptr_t t = (uintptr_t)ud;
  int c = (int)(t & 31);
  if ((unsigned)(t >> 5) != (S.tok & 0x7ffffff) || c >= S.ncat) {
    itemlist_free(l);
    return;
  }
  itemlist_clear(&S.cat[c]);
  S.catFail[c] = !l || l->total < 0;
  if (!S.catFail[c]) {
    int k = 0;
    for (int i = 0; i < l->n; i++)
      if (!notice_item(&l->items[i]))
        k++;
      else
        fprintf(stderr, "[search] catalog %d sent a notice\n", c);
    S.catFail[c] = l->n > 0 && !k;
  } /* only notices: failed too */
  SSTAT("catalog %d %s, %d titles", c, S.catFail[c] ? "failed" : "answered", l ? l->n : 0);
  {
    int t = (int)((app_now() - qAt) * 1000);
    if (t > S.tSlow) {
      S.tSlow = t;
      S.slowC = c;
    }
    if (S.catFail[c] || !l->n)
      S.nEmpty++;
  }
  if (l)
    S.cat[c] = *l;
  free(l);
  S.catDone[c] = 1;
  merge();
}
static void urlenc(const char *s, char *out, size_t cap) {
  size_t o = 0;
  for (; *s && o + 4 < cap; s++) {
    unsigned char c = *s;
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
      out[o++] = c;
    else
      o += snprintf(out + o, cap - o, "%%%02X", c);
  }
  out[o] = 0;
}
static void live(void) {
  char q[48];
  snprintf(q, sizeof q, "%s", S.q);
  char *e = q + strlen(q);
  while (e > q && e[-1] == ' ')
    *--e = 0;
  const char *p = q;
  while (*p == ' ')
    p++;
  cancel_asked();
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.catGone = 0;
  S.tImdb = S.tFirst = S.tCats = S.tSlow = S.nEmpty = 0;
  S.slowC = -1;
  S.tok++;
  itemlist_clear(&S.top); /* No stale suggestions if the new catalogues answer first. */
  S.topDone = 0;
  S.topFail = 0;
  S.allFailed = 0;
  for (int c = 0; c < S.ncat; c++) {
    S.catDone[c] = 0;
    S.catFail[c] = 0;
    itemlist_clear(&S.cat[c]);
  }
  S.ncat = 0;
  S.drawn = 1;
  if (!*p) {
    itemlist_clear(&S.items);
    S.nsug = 0;
    S.loading = 0;
    S.final = 1;
    results_draw_state();
    return;
  }
  S.loading = 1;
  S.final = 0;
  SSTAT("asked imdb");
  S.reqSug = sb_suggest(p, on_sug, (void *)(uintptr_t)S.tok);
  S.catAt = qAt + CAT_PAUSE;
  S.catPending = 1; /* (cat_go at once when the query came whole: a suggestion, the phone, Enter) */
}
static void cat_go(void) {
  char q[48];
  snprintf(q, sizeof q, "%s", S.askedQ);
  char *e = q + strlen(q);
  while (e > q && e[-1] == ' ')
    *--e = 0;
  const char *p = q;
  while (*p == ' ')
    p++;
  CatalogDef defs[NCAT];
  int n = sb_search_defs(p, defs, NCAT);
  if (!n) {
    char enc[200];
    urlenc(p, enc, sizeof enc);
    const char *ty[2] = { "movie", "series" }; /* no installed catalog searches: Cinemeta's */
    for (int i = 0; i < 2; i++) {
      memset(&defs[n], 0, sizeof defs[n]);
      snprintf(defs[n].type, sizeof defs[n].type, "%s", ty[i]);
      snprintf(defs[n].url, sizeof defs[n].url, CINEMETA "/catalog/%s/top/search=%s.json", ty[i], enc);
      n++;
    }
  }
  for (int c = 0; c < S.ncat; c++)
    itemlist_clear(&S.cat[c]);
  S.ncat = n;
  S.catGone = 1;
  S.tCats = (int)((app_now() - qAt) * 1000);
  for (int c = 0; c < n; c++)
    S.catDone[c] = S.catFail[c] = 0;
  SSTAT("asked %d catalog(s)", n);
  int mb = plat_mem_total_mb(), two = !(mb > 0 && mb < 1200); /* a small device (Firestick): its previews' lane keeps no
                                                                 connections, so everything stays on the quick one */
  for (int c = 0; c < n; c++)
    S.reqCat[c] = sb_search_catalog(
        defs[c].url, defs[c].type, 20, two && (c & 1), on_cat,
        (void *)(uintptr_t)(((uintptr_t)(S.tok & 0x7ffffff) << 5) |
                            (uintptr_t)c)); /* else every other one on the previews' lane: idle on Search */
}
static void cat_now(void) {
  if (S.catPending) {
    S.catPending = 0;
    cat_go();
  }
}
/* the QR for typing on the phone, and what arrives from it (asked only while Search is up) */
static void phone_ask(void) {
  if (!SB_PHONE_TYPE || form_touch() || getenv("SB_CLEAN_SHOT"))
    return; /* (a phone types on itself) */
  if (S.qrOk && httpd_search_extend(S.qrUrl))
    return;
  S.qrAt = app_now();
  S.qrOk = httpd_url("", S.qrUrl, sizeof S.qrUrl);
}
/* Whole queries replace the old grid. Only incremental typing should
   keep matching posters from the last search while waiting for results. */
static void replace_query(const char *q) {
  copy_query(q); /* q can point into S.sug */
  qSel = kbTyped = S.focusResults = 0;
  S.zone = show_keys() ? 0 : QUERY_FIELD;
  S.ri = S.si = S.nsug = 0;
  itemlist_clear(&S.items);
  qAt = app_now();
  qLogged = 0;
  S.catPending = 0;
  S.livePending = !from_memory();
}
static void phone_tick(void) {
  double now = app_now();
  if (!SB_PHONE_TYPE)
    return;
  if (!S.qrOk && now - S.qrAt >= 2.5)
    phone_ask(); /* no network address yet: again in a moment */
  if (!S.qrOk || now - S.typedAt < 0.1)
    return;
  S.typedAt = now; /* (a lock and a number: cheap. Every 2 s, as it was, a phone's search started up to 2 s late) */
  char t[96];
  int sq = httpd_typed(S.seq, t, sizeof t);
  if (sq > S.seq) {
    S.seq = sq;
    topnav_leave();
#if SB_WEBOS
    webos_ime_close();
#endif
    app_glow_kick();
    replace_query(t);
    search_now();
    focus_results();
  }
}
/* Search opened: one small request to IMDb and to each searching addon's host, so the lookup and the TLS handshake are
   done before the first letter (the workers share DNS answers and TLS sessions). At most once a minute */
static void warm_done(int st, const unsigned char *b, size_t n, void *ud) {
  (void)st;
  (void)b;
  (void)n;
  (void)ud;
}
static void warm_hosts(void) {
  static double at = -100;
  if (app_now() - at < 60)
    return;
  at = app_now();
  net_get_bg("https://v3.sg.media-imdb.com/suggestion/a/a.json", 5000, warm_done,
             NULL); /* (on the previews' lane: never ahead of a query) */
  CatalogDef d[NCAT];
  int n = sb_search_defs("a", d, NCAT);
  char seen[8][128];
  int ns = 0;
  for (int i = 0; i < n && ns < 8; i++) {
    const char *h = strstr(d[i].path, "://");
    if (!h)
      continue;
    h += 3;
    size_t L = strcspn(h, "/");
    if (L >= 128)
      continue;
    int dup = 0;
    for (int k = 0; k < ns; k++)
      if (strlen(seen[k]) == L && !strncmp(seen[k], h, L))
        dup = 1;
    if (dup)
      continue;
    snprintf(seen[ns++], 128, "%.*s", (int)L, h);
    char u[ADDON_URL_MAX];
    const char *c = strstr(d[i].path, "/catalog/"), *q = strchr(d[i].path, '?');
    snprintf(u, sizeof u, "%.*s/manifest.json%s",
             c   ? (int)(c - d[i].path)
             : q ? (int)(q - d[i].path)
                 : (int)strlen(d[i].path),
             d[i].path, q ? q : "");
    net_get_bg(u, 5000, warm_done, NULL);
  }
}
static void enter(const void *p) {
  (void)p;
  history_profile();
  qSel = 0;
#if SB_WEBOS
  manualKeys = 0;
#endif
  if (!getenv("SB_CLEAN_SHOT"))
    warm_hosts();
  S.zone = (S.zone == 2 && S.items.n) ? 2 : query_is_field() ? QUERY_FIELD : 0;
  timer_start(&S.in, 0.42f);
  results_draw_state();
  if (SB_PHONE_TYPE)
    S.seq = httpd_typed(0, NULL, 0); /* Ignore input sent before this visit. */
  S.typedAt = app_now() - 0.8;
  phone_ask();
}
static void leave(void) {
  S.focusResults = 0;
#if SB_WEBOS
  webos_ime_close();
#else
  if (native_field() && SDL_IsTextInputActive())
    SDL_StopTextInput();
#endif
} /* Search keeps its query and results for when you come back */
static const Item *focused(void) {
  return S.zone == 2 && S.ri < S.items.n ? &S.items.items[S.ri] : NULL;
}
static void open_result(const Item *it) {
  history_add(S.q);
  app_open_item(it);
}
static void history_choose(void) {
  if (recentIdx == history_last()) {
    recentOff = !recentOff;
    store_set("searchHistoryOff", recentOff ? "true" : "false");
    recent = (Recent){0};
  } else if (recentIdx == recent.n) {
    recent = (Recent){0};
  } else if (recentDelete) {
    recent_remove(&recent, recentIdx);
  } else {
    replace_query(recent.q[recentIdx]);
    submit_query();
    return;
  }
  history_save();
  for (int i = 0; i < 12; ++i)
    free(smem[i].items);
  memset(smem, 0, sizeof smem);
  if (recentIdx >= recent.n)
    recentIdx = recent.n ? recent.n - 1 : 0;
  recentDelete = 0;
}
#if SB_WEBOS
static void ime_tick(void) {
  if (!webos_ime_active())
    return;
  char text[41];
  int event = webos_ime_poll(text, app_now());
  if (event && strcmp(text, S.q)) {
    qSel = 0;
    set_q(text);
    S.zone = QUERY_FIELD;
  }
  if (event == IME_SUBMIT || event == IME_DISMISSED) {
    echoKey = event == IME_SUBMIT ? K_OK : K_BACK;
    echoUntil = app_now() + 0.15;
    if (event == IME_SUBMIT)
      submit_query();
  } else if (event == IME_UNAVAILABLE) {
    manualKeys = 1;
    S.zone = 0;
  }
}
static void remote_keys(int a, int b) {
  (void)a;
  (void)b;
  topnav_leave();
  S.focusResults = kbTyped = 0;
  manualKeys = !manualKeys;
  S.zone = manualKeys ? 0 : QUERY_FIELD;
}
/* Intercept before app_back and the result card's long-press handling. */
int search_ime_key(int k, int repeat) {
  if ((k == K_BACK || k == K_YELLOW) && repeat)
    return 1;
  if (echoKey == k && app_now() < echoUntil)
    return 1;
  echoKey = 0; /* After another action even a quick Back is intentional. */
  if (!webos_ime_active() || k == K_EXIT || k == K_GREEN || k == K_RED)
    return 0;
  if (k == K_BACK || k == K_OK || k == K_YELLOW) {
    webos_ime_remote(k == K_OK, app_now());
    ime_tick();
    if (k == K_YELLOW) {
      echoKey = 0;
      remote_keys(0, 0);
    }
  }
  return 1;
}
#endif
static int key(int k) {
  S.focusResults = 0;
  int rows = rows_of(), C = SGC;
  int z0 = S.zone, kr0 = S.kr, kc0 = S.kc, si0 = S.si, ri0 = S.ri;
#if SB_WEBOS
  if (k == K_YELLOW) {
    remote_keys(0, 0);
    return 1;
  }
#else
  if (native_field() && SDL_IsTextInputActive()) {
    if (k == K_OK || k == K_BACK) {
      SDL_StopTextInput();
      if (k == K_OK)
        submit_query();
      return 1;
    }
    /* A D-pad key that gets here was not eaten by the system keyboard: it was dismissed some other way (Android and
       tvOS leave SDL's text input on) or never showed, so the keys must not stay dead until Back.
       "Shown" only counts once text came in: before the first character the flag can be stale (the keyboard is still
       animating in or was dismissed with text input left on), so an arrow then ends the input instead of staying dead.
       Once something was typed the keyboard is really up and the arrow belongs to it. */
    int arrow = k == K_UP || k == K_DOWN || k == K_LEFT || k == K_RIGHT;
    if (!arrow || (nativeTyped && SDL_IsScreenKeyboardShown(SDL_GetKeyboardFocus())))
      return 1;
    SDL_StopTextInput();
  }
#endif
  results_draw_state(); /* (the keys may have gone since the last key) */
  if (S.zone == HISTORY && !S.q[0]) {
    if (k == K_OK)
      history_choose();
    else if (k == K_BACK || (k == K_LEFT && !recentDelete))
      S.zone = query_is_field() ? QUERY_FIELD : 0;
    else if (k == K_UP && recentIdx == 0)
      topnav_focus();
    else if (k == K_DOWN && recentIdx < history_last())
      ++recentIdx;
    else if (k == K_UP && recentIdx)
      --recentIdx;
    else if (k == K_LEFT || k == K_RIGHT)
      recentDelete = k == K_RIGHT;
    if (recentIdx >= recent.n)
      recentDelete = 0;
    return 1;
  }
  if (S.zone == QUERY_FIELD) {
    if (k == K_OK) {
      if (native_field())
        native_input();
      else
        submit_query();
    } else if (k == K_UP) {
      topnav_focus();
    } else if (k == K_DOWN && show_keys()) {
      S.zone = 0;
      S.kr = S.kc = 0;
    } else if (k == K_DOWN || k == K_RIGHT) {
      if (!S.q[0]) {
        S.zone = HISTORY;
        recentIdx = recentDelete = 0;
      } else if (S.nsug) {
        S.zone = 1;
        S.si = 0;
      } else if (S.items.n) {
        S.zone = 2;
        S.ri = 0;
      }
    } else if (k == K_BACK) {
      return 0;
    }
    return 1;
  }
  if (kbTyped && k == K_OK && S.zone == 0) {
    submit_query();
    return 1;
  }
  if (k != K_OK)
    kbTyped = 0;
  if (S.zone == 0) {
    /* the keys keep their left-to-right order in every language, so the arrows move the way they look; the side
       toward the results is the right (the left in a right-to-left language, where the keyboard sits on the right) */
    int rtl = app_rtl(), vk = rtl ? app_mirror_key(k) : k, last = search_key_row_len(S.kr) - 1;
    int out = rtl ? (vk == K_LEFT && S.kc == 0) : (vk == K_RIGHT && S.kc == last);
    float x, y, w;
    search_key_pos(key_at(S.kr, S.kc), &x, &y, &w);
    float mx = x + w / 2;
    if (out) {
      if (!S.q[0]) {
        S.zone = HISTORY;
        recentIdx = recentDelete = 0;
      } else if (S.nsug) {
        S.zone = 1;
        S.si = 0;
      } else if (S.items.n) {
        S.zone = 2;
        S.ri = 0;
      }
    } else if (vk == K_LEFT) {
      if (S.kc > 0)
        S.kc--;
    } else if (vk == K_RIGHT) {
      if (S.kc < last)
        S.kc++;
    } else if (k == K_UP) {
      if (S.kr > 0) {
        S.kr--;
        S.kc = key_near(S.kr, mx);
      } else if (query_is_field()) {
        S.zone = QUERY_FIELD;
      } else {
        topnav_focus();
        return 1;
      }
    } else if (k == K_DOWN) {
      if (S.kr < rows) {
        S.kr++;
        S.kc = key_near(S.kr, mx);
      }
    } else if (k == K_OK)
      type_key(key_at(S.kr, S.kc));
    else if (k == K_BACK)
      return 0;
    if (k != K_OK && z0 == S.zone && kr0 == S.kr && kc0 == S.kc)
      nudge_start(&S.nudge, k); /* the key with its ring */
  } else if (S.zone == 1) {
    if (k == K_LEFT) {
      if (S.si > 0)
        S.si--;
      else
        S.zone = show_keys() ? 0 : QUERY_FIELD;
    } else if (k == K_RIGHT) {
      if (S.si < S.nsug - 1)
        S.si++;
    } else if (k == K_DOWN) {
      if (S.items.n) {
        S.zone = 2;
        S.ri = 0;
      }
    } else if (k == K_UP) {
      topnav_focus();
      return 1;
    } else if (k == K_OK) {
      replace_query(S.sug[S.si]);
      submit_query();
    } else if (k == K_BACK) {
      S.zone = show_keys() ? 0 : QUERY_FIELD;
      return 1;
    }
    if (k != K_OK && z0 == S.zone && si0 == S.si)
      nudge_start(&S.nudge, k);
  } else {
    int r = S.ri / C, c = S.ri % C;
    if (k == K_LEFT) {
      if (c > 0)
        S.ri--;
      else
        S.zone = show_keys() ? 0 : QUERY_FIELD;
    } else if (k == K_RIGHT) {
      if (c < C - 1 && S.ri < S.items.n - 1)
        S.ri++;
    } else if (k == K_UP) {
      if (r > 0)
        S.ri -= C;
      else if (S.nsug)
        S.zone = 1;
      else {
        topnav_focus();
        return 1;
      }
    } else if (k == K_DOWN) {
      if (S.ri + C < S.items.n)
        S.ri += C;
      else if (r < (S.items.n - 1) / C)
        S.ri = S.items.n - 1;
    } else if (k == K_OK) {
      open_result(&S.items.items[S.ri]);
      return 1;
    } else if (k == K_BACK) {
      S.zone = show_keys() ? 0 : QUERY_FIELD;
      return 1;
    }
    if (z0 == S.zone && ri0 == S.ri)
      nudge_start(&S.nudge, k);
  }
  return 1;
}
static void key_rect(int ki, float *x, float *y, float *w) {
  search_key_pos(ki, x, y, w);
  *x += app_rtl() ? SB_W - LEFT_X - 552 : LEFT_X;
  *y += TOP_Y + 76 + 18; /* (on the right in a right-to-left language, the keys in the same order) */
}
/* the text art of the results around the focus, for their pages (drawn there at 520x175): ready when one opens */
static void logos_ahead(void) {
  static double at0;
  double now = app_now();
  if (now - at0 < 0.5 || S.zone != 2)
    return;
  at0 = now;
  for (int i = S.ri - SGC; i <= S.ri + SGC; i++) {
    if (i < 0 || i >= S.items.n)
      continue;
    char lu[512];
    sb_logo_of(&S.items.items[i], lu, sizeof lu);
    if (lu[0])
      img_prefetch_pri(lu, 520, 175);
  }
}
static void tick(float dt) {
#if SB_WEBOS
  ime_tick();
#endif
  {
    static unsigned seen;
    unsigned h = httpd_hits();
    if (h != seen) {
      if (seen && SCR == SCR_SEARCH)
        app_glow_kick();
      seen = h;
    }
  } /* the phone opened the page: the glows feel it */
  logos_ahead();
  timer_tick(&S.in, dt);
  timer_tick(&S.gridIn, dt);
  nudge_tick(&S.nudge, dt);
  tween_tick(&S.kfx, dt);
  tween_tick(&S.caretX, dt);
  tween_tick(&S.kfy, dt);
  tween_tick(&S.kfw, dt);
  tween_tick(&S.sugX, dt);
  ring_tick(&S.ring, dt);
  tween_tick(&S.gridY, dt);
  if (S.livePending && app_now() >= S.liveAt) {
    S.livePending = 0;
    live();
  }
  if (S.catPending && app_now() >= S.catAt) {
    S.catPending = 0;
    cat_go();
  }
  phone_tick();
  int act = !topNav.active;
  float x, y, w;
  key_rect(key_at(S.kr, S.kc), &x, &y, &w);
  if (!S.kfShown) {
    tween_set(&S.kfx, x);
    tween_set(&S.kfy, y);
    tween_set(&S.kfw, w);
    S.kfShown = 1;
  } else {
    tween_to(&S.kfx, x, 0.14f, EASE_OUT);
    tween_to(&S.kfy, y, 0.14f, EASE_OUT);
    tween_to(&S.kfw, w, 0.14f, EASE_OUT);
  }
  int row = S.ri / SGC;
  if (!app_scroll_hold())
    tween_to(&S.gridY, -(row > 0 ? (row - 1) * SPITCH + (S.nsug ? 100 : 40) : 0), 0.3f,
             EASE_OUT); /* (a desktop's hover: the results stay put) */
  if (act && S.zone == 2 && S.ri < S.items.n) {
    float gx = (app_rtl() ? SB_W - RIGHT_X - 236 - (S.ri % SGC) * 272 : RIGHT_X + (S.ri % SGC) * 272),
          gy = row * SPITCH;
    ring_to(&S.ring, gx, gy, 0);
  } else
    ring_hide(&S.ring);
}
static void ptr_off(void) {
  S.focusResults = 0;
  topnav_leave();
}
static void key_focus(int ki, int b) {
  (void)b;
  int kr, kc;
  search_key_rc(ki, &kr, &kc);
  ptr_off();
  if (S.zone != 0 || S.kr != kr || S.kc != kc) {
    S.zone = 0;
    S.kr = kr;
    S.kc = kc;
  }
}
/* A pointer click names a specific key, even when a hardware keyboard
   just typed the query and Enter would normally submit it. */
static void key_activate(int ki, int b) {
  key_focus(ki, b);
  kbTyped = 0;
  type_key(ki);
}
static void sug_focus(int i, int b) {
  (void)b;
  ptr_off();
  if (S.zone != 1 || S.si != i) {
    S.zone = 1;
    S.si = i;
  }
}
static void res_focus(int i, int b) {
  (void)b;
  ptr_off();
  if (S.zone != 2 || S.ri != i) {
    S.zone = 2;
    S.ri = i;
  }
}
static void query_focus(int a, int b) {
  (void)a;
  (void)b;
  ptr_off();
  S.zone = query_is_field() ? QUERY_FIELD : 0;
}
static void query_activate(int a, int b) {
  query_focus(a, b);
  if (native_field())
    native_input();
}
static void query_clear(int a, int b) {
#if SB_WEBOS
  webos_ime_close();
#endif
  query_focus(a, b);
  type_key(NK + 2);
}
static void history_focus(int i, int del) {
  ptr_off();
  S.zone = HISTORY;
  recentIdx = i;
  recentDelete = del;
}
static void history_draw(float x, float y, int rtl, int active) {
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  text_draw(T("Recent searches"), x, y, 35, TEXT_DISPLAY, WHITE_A(242), 0, GRID_W, al);
  y += 66;
  float left = rtl ? x - GRID_W : x;
  for (int i = 0; i <= history_last(); ++i, y += 74) {
    int selected = active && S.zone == HISTORY && recentIdx == i;
    int item = i < recent.n;
    const char *label = item ? recent.q[i] : i < history_last() ? T("Clear all") :
                        recentOff ? T("Turn on search history") : T("Turn off and clear history");
    float w = GRID_W - (item ? 80 : 0), tx = left + (rtl && item ? 80 : 0);
    int focus = selected && !recentDelete;
    noir_pill(tx, y, w, 62, 18, focus, 0);
    text_draw(label, rtl ? tx + w - 24 : tx + 24, y + (62 - text_line_height(26)) / 2, 26, focus ? 650 : 500,
              focus ? NOIR_INK : WHITE_A(item ? 232 : 184), 0, w - 48, al);
    hit_add(tx, y, w, 62, history_focus, NULL, i, 0);
    if (item) {
      float dx = rtl ? left : left + GRID_W - 62;
      int del = selected && recentDelete;
      noir_pill(dx, y, 62, 62, 31, del, 0);
      text_draw("×", dx + 31, y + (62 - text_line_height(32)) / 2, 32, 500, del ? NOIR_INK : WHITE_A(205),
                0, 60, ALIGN_CENTER);
      hit_add(dx, y, 62, 62, history_focus, NULL, i, 1);
    }
  }
}
static void draw(void) {
  int rtl = app_rtl();
  float ia = ease_apply(EASE_CSS_EASE, timer_x(&S.in)), iy = 22 * (1 - ia);
  int act = !topNav.active;
  gfx_opacity_push(S.in.on ? ia : 1);
  gfx_offset_push(0, S.in.on ? iy : 0); /* the pieces rise in; the grid only fades (its own scroll stays) */
  /* the query box */
  float qx = rtl ? SB_W - LEFT_X - 552 : LEFT_X, qy = TOP_Y;
  gfx_shadow(qx, qy + 10, 552, 76, 22, 28, BLACK_A(120));
  gfx_rrect_v(qx, qy, 552, 76, 22, RGBA(22, 28, 44, 210), RGBA(12, 16, 26, 225));
  gfx_rrect_v(qx, qy, 552, 30, 22, WHITE_A(14), WHITE_A(0));
  int keys = show_keys();
  if (act && S.zone == QUERY_FIELD) {
    gfx_ring_out(qx, qy, 552, 76, 22, 4.0f, col_alpha(ACC2 | 0xff000000u, 0.34f));
    gfx_ring(qx, qy, 552, 76, 22, 2.5f, ACC2 | 0xff000000u);
  } else {
    gfx_ring(qx, qy, 552, 76, 22, 1.2f, WHITE_A(40));
  }
  if (query_is_field())
    hit_add(qx, qy, 552, 76, query_focus, query_activate, 0, 0);
  if (!keys && S.q[0]) {
    float bx = rtl ? qx : qx + 500;
    icon_draw("ph_close", bx + 14, qy + 26, 24, WHITE_A(191));
    hit_act(bx, qy, 52, 76, query_clear, 0, 0);
  }
  icon_draw("search_box", rtl ? qx + 552 - 24 - 32 : qx + 24, qy + 22, 32, WHITE_A(153));
  float tx = rtl ? qx + 552 - 24 - 32 - 16 : qx + 24 + 32 + 16, th = text_line_height(32);
  /* the text cursor: rounded, gliding to where the next letter goes, solid while typing, else a soft slow breath */
  float cw = 0;
  if (sel_on() && !rtl) {
    float sw = text_width(S.q, 32, 600, 0);
    gfx_rect(tx, qy + 20, sw < 552 - 120 ? sw : 552 - 120, 36, col_alpha(ACC | 0xff000000u, 0.4f));
  }
  if (S.q[0])
    cw = text_draw(S.q, tx, qy + (76 - th) / 2, 32, 600, WHITE_A(255), 0, 552 - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  else
    text_draw(T("Search films and series"), rtl ? tx - 14 : tx + 14, qy + (76 - th) / 2, 32, 500, WHITE_A(133), 0,
              552 - 120, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  {
    float want = S.q[0] ? cw + 4 : 0;
    if (S.caretX.to != want) {
      if (!S.caretSeen)
        tween_set(&S.caretX, want);
      else
        tween_to(&S.caretX, want, 0.12f, EASE_OUT);
      S.caretAt = app_now();
    }
    S.caretSeen = 1;
    double since = app_now() - S.caretAt;
    float ca = since < 0.6 ? 1 : 0.35f + 0.65f * (0.5f + 0.5f * cosf((float)((since - 0.6) * 6.2832 / 1.1)));
    float cx = rtl ? tx - S.caretX.v - 3 : tx + S.caretX.v;
    gfx_rrect(cx, qy + 20, 3, 36, 1.5f, col_alpha(ACC2 | 0xff000000u, ca));
  }
  if (keys) {
    /* the keyboard: tactile dark-glass keycaps, luminous pearl gliding under the focused key */
    for (int i = 0; i < NK + 3; i++) {
      float x, y, w;
      key_rect(i, &x, &y, &w);
      hit_add(x, y, w, 66, key_focus, key_activate, i, 0);
      gfx_rrect_v(x, y, w, 66, 15, WHITE_A(22), WHITE_A(11));
      gfx_ring(x, y, w, 66, 15, 1.0f, WHITE_A(28));
    } /* every key's plate, under the highlight too: no hole where it glides to */
    if (act && S.zone == 0) {
      gfx_offset_push(nudge_x(&S.nudge), nudge_y(&S.nudge));
      gfx_shadow(S.kfx.v, S.kfy.v + 6, S.kfw.v, 66, 15, 22, BLACK_A(118));
      gfx_rrect_v(S.kfx.v, S.kfy.v, S.kfw.v, 66, 15, NOIR_PEARL_TOP, NOIR_PEARL_BOT);
      gfx_ring(S.kfx.v, S.kfy.v, S.kfw.v, 66, 15, 1.5f, WHITE_A(250));
      gfx_offset_pop();
    }
    for (int i = 0; i < NK + 3; i++) {
      float x, y, w;
      key_rect(i, &x, &y, &w);
      int f = act && S.zone == 0 && key_at(S.kr, S.kc) == i;
      float nx = f ? nudge_x(&S.nudge) : 0, ny = f ? nudge_y(&S.nudge) : 0;
      uint32_t fg = f ? NOIR_INK : WHITE_A(228);
      if (i < NK) {
        char s[2] = { (char)(SKEYS[i] >= 'a' ? SKEYS[i] - 32 : SKEYS[i]), 0 };
        text_draw(s, x + w / 2 + nx, y + (66 - text_line_height(28)) / 2 + ny, 28, 700, fg, 0, 0, ALIGN_CENTER);
      } else if (i == NK + 2)
        text_draw(T("Clear"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16,
                  ALIGN_CENTER);
      else if (i == NK)
        text_draw(T("Space"), x + w / 2 + nx, y + (66 - text_line_height(24)) / 2 + ny, 24, 700, fg, 0.4f, w - 16,
                  ALIGN_CENTER);
      else
        icon_draw("backspace", x + w / 2 - 15 + nx, y + 18 + ny, 30, fg);
    }
  }
#if SB_WEBOS
  if (!keys && !webos_ime_active()) {
    float start = rtl ? qx + 552 : qx;
    text_draw(T("Press OK for the LG keyboard"), start, qy + 98, 25, 600, WHITE_A(231), 0, 552,
              rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    hit_act(qx, qy + 90, 552, 44, query_activate, 0, 0);
    hit_act(qx, qy + 134, 552, 50, remote_keys, 0, 0);
    gfx_circle(rtl ? start - 8 : start + 8, qy + 157, 7, RGB(255, 205, 72));
    text_draw(T("Remote keyboard"), rtl ? start - 30 : start + 30, qy + 157 - text_line_height(23) / 2, 23, 500,
              WHITE_A(188), 0, 520, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  }
#endif
  /* the QR for typing on the phone, under the keyboard (the code only where the TV has a network address) */
  if (S.qrOk) {
    float qy = TOP_Y + 76 + 18 + (keys ? (rows_of() + 1) * 74 : 0) + 30;
#if SB_WEBOS
    if (!keys)
      qy += 106;
#endif
    float cardX = rtl ? SB_W - LEFT_X - 552 : LEFT_X, cardY = qy - 14;
    gfx_shadow(cardX, cardY + 10, 552, 178, 22, 26, BLACK_A(100));
    gfx_rrect_v(cardX, cardY, 552, 178, 22, RGBA(20, 26, 40, 188), RGBA(12, 16, 26, 178));
    gfx_rrect_v(cardX, cardY, 552, 56, 22, WHITE_A(10), WHITE_A(0));
    gfx_ring(cardX, cardY, 552, 178, 22, 1.2f, WHITE_A(30));
    float qx = rtl ? cardX + 552 - 14 - 150 : cardX + 14;
    if (!qr_draw(S.qrUrl, qx, qy, 150, 14, 8))
      gfx_rrect(qx, qy, 150, 150, 14, WHITE_A(20));
    const char *t1 = T("Type on your phone"), *t2 = T("Scan to type or dictate on your phone");
    float tw = 552 - 14 - 150 - 20 - 16, lh2 = 31;
    static int n2;
    static unsigned n2Lg;
    if (n2Lg != i18n_gen()) {
      n2Lg = i18n_gen();
      n2 = text_wrap_count(t2, tw, 3, 23, 400, 0);
    } /* once per language */
    float th = text_line_height(24) + 6 + n2 * lh2, ty = qy + 75 - th / 2, tx = rtl ? qx - 20 : qx + 150 + 20;
    text_draw(t1, tx, ty, 24, 700, WHITE_A(255), 0, tw, rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    text_draw_wrapped(t2, tx, ty + text_line_height(24) + 6 + (lh2 - text_line_height(23)) / 2, tw, 3, 23, 400,
                      WHITE_A(191), 0, rtl ? ALIGN_RIGHT : ALIGN_LEFT, lh2);
  }
  /* the right side: hint, suggestions, the grid */
  float rx = rtl ? SB_W - RIGHT_X : RIGHT_X, ry = TOP_Y;
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  int busy = search_busy(); /* (typing's pause before the search, or answers still out) */
  if (!S.q[0]) {
    history_draw(rx, ry, rtl, act);
    gfx_offset_pop();
    gfx_opacity_pop();
    return;
  }
  if (S.drawn || busy) {
    static char h[160], hq[48];
    static int hn = -1;
    static unsigned hLg; /* the hint line: made when the query, the results, the busy state or the language change */
    int hs = !S.q[0] ? 0 : S.items.n ? 1 : busy ? 3 : S.allFailed ? 2 : 4;
    if (hLg != i18n_gen() || hn != hs || strcmp(hq, S.q)) {
      hLg = i18n_gen();
      hn = hs;
      snprintf(hq, sizeof hq, "%s", S.q);
      if (hs == 0)
        snprintf(h, sizeof h, "%s", T("Type to search films and series"));
      else if (hs == 3)
        snprintf(h, sizeof h, "%s", T("Searching…"));
      else if (hs == 2)
        snprintf(h, sizeof h, "%s", T("Search is unavailable right now. Try again in a moment"));
      else
        snprintf(h, sizeof h, "%s", T1(hs == 1 ? "Results for “{q}”" : "No results for “{q}”", "q", S.q));
    }
    if ((hs == 2 || hs == 4) && !S.nsug) {
      float cx = rx + (rtl ? -1 : 1) * GRID_W / 2;
      empty_art(hs == 2 ? SB_ART_EMPTY_OFFLINE : SB_ART_EMPTY_RESULTS, cx, ry + 144, 360);
      text_draw_wrapped(h, cx, ry + 442, GRID_W - 64, 3, 32, TEXT_DISPLAY, WHITE_A(235), 0, ALIGN_CENTER, 43);
    } else
      text_draw(h, rx, ry, 24, 600, WHITE_A(191), 0, GRID_W, al);
  }
  ry += text_line_height(24) + 18;
  if (S.nsug) {
    float cx = 0, xs[6], ws[6];
    static char sw[6][128];
    static float swW[6]; /* each suggestion measured once */
    for (int i = 0; i < S.nsug; i++) {
      if (strcmp(sw[i], S.sug[i])) {
        snprintf(sw[i], sizeof sw[i], "%s", S.sug[i]);
        swW[i] = text_width(S.sug[i], 24, 600, 0);
      }
      ws[i] = swW[i] + 40;
      if (ws[i] > 340)
        ws[i] = 340;
      xs[i] = cx;
      cx += ws[i] + 12;
    }
    float want = S.sugX.v;
    if (S.zone == 1) {
      float L = xs[S.si] + want;
      if (L < 0)
        want -= L;
      else if (L + ws[S.si] > GRID_W)
        want -= L + ws[S.si] - GRID_W;
    }
    tween_to(&S.sugX, want, 0.25f, EASE_OUT); /* the focused one whole */
    gfx_clip_push(rtl ? rx - GRID_W : rx, ry - 6, GRID_W, 74);
    for (int i = 0; i < S.nsug; i++) {
      int f = act && S.zone == 1 && i == S.si;
      float x = rtl ? rx - xs[i] - S.sugX.v - ws[i] : rx + xs[i] + S.sugX.v, h = 20 + text_line_height(24);
      float nx = f ? nudge_x(&S.nudge) : 0;
      hit_add(x, ry, ws[i], h, sug_focus, NULL, i, 0);
      noir_pill(x + nx, ry, ws[i], h, h / 2, f, 0);
      text_draw(S.sug[i], x + 20 + nx, ry + 10, 24, 600, f ? NOIR_INK : WHITE_A(218), 0, ws[i] - 40, ALIGN_LEFT);
    }
    gfx_clip_pop();
    ry += 60;
  }
  gfx_offset_pop();
  gfx_offset_push(0, 0); /* the grid: no rise, it only fades in with the screen */
  float gy = ry + 10;
  gfx_clip_push(rtl ? rx - GRID_W - 22 : rx - 22, gy - 14, GRID_W + 44, SB_H - gy + 14);
  float ga = S.gridIn.on ? 1 - powf(1 - timer_x(&S.gridIn), 2) : 1;
  gfx_opacity_push(ga);
  gfx_offset_push(nudge_x(&S.nudge) * (S.zone == 2), nudge_y(&S.nudge) * (S.zone == 2) + gy + 12 + S.gridY.v);
  int fi = act && S.zone == 2 && S.ri < S.items.n ? S.ri : -1;
  float hp = app_hold_progress();
  for (int pass = 0; pass < 2; pass++)
    for (int i = 0; i < S.items.n; i++) {
      if ((i == fi) != pass)
        continue; /* the focused poster last, over its neighbours as it grows */
      int row = i / SGC;
      float x = rtl ? SB_W - RIGHT_X - 236 - (i % SGC) * 272 : RIGHT_X + (i % SGC) * 272, y = row * SPITCH;
      const Item *it = &S.items.items[i];
      const TmdbLoc *L = tmdb_loc(it->type, it->id, 1); /* translated poster and name, in place when they land */
      const char *src = L && L->poster && L->poster[0] ? L->poster : i < SMAX ? S.pu[i] : "";
      unsigned long long lk = lift_key(&S, i);
      float lift = lift_begin(lk, pass, pass ? hp : 0, x, y, 236, 354, CARD_R);
      GLuint t = src && *src ? img_get_shaped(src, 236, 354, CARD_R, 0) : 0;
      if (t && i == 0 && (qLogged & 6) == 4) {
        qLogged |= 2;
        SSTAT("first poster on screen");
      }
      if (!t && (!src || !*src || img_shaped_failed(src, 236, 354, CARD_R, 0)))
        ph_surface(x, y, 236, 354, CARD_R);
      else
        ph_picture(t, x, y, 236, 354, CARD_R, WHITE_A(255));
      if (pass && hp > 0)
        hold_trace_draw(x, y, 236, 354, CARD_R, ease_apply(EASE_IN_OUT, hp));
      lift_end(lk, x, y, 236, 354, CARD_R);
      hit_add(x, y, 236, SPITCH - 8, res_focus, NULL, i, 0);
      text_draw_wrapped(L && L->name && L->name[0] ? L->name : it->name, rtl ? x + 234 : x + 2,
                        y + 354 + 12 + 16 * lift, 232, 2, 25, 600, pass ? WHITE_A(255) : WHITE_A(212), 0, al, 29);
    }

  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
}
#ifndef SB_SEARCH_TEST
Screen searchScreen = {
  .enter = enter, .leave = leave, .key = key, .tick = tick, .draw = draw, .focused = focused,
  .open = open_result, .text = text_in, .edit = edit
};
#endif

/* ---- phones (screens/phone_search.c): the same search, typed on the system's keyboard ---- */
const char *search_query(void) {
  return S.q;
}
void search_set_query(const char *q) {
  set_q(q ? q : "");
}
const ItemList *search_results(void) {
  return &S.items;
}
int search_busy(void) {
  return S.q[0] && (S.livePending || S.catPending || S.loading);
}
int search_sug_list(const char **out, int max) {
  int n = 0;
  for (int i = 0; i < S.nsug && n < max; i++)
    out[n++] = S.sug[i];
  return n;
}
void search_now(void) {
  if (S.livePending) {
    S.livePending = 0;
    live();
  }
  cat_now();
}
