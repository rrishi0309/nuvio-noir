/* Search shows suggestions and results alongside the platform's available text input.
   IMDb answers first, then the installed catalogues, a group at a time. Channels come from core/livefind.h. */
#include "screens/search.h"
#include "core/keys.h"
#include "core/store.h"
#include "core/recent.h"
#include "core/searchrank.h"
#include "core/livefind.h"
#include "core/best.h"
#include "core/reltime.h"
#include "core/i18n.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "screens/art.h"
#include "screens/player.h"
#include "screens/streams.h"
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
#define SMAX 120 /* results held. A small device keeps SMAX_LOW */
#define SMAX_LOW 48
#define NGROUP 16 /* catalogues asked at once */
#define NASK 64 /* and in all for one query */
#define NASK_LOW 32
#define LMAX 8 /* channels shown */
#define QCAP QUERY_CAP
#define SGC 5
#define PW 212.0f
#define PH 318.0f
#define SCOLW 236.0f
#define SPITCH 406.0f /* poster, focus lift and two lines for a sequel's name: two rows fit on the screen */
#define LEFT_X 72.0f
#define TOP_Y 132.0f
#define RIGHT_X (72.0f + 620)
#define GRID_W (SB_W - 72 - RIGHT_X)
#define LCARD_W 540.0f /* a channel */
#define LCARD_H 138.0f
#define LCARD_TW (LCARD_W - 14 - 112 - 18 - 18) /* its words, beside the logo */
#define LCARD_GAP 20.0f
#define LCARD_Y 42.0f
#define LIVE_H (LCARD_Y + LCARD_H + 24)
enum { KEYS, CHIPS, RESULTS, QUERY_FIELD, HISTORY, LIVE, RETRY };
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
  int zone;
  int kr, kc, si, ri, li;
  char q[QCAP];
  SearchQuery sq; /* q as titles are compared with it */
  unsigned tok, catTok; /* the query IMDb and the catalogues answer. Older answers are dropped */
  ItemList items;
  SearchRank rank[SMAX];
  int moved; /* the focus went into the results: what was on screen since (seen) keeps its place */
  int touched; /* and not only by itself, after OK */
  int seen;
  char sug[6][128];
  int nsug;
  int loading;
  int topDone, topFail, allFailed, anyFailed;
  struct {
    char *url;
    char type[16];
    unsigned req;
    unsigned char done, fail, parked; /* parked: dropped when the page was left, asked again on the way back */
  } cat[NASK];
  int ncat, nasked; /* the catalogues for this query, and how many were asked so far */
  double groupAt; /* the last group went out */
  double handAt; /* the last key or letter on the typing side */
  int whole; /* submitted, or the viewer moved on to the results: nothing more is being typed */
  int nearEnd; /* a phone scrolled near the end of what there is */
  double askAt, catAt;
  int askPending, catPending;
  int nlive, liveStale, liveFold; /* liveFold: found late, kept above the screen until the viewer goes up */
  unsigned liveVer;
  double liveAt;
  time_t liveMin;
  Timer1 liveIn;
  Tween kfx, kfy, kfw, caretX;
  double caretAt;
  int caretSeen; /* (the text cursor's glide and breath) */
  Tween sugX, liveX;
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
  unsigned reqSug; /* IMDb's request for the query asked */
  char askedQ[QCAP]; /* the query those answers are for */
  int catGone; /* its catalogs were asked (until then it is not whole) */
  int tImdb, tFirst, tCats, tSlow, slowC,
      nEmpty; /* for the one line each search leaves in the log (ms after the last key) */
} S;
static LiveHit liveHit[LMAX];
static unsigned liveMade; /* bumps when they change, for the words drawn from them */
#define TYPE_PAUSE 0.15 /* IMDb is asked once the typing pauses this long (it answers in ~0.2 s and costs little) */
#define CAT_PAUSE \
  0.35 /* the catalogs (the first group) once it pauses this long: not on every letter of a word being typed */
#define TYPED_PAUSE 2.0 /* the other groups and the channel lists: only once nobody is typing any more */
#define GROUP_WAIT 2.5 /* a group most of which has not answered holds the next one up this long at most */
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
static void ask(void);
/* ---- the searches of this session, kept in memory: Backspace and a query typed again show their results at once ----
 */
typedef struct {
  char q[QCAP];
  Item *items;
  SearchRank *rank;
  int n, ncat, nasked;
  char sug[6][128];
  int nsug;
  double at;
} SMem;
static SMem smem[12];
static int low_memory(void) { /* a Firestick. Nothing is said when the total is not known */
  static int v = -1;
  if (v < 0) {
    int mb = plat_mem_total_mb();
    v = mb > 0 && mb < 1200;
  }
  return v;
}
static void smem_drop(SMem *m) {
  free(m->items);
  free(m->rank);
  memset(m, 0, sizeof *m);
}
static void smem_clear(void) {
  for (int i = 0; i < 12; i++)
    smem_drop(&smem[i]);
}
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
  char k[sizeof smem->q];
  q_key(q, k, sizeof k);
  if (!*k || !l->n)
    return;
  int slots = low_memory() ? 6 : 12, room = low_memory() ? 144 : 480, at = 0, total = l->n; /* about 3.5 KB a title */
  for (int i = 0; i < slots; i++) {
    if (!strcmp(smem[i].q, k)) {
      at = i;
      break;
    }
    if (smem[i].at < smem[at].at)
      at = i;
  } /* the same query, else the oldest */
  SMem *m = &smem[at];
  smem_drop(m);
  for (int i = 0; i < slots; i++)
    total += smem[i].n;
  while (total > room) {
    SMem *old = NULL;
    for (int i = 0; i < slots; i++)
      if (smem[i].n && (!old || smem[i].at < old->at))
        old = &smem[i];
    if (!old)
      break;
    total -= old->n;
    smem_drop(old);
  }
  m->items = malloc(l->n * sizeof(Item));
  m->rank = malloc(l->n * sizeof(SearchRank));
  if (!m->items || !m->rank) {
    smem_drop(m);
    return;
  }
  memcpy(m->items, l->items, l->n * sizeof(Item));
  memcpy(m->rank, S.rank, l->n * sizeof(SearchRank));
  m->n = l->n;
  m->ncat = S.ncat;
  m->nasked = S.nasked;
  snprintf(m->q, sizeof m->q, "%s", k);
  memcpy(m->sug, S.sug, sizeof m->sug);
  m->nsug = S.nsug;
  m->at = app_now();
}
static const SMem *smem_get(const char *q) {
  char k[sizeof smem->q];
  q_key(q, k, sizeof k);
  if (!*k)
    return NULL;
  for (int i = 0; i < 12; i++)
    if (smem[i].items && !strcmp(smem[i].q, k) && app_now() - smem[i].at < 600)
      return &smem[i];
  return NULL;
} /* (10 minutes) */
static void results_draw_state(void);
static int results_room(void) {
  return low_memory() ? SMAX_LOW : SMAX;
}
static void results_clear(void) {
  itemlist_clear(&S.items);
  S.ri = S.moved = S.touched = S.seen = 0;
}
static void posters_of(void) {
  for (int i = 0; i < S.items.n; i++)
    sb_poster_of(&S.items.items[i], S.pu[i], sizeof S.pu[i]);
}
/* What still fits stays on screen while the new answers are on their way */
static void keep_fitting(void) {
  int k = 0;
  for (int i = 0; i < S.items.n; i++)
    if (search_fits(&S.sq, &S.items.items[i])) {
      if (k != i)
        S.items.items[k] = S.items.items[i];
      SearchRank was = S.rank[i];
      S.rank[k] = search_rank(&S.sq, &S.items.items[k], was.source, was.place);
      if (was.pop > S.rank[k].pop)
        S.rank[k].pop = was.pop;
      k++;
    }
  S.items.n = search_merge(&S.sq, S.items.items, S.rank, k, results_room(), 0, NULL, 0, 0);
  posters_of();
  int j = 0;
  for (int i = 0; i < S.nsug; i++)
    if (search_tier(&S.sq, S.sug[i], 0) >= SEARCH_WORDS) {
      if (j != i)
        memcpy(S.sug[j], S.sug[i], sizeof S.sug[j]);
      j++;
    }
  S.nsug = j;
  results_draw_state();
}
static void cats_clear(void) { /* the catalogues of the query before, and their requests */
  for (int c = 0; c < S.ncat; c++) {
    if (S.cat[c].req && !S.cat[c].done)
      net_cancel(S.cat[c].req);
    free(S.cat[c].url);
  }
  memset(S.cat, 0, sizeof S.cat);
  S.ncat = S.nasked = 0;
  S.catTok++;
}
static void cancel_asked(void) {
  if (S.reqSug)
    net_cancel(S.reqSug);
  S.reqSug = 0;
  cats_clear();
}
static int outstanding(void) {
  int n = 0;
  for (int c = 0; c < S.nasked; c++)
    n += !S.cat[c].done;
  return n;
}
static void history_profile(void) {
  if (searchScope == store_scope_serial())
    return;
  searchScope = store_scope_serial();
  cancel_asked();
  unsigned tok = S.tok + 1, catTok = S.catTok;
  itemlist_clear(&S.items);
  memset(&S, 0, sizeof S);
  S.tok = tok;
  S.catTok = catTok;
  memset(liveHit, 0, sizeof liveHit);
  smem_clear();
  recent = (Recent){ 0 };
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
  S.askPending = S.catPending = 0;
  results_clear();
  S.items.items = malloc((size_t)results_room() * sizeof(Item));
  if (!S.items.items)
    return 0;
  memcpy(S.items.items, m->items, m->n * sizeof(Item));
  memcpy(S.rank, m->rank, m->n * sizeof(SearchRank));
  S.items.n = m->n;
  posters_of();
  memcpy(S.sug, m->sug, sizeof S.sug);
  S.nsug = m->nsug;
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.topDone = 1;
  S.topFail = S.allFailed = S.anyFailed = 0;
  S.loading = 0;
  S.catGone = 1;
  S.ncat = m->ncat; /* the groups after those it had are asked as usual (group_go) */
  S.nasked = m->nasked;
  for (int c = 0; c < S.nasked; c++)
    S.cat[c].done = 1;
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
  while (*query == ' ')
    query++;
  size_t len = query_prefix(query, QCAP - 1);
  memmove(S.q, query, len);
  S.q[len] = 0;
  search_read(&S.sq, S.q);
  S.liveStale = 1;
  S.liveFold = S.whole = 0;
  S.handAt = app_now();
}
static void set_q(const char *q) {
  S.focusResults = 0;
  if (S.zone == HISTORY)
    S.zone = KEYS;
  copy_query(q);
  S.ri = S.moved = S.touched = S.seen = 0;
  qAt = app_now();
  qLogged = 0;
  if (!S.q[0]) {
    /* Invalidate any replies still in flight before showing history. */
    S.askPending = S.catPending = 0;
    ask();
    return;
  }
  if (from_memory())
    return;
  keep_fitting();
  S.askAt = app_now() + TYPE_PAUSE;
  S.askPending = 1;
  S.catPending = 0;
} /* (ask() asks for the catalogs again) */
static void type_key(int ki) {
  char q[QCAP];
  snprintf(q, sizeof q, "%s", S.q);
  size_t n = strlen(q);
  if (ki < NK) {
    if (n + 1 < QCAP) {
      q[n] = SKEYS[ki];
      q[n + 1] = 0;
    }
  } else if (ki == NK) {
    if (n && n + 1 < QCAP && q[n - 1] != ' ') {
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
    S.zone = KEYS;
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
/* Every source failed, or nothing was found and some did not answer */
static int can_retry(void) {
  return S.q[0] && !S.items.n && !S.nlive && !S.loading && !S.askPending && !S.catPending && S.anyFailed;
}
static void to_results(void) {
  S.zone = RESULTS;
  S.ri = 0;
  S.moved = 1;
}
/* After OK: the first title, once there is one. Channels take the focus only when no title does */
static void focus_results(void) {
  int busy = S.loading || S.askPending || S.catPending;
  S.focusResults = 0;
  if (S.items.n)
    to_results();
  else if (busy)
    S.focusResults = 1;
  else if (S.nlive) {
    S.zone = LIVE;
    S.li = 0;
    S.moved = 1;
  } else if (can_retry())
    S.zone = RETRY;
}
static void submit_query(void) {
  history_add(S.q);
  kbTyped = 0;
  search_now();
  focus_results();
}
static void ask_again(void) {
  net_link_reset();
  qAt = app_now();
  qLogged = 0;
  ask();
  search_now();
}
static void retry(int a, int b) {
  (void)a;
  (void)b;
  if (!can_retry())
    return;
  topnav_leave();
  ask_again();
  S.focusResults = 1;
  results_draw_state();
}

/* Select All picks the whole query (the arrows here move over the keys, so there is no caret): the next typed text or
   Backspace replaces it, Copy and Cut take it. It holds only while the query is as it was when it was picked */
static char qSelQ[QCAP];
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
    S.zone = KEYS;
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
  char q[QCAP];
  size_t n = sel_on() ? 0 : strlen(S.q), m = 0;
  while (m < QCAP - 1 - n && (unsigned char)s[m] >= ' ')
    m++;
  m = query_prefix(s, m);
  if (!m)
    return;
  snprintf(q, sizeof q, "%.*s%.*s", (int)n, S.q, (int)m, s);
  set_q(q);
  S.zone = (native_field() && SDL_IsTextInputActive()) || !show_keys() ? QUERY_FIELD
                                                                       : KEYS; /* (a hardware keyboard on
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
    size_t room = QCAP - 1 - (sel_on() ? 0 : strlen(S.q)), m = strlen(c);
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
    char q[QCAP];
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
  if (S.li >= S.nlive)
    S.li = S.nlive ? S.nlive - 1 : 0;
  if (S.zone == RETRY && !can_retry())
    S.zone = S.items.n ? RESULTS : KEYS;
  if (S.zone == LIVE && !S.nlive)
    S.zone = S.items.n ? RESULTS : S.nsug ? CHIPS : KEYS;
  if ((S.zone == RESULTS && !S.items.n) || (S.zone == CHIPS && !S.nsug))
    S.zone = KEYS;
  if (S.zone == KEYS && !show_keys())
    S.zone = QUERY_FIELD; /* (no keys drawn: a gamepad was unplugged, or the focus came back from the results) */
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
/* ---- the page: the channels, then the posters ---- */
static float live_h(void) {
  return S.nlive ? LIVE_H : 0;
}
static float grid_top(void) { /* where that content starts, under the hint line and the names */
  return TOP_Y + text_line_height(24) + 18 + (S.nsug ? 60 : 0) + 22;
}
static float scroll_target(void) { /* two rows of posters, the focused one second. The channels above the first */
  int row = S.ri / SGC;
  if (S.zone == LIVE)
    return 0;
  if (!row)
    return S.liveFold ? live_h() : 0;
  return live_h() + (row - 1) * SPITCH;
}
/* The last poster on screen. Rows seen since the viewer moved in never change again */
static void note_seen(void) {
  if (!S.moved)
    return;
  int rows = (int)((scroll_target() + SB_H - grid_top() - live_h()) / SPITCH) + 1, n = rows * SGC;
  if (n <= S.ri)
    n = S.ri + 1;
  if (n > S.items.n)
    n = S.items.n;
  if (n > S.seen)
    S.seen = n;
}

/* ---- the answers ---- */
/* One word fewer finds more: offered when nothing was found and IMDb had no other name either */
static void fewer_words(void) {
  char q[QCAP];
  search_ask(S.q, 1, q, sizeof q);
  char *last = strrchr(q, ' '), *first = strchr(q, ' ');
  if (!last)
    return;
  *last = 0;
  if (strcasecmp(q, "the") && strcasecmp(q, "a") && strcasecmp(q, "an"))
    snprintf(S.sug[S.nsug++], sizeof S.sug[0], "%s", q);
  if (first == last && strlen(last + 1) > 2)
    snprintf(S.sug[S.nsug++], sizeof S.sug[0], "%s", last + 1);
}
static void settle(void) {
  int out = outstanding(), more = S.nasked < S.ncat, n = S.items.n;
  int mine = !strcmp(S.askedQ, S.q); /* answers for the query on screen (not one typed over since) */
  S.loading = !S.topDone || !S.catGone || out || (more && !n);
  if (mine && n && !(qLogged & 4)) {
    qLogged |= 4;
    S.tFirst = (int)((app_now() - qAt) * 1000);
    SSTAT("first results on screen, %d", n);
  }
  int failed = S.topFail, any = S.topFail;
  for (int c = 0; c < S.nasked; c++) {
    failed = failed && S.cat[c].fail;
    any = any || S.cat[c].fail;
  }
  S.anyFailed = any;
  S.allFailed = !S.loading && failed && !n; /* every source failed: said in the hint line, never as a card */
  if (mine && !S.loading) {
    if (!(qLogged & 1)) {
      qLogged |= 1;
      SSTAT("all answered, %d results", n);
      /* one line per search, always (Share logs): where the time went, counted from the last key */
      fprintf(
          stderr,
          "[search] took: imdb %d ms, first results %d ms, %d of %d catalogs asked at %d ms, %d empty or failed, slowest %d ms (catalog %d), %d results (%d MB device)\n",
          S.tImdb, S.tFirst, S.nasked, S.ncat, S.tCats, S.nEmpty, S.tSlow, S.slowC, n, plat_mem_total_mb());
    }
    if (!S.topFail)
      smem_put(S.q, &S.items);
    if (!n && !S.nlive && !S.nsug && !S.allFailed && S.q[0])
      fewer_words();
  }
  if (mine && S.focusResults && (n || !S.loading)) {
    S.focusResults = 0;
    if (SCR == SCR_SEARCH && !topNav.active && !app_overlay)
      focus_results();
  }
  results_draw_state();
}
static int shown_live(const Item *it) {
  for (int i = 0; i < S.nlive; i++)
    if (!strcmp(liveHit[i].channel.id, it->id))
      return 1;
  return 0;
}
/* A source's titles into the grid. source: 0 IMDb, then the catalogues in the order they are asked */
static void take(ItemList *l, int source) {
  if (!l || l->n <= 0)
    return;
  int typedOn = strcmp(S.askedQ, S.q), n = 0, had = S.items.n;
  for (int i = 0; i < l->n; i++) {
    const Item *it = &l->items[i];
    if (!it->id[0] || notice_item(it) || (typedOn && !search_fits(&S.sq, it)) ||
        (!strcmp(it->type, "tv") && shown_live(it)))
      continue;
    if (n != i)
      l->items[n] = *it;
    n++;
  }
  if (!S.items.items && !(S.items.items = malloc((size_t)results_room() * sizeof(Item))))
    return;
  note_seen();
  S.items.n =
      search_merge(&S.sq, S.items.items, S.rank, had, results_room(), S.moved ? S.seen : 0, l->items, n, source);
  posters_of();
  if (!had && S.items.n)
    timer_start(&S.gridIn, 0.3f); /* the first results fade in */
}
static void on_sug(ItemList *l, char names[6][128], int nn, void *ud) {
  if ((unsigned)(uintptr_t)ud != S.tok) {
    itemlist_free(l);
    return;
  }
  S.topFail = !l || l->total < 0;
  S.nsug = 0;
  for (int i = 0; i < nn && S.nsug < 6; i++) {
    int dup = search_tier(&S.sq, names[i], 0) == SEARCH_EXACT && !S.sq.year; /* what the query box says already */
    for (int k = 0; k < S.nsug; k++)
      if (!strcasecmp(S.sug[k], names[i]))
        dup = 1;
    if (!dup && names[i][0])
      snprintf(S.sug[S.nsug++], 128, "%s", names[i]);
  }
  SSTAT("imdb %s, %d titles", S.topFail ? "failed" : "answered", l ? l->n : 0);
  S.tImdb = (int)((app_now() - qAt) * 1000);
  S.topDone = 1;
  S.reqSug = 0;
  take(l, 0);
  itemlist_free(l);
  settle();
}
/* a catalog's answer: the query's token above, the catalog's place in the low 7 bits */
#define CAT_TOKEN(c) ((void *)(uintptr_t)(((uintptr_t)(S.catTok & 0x1ffffff) << 7) | (uintptr_t)(c)))
static void on_cat(ItemList *l, int cached, void *ud) {
  (void)cached;
  int c = (int)((uintptr_t)ud & 127);
  if (ud != CAT_TOKEN(c) || c >= S.nasked || S.cat[c].done || S.cat[c].parked) {
    itemlist_free(l);
    return;
  }
  int fail = !l || l->total < 0, n = l ? l->n : 0;
  if (!fail) {
    int k = 0;
    for (int i = 0; i < n; i++)
      if (!notice_item(&l->items[i]))
        k++;
      else
        fprintf(stderr, "[search] catalog %d sent a notice\n", c);
    fail = n > 0 && !k;
  } /* only notices: failed too */
  SSTAT("catalog %d %s, %d titles", c, fail ? "failed" : "answered", n);
  {
    int t = (int)((app_now() - qAt) * 1000);
    if (t > S.tSlow) {
      S.tSlow = t;
      S.slowC = c;
    }
    if (fail || !n)
      S.nEmpty++;
  }
  S.cat[c].fail = (unsigned char)fail;
  S.cat[c].done = 1;
  S.cat[c].req = 0;
  if (!fail)
    take(l, c + 1);
  itemlist_free(l);
  settle();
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
static void ask(void) {
  char q[QCAP];
  search_ask(S.q, 1, q, sizeof q);
  cancel_asked();
  snprintf(S.askedQ, sizeof S.askedQ, "%s", S.q);
  S.catGone = S.catPending = 0;
  S.tImdb = S.tFirst = S.tCats = S.tSlow = S.nEmpty = 0;
  S.slowC = -1;
  S.tok++;
  S.topDone = S.topFail = S.allFailed = S.anyFailed = 0;
  S.drawn = 1;
  if (!q[0]) {
    results_clear();
    S.nsug = 0;
    S.loading = 0;
    results_draw_state();
    return;
  }
  S.loading = 1;
  SSTAT("asked imdb");
  S.catAt = qAt + CAT_PAUSE;
  S.catPending = 1; /* (cat_go at once when the query came whole: a suggestion, the phone, Enter) */
  S.reqSug = sb_suggest(q, on_sug, (void *)(uintptr_t)S.tok);
}
/* Every catalogue there is to ask, the addons taking turns. Only the addresses are kept */
static void cats_list(void) {
  char full[QCAP], bare[QCAP];
  search_ask(S.askedQ, 1, full, sizeof full);
  search_ask(S.askedQ, 0, bare, sizeof bare);
  int max = low_memory() ? NASK_LOW : NASK, had = S.ncat;
  CatalogDef *d = malloc((size_t)max * sizeof *d);
  int n = d ? sb_search_defs(bare, d, max) : 0, imdbToo = 0;
  for (int c = 0; c < n; c++) {
    free(S.cat[c].url);
    S.cat[c].url = strdup(d[c].url);
    snprintf(S.cat[c].type, sizeof S.cat[c].type, "%s", d[c].type);
    imdbToo = imdbToo || !strncmp(d[c].path, CINEMETA, strlen(CINEMETA));
  }
  /* Cinemeta knows a title's year. The others look for the number in its name */
  if (imdbToo && strcmp(full, bare) && sb_search_defs(full, d, max) == n)
    for (int c = 0; c < n; c++)
      if (!strncmp(d[c].path, CINEMETA, strlen(CINEMETA))) {
        free(S.cat[c].url);
        S.cat[c].url = strdup(d[c].url);
      }
  free(d);
  if (!n) {
    char enc[QCAP * 3], url[QCAP * 3 + 96];
    urlenc(full, enc, sizeof enc);
    static const char *const ty[2] = { "movie", "series" }; /* no installed catalog searches: Cinemeta's */
    for (; n < 2; n++) {
      snprintf(url, sizeof url, CINEMETA "/catalog/%s/top/search=%s.json", ty[n], enc);
      free(S.cat[n].url);
      S.cat[n].url = strdup(url);
      snprintf(S.cat[n].type, sizeof S.cat[n].type, "%s", ty[n]);
    }
  }
  for (int c = n; c < had; c++)
    free(S.cat[c].url), S.cat[c].url = NULL;
  S.ncat = n;
  if (S.nasked > n)
    S.nasked = n;
}
static void cat_ask(int c) {
  /* A small device (Firestick): its previews' lane keeps no connections, so everything stays on the quick one. Else
     every other one of the first group, and all later ones, are on the previews' lane: idle on Search */
  int bg = !low_memory() && ((c & 1) || c >= NGROUP);
  S.cat[c].done = S.cat[c].fail = S.cat[c].parked = 0;
  void *token = CAT_TOKEN(c);
  unsigned req = S.cat[c].url ? sb_search_catalog(S.cat[c].url, S.cat[c].type, 20, bg, on_cat, token) : 0;
  if (S.cat[c].done || token != CAT_TOKEN(c))
    return; /* (answered before it returned) */
  S.cat[c].req = req;
  if (!S.cat[c].url)
    on_cat(NULL, 0, token);
}
static void group_go(void) {
  if (S.nasked < S.ncat && !S.cat[S.nasked].url)
    cats_list(); /* (back from memory: only how many is known) */
  int c = S.nasked, end = c + NGROUP < S.ncat ? c + NGROUP : S.ncat;
  S.nasked = end;
  S.groupAt = app_now();
  SSTAT("asked %d catalog(s)", end - c);
  unsigned tok = S.catTok;
  for (; c < end && tok == S.catTok; c++)
    cat_ask(c);
}
static void cat_go(void) {
  cats_clear();
  S.catGone = 1;
  S.tCats = (int)((app_now() - qAt) * 1000);
  cats_list();
  group_go();
}
static void cat_now(void) {
  if (S.catPending) {
    S.catPending = 0;
    cat_go();
  }
}
/* Letters picked with the arrows come seconds apart, so a pause alone does not mean the query is whole */
static int typing_done(void) {
  if (S.whole)
    return 1;
#if SB_WEBOS
  if (webos_ime_active())
    return 0;
#endif
  return app_now() - S.handAt >= TYPED_PAUSE;
}
/* The next group, once most of the last one answered, or at once when the viewer nears the end of what there is */
static void more_tick(void) {
  if (!S.q[0] || S.askPending || S.catPending || !S.catGone || S.nasked >= S.ncat || !typing_done())
    return;
  int out = outstanding(), end = S.nearEnd || (S.zone == RESULTS && S.items.n - S.ri <= 2 * SGC);
  S.nearEnd = 0;
  if (out * 4 <= NGROUP || (end && out < NGROUP) || app_now() - S.groupAt >= GROUP_WAIT)
    group_go();
}
/* The title page that opens next gets the connections. Coming back asks again for what had not answered */
static void cats_park(void) {
  for (int c = 0; c < S.nasked; c++)
    if (!S.cat[c].done) {
      S.cat[c].parked = 1;
      if (S.cat[c].req)
        net_cancel(S.cat[c].req);
      S.cat[c].req = 0;
    }
}
static void cats_resume(void) {
  unsigned tok = ++S.catTok;
  for (int c = 0; c < S.nasked && tok == S.catTok; c++)
    if (S.cat[c].parked)
      cat_ask(c);
}

/* ---- Live TV ---- */
static int live_same(const LiveHit *a, const LiveHit *b) {
  return !strcmp(a->channel.id, b->channel.id) && !strcmp(a->source, b->source) && a->byShow == b->byShow &&
         (!a->byShow || a->show.start == b->show.start);
}
/* Whatever is on screen stays where it is: the posters while the channels come and go above them, and the channels
   themselves once the viewer has moved in */
static void live_set(const LiveHit *next, int n) {
  int had = S.nlive, order[LMAX], k = 0;
  unsigned used = 0;
  char id[sizeof next->channel.id] = "";
  if (S.moved)
    for (int i = 0; i < had; i++)
      for (int j = 0; j < n; j++)
        if (!(used & 1u << j) && live_same(&liveHit[i], &next[j])) {
          if (S.zone == LIVE && i == S.li)
            S.li = k, snprintf(id, sizeof id, "%s", next[j].channel.id);
          used |= 1u << j;
          order[k++] = j;
          break;
        }
  for (int j = 0; j < n; j++)
    if (!(used & 1u << j))
      order[k++] = j;
  float before = live_h();
  for (int i = 0; i < n; i++)
    liveHit[i] = next[order[i]];
  S.nlive = n;
  liveMade++;
  if (!had && n) {
    S.liveFold = S.touched;
    timer_start(&S.liveIn, 0.3f);
    tween_set(&S.liveX, 0);
  }
  if (live_h() != before)
    tween_set(&S.gridY, S.gridY.v + before - live_h());
  results_draw_state();
}
static void live_tick(void) {
  static LiveHit next[LMAX];
  if (!S.q[0] || form_touch() || !livefind_available()) { /* (a phone lists titles only) */
    if (S.nlive)
      live_set(next, 0);
    return;
  }
  if (typing_done())
    livefind_want();
  unsigned v = livefind_version();
  time_t clock = time(NULL);
  if (S.askPending || (!S.liveStale && ((v == S.liveVer && clock / 60 == S.liveMin) || app_now() - S.liveAt < 0.25)))
    return;
  char q[QCAP];
  search_ask(S.q, 1, q, sizeof q);
  S.liveStale = 0;
  S.liveVer = v;
  S.liveMin = clock / 60; /* a programme starts or ends */
  S.liveAt = app_now();
  int n = q[0] ? livefind_query(q, clock, next, LMAX) : 0;
  live_set(next, n < 0 ? 0 : n > LMAX ? LMAX : n);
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
  S.zone = show_keys() ? KEYS : QUERY_FIELD;
  S.si = S.nsug = 0;
  results_clear();
  qAt = app_now();
  qLogged = 0;
  S.catPending = 0;
  S.askPending = !from_memory();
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
    S.whole = 0; /* it sends every pause while someone types there */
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
  CatalogDef d[NGROUP];
  int n = sb_search_defs("a", d, NGROUP);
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
  if (!(S.zone == RESULTS && S.items.n) && !(S.zone == LIVE && S.nlive))
    S.zone = query_is_field() ? QUERY_FIELD : KEYS;
  cats_resume();
  timer_start(&S.in, 0.42f);
  results_draw_state();
  if (SB_PHONE_TYPE)
    S.seq = httpd_typed(0, NULL, 0); /* Ignore input sent before this visit. */
  S.typedAt = app_now() - 0.8;
  phone_ask();
}
static void leave(void) {
  S.focusResults = 0;
  cats_park();
#if SB_WEBOS
  webos_ime_close();
#else
  if (native_field() && SDL_IsTextInputActive())
    SDL_StopTextInput();
#endif
} /* Search keeps its query and results for when you come back */
static const Item *focused(void) {
  return S.zone == RESULTS && S.ri < S.items.n ? &S.items.items[S.ri]
         : S.zone == LIVE && S.li < S.nlive    ? &liveHit[S.li].channel
                                               : NULL;
}
static void open_result(const Item *it) {
  if (searchScope != store_scope_serial())
    return; /* another profile's results, a frame before they go */
  history_add(S.q);
  search_open_item(it);
}
void search_open_item(const Item *it) {
  if (strcmp(it->type, "tv"))
    app_open_item(it);
  else if (best_on()) /* a channel tunes in, as it does in its own list (catgrid.c) */
    player_choose_best("tv", it->id, it->id);
  else
    streams_show("tv", it->id, it->id, it->name, "");
}
static void history_choose(void) {
  if (recentIdx == history_last()) {
    recentOff = !recentOff;
    store_set("searchHistoryOff", recentOff ? "true" : "false");
    recent = (Recent){ 0 };
  } else if (recentIdx == recent.n) {
    recent = (Recent){ 0 };
  } else if (recentDelete) {
    recent_remove(&recent, recentIdx);
  } else {
    replace_query(recent.q[recentIdx]);
    submit_query();
    return;
  }
  history_save();
  smem_clear();
  if (recentIdx >= recent.n)
    recentIdx = recent.n ? recent.n - 1 : 0;
  recentDelete = 0;
}
#if SB_WEBOS
static void ime_tick(void) {
  if (!webos_ime_active())
    return;
  char text[QCAP];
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
    S.zone = KEYS;
  }
}
static void remote_keys(int a, int b) {
  (void)a;
  (void)b;
  topnav_leave();
  S.focusResults = kbTyped = 0;
  manualKeys = !manualKeys;
  S.zone = manualKeys ? KEYS : QUERY_FIELD;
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
/* Down from the names, or straight in when there are none */
static void go_down(void) {
  if (S.nlive && S.ri < SGC) {
    S.zone = LIVE;
    S.moved = 1;
  } else if (S.items.n) { /* to the poster left before (the first, for a new query) */
    S.zone = RESULTS;
    S.moved = 1;
  } else if (can_retry())
    S.zone = RETRY;
}
/* From the keys or the query box toward the results */
static void go_in(void) {
  if (!S.q[0]) {
    S.zone = HISTORY;
    recentIdx = recentDelete = 0;
  } else if (S.nsug) {
    S.zone = CHIPS;
    S.si = 0;
  } else
    go_down();
}
static void go_back(void) { /* and back. Channels found late come into view */
  S.zone = show_keys() ? KEYS : QUERY_FIELD;
  S.liveFold = 0;
}
static int go_up(void) { /* above the channels, or above the first row when there are none */
  if (S.nsug)
    S.zone = CHIPS;
  else
    topnav_focus();
  return 1;
}
/* A channel opens from its card. (A poster says where it is itself, ui/widgets.h) */
static float liveMid[2];
static int origin(float *x, float *y) {
  if (S.zone != LIVE || !S.nlive || topNav.active)
    return 0;
  *x = liveMid[0];
  *y = liveMid[1];
  return 1;
}
static int play_key(int k) {
  if ((k != K_PLAY && k != K_PLAYPAUSE) || S.zone != LIVE)
    return 0;
  history_add(S.q);
  player_choose_best("tv", liveHit[S.li].channel.id, liveHit[S.li].channel.id);
  return 1;
}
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
      S.zone = query_is_field() ? QUERY_FIELD : KEYS;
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
      if (native_field() && !kbTyped)
        native_input();
      else
        submit_query(); /* (Enter, after typing on a keyboard) */
    } else if (k == K_UP) {
      topnav_focus();
    } else if (k == K_DOWN && show_keys()) {
      S.zone = KEYS;
      S.kr = S.kc = 0;
    } else if (k == K_DOWN || k == K_RIGHT) {
      go_in();
    } else if (k == K_BACK) {
      return 0;
    }
    kbTyped = 0;
    if (S.zone == RESULTS || S.zone == LIVE)
      S.whole = 1;
    return 1;
  }
  if (kbTyped && k == K_OK && S.zone == KEYS) {
    submit_query();
    return 1;
  }
  if (k != K_OK)
    kbTyped = 0;
  if (play_key(k))
    return 1;
  if (S.zone == KEYS) {
    S.handAt = app_now();
    /* the keys keep their left-to-right order in every language, so the arrows move the way they look; the side
       toward the results is the right (the left in a right-to-left language, where the keyboard sits on the right) */
    int rtl = app_rtl(), vk = rtl ? app_mirror_key(k) : k, last = search_key_row_len(S.kr) - 1;
    int out = rtl ? (vk == K_LEFT && S.kc == 0) : (vk == K_RIGHT && S.kc == last);
    float x, y, w;
    search_key_pos(key_at(S.kr, S.kc), &x, &y, &w);
    float mx = x + w / 2;
    if (out)
      go_in();
    else if (vk == K_LEFT) {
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
  } else if (S.zone == CHIPS) {
    if (k == K_LEFT) {
      if (S.si > 0)
        S.si--;
      else
        go_back();
    } else if (k == K_RIGHT) {
      if (S.si < S.nsug - 1)
        S.si++;
    } else if (k == K_DOWN) {
      go_down();
    } else if (k == K_UP) {
      topnav_focus();
      return 1;
    } else if (k == K_OK) {
      replace_query(S.sug[S.si]);
      submit_query();
    } else if (k == K_BACK) {
      go_back();
      return 1;
    }
    if (k != K_OK && z0 == S.zone && si0 == S.si)
      nudge_start(&S.nudge, k);
  } else if (S.zone == LIVE) {
    int li0 = S.li;
    S.liveFold = 0;
    S.touched = 1;
    if (k == K_LEFT) {
      if (S.li > 0)
        S.li--;
      else
        go_back();
    } else if (k == K_RIGHT) {
      if (S.li < S.nlive - 1)
        S.li++;
    } else if (k == K_UP) {
      return go_up();
    } else if (k == K_DOWN) {
      if (S.items.n)
        to_results();
    } else if (k == K_OK) { /* (the app opens a card itself when OK comes up) */
      Item it = liveHit[S.li].channel;
      open_result(&it);
      return 1;
    } else if (k == K_BACK) {
      go_back();
      return 1;
    }
    if (z0 == S.zone && li0 == S.li)
      nudge_start(&S.nudge, k);
  } else if (S.zone == RETRY) {
    if (k == K_OK)
      retry(0, 0);
    else if (k == K_UP)
      return go_up();
    else if (k == K_LEFT || k == K_BACK)
      go_back();
    else
      nudge_start(&S.nudge, k);
    return 1;
  } else {
    int r = S.ri / C, c = S.ri % C;
    S.touched = 1;
    if (k == K_LEFT) {
      if (c > 0)
        S.ri--;
      else
        go_back();
    } else if (k == K_RIGHT) {
      if (c < C - 1 && S.ri < S.items.n - 1)
        S.ri++;
    } else if (k == K_UP) {
      if (r > 0)
        S.ri -= C;
      else if (S.nlive) {
        S.zone = LIVE;
        S.liveFold = 0;
      } else
        return go_up();
    } else if (k == K_DOWN) {
      if (S.ri + C < S.items.n)
        S.ri += C;
      else if (r < (S.items.n - 1) / C)
        S.ri = S.items.n - 1;
    } else if (k == K_OK) {
      open_result(&S.items.items[S.ri]);
      return 1;
    } else if (k == K_BACK) {
      go_back();
      return 1;
    }
    if (z0 == S.zone && ri0 == S.ri)
      nudge_start(&S.nudge, k);
  }
  if (S.zone == RESULTS || S.zone == LIVE)
    S.whole = 1; /* nobody is typing any more */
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
  if (now - at0 < 0.5 || S.zone != RESULTS)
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
  tween_tick(&S.liveX, dt);
  timer_tick(&S.liveIn, dt);
  tween_tick(&S.gridY, dt);
  if (S.askPending && app_now() >= S.askAt) {
    S.askPending = 0;
    ask();
  }
  if (S.catPending && app_now() >= S.catAt) {
    S.catPending = 0;
    cat_go();
  }
  phone_tick();
  live_tick();
  more_tick();
  note_seen();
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
  if (!app_ptr_hold()) { /* (the focus came from pointing: nothing moves under the pointer) */
    tween_to(&S.gridY, -scroll_target(), 0.3f, EASE_OUT);
    float x0 = S.li * (LCARD_W + LCARD_GAP), at = S.liveX.to;
    if (x0 + at < 0)
      at = -x0;
    else if (x0 + LCARD_W + at > GRID_W)
      at = GRID_W - x0 - LCARD_W;
    tween_to(&S.liveX, at, 0.3f, EASE_OUT);
  }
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
  S.handAt = app_now();
  if (S.zone != KEYS || S.kr != kr || S.kc != kc) {
    S.zone = KEYS;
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
  S.zone = CHIPS;
  S.si = i;
}
static void res_focus(int i, int b) {
  (void)b;
  ptr_off();
  S.zone = RESULTS;
  S.ri = i;
  S.moved = S.touched = 1;
}
static void live_focus(int i, int b) {
  (void)b;
  ptr_off();
  S.zone = LIVE;
  S.li = i;
  S.liveFold = 0;
  S.moved = S.touched = 1;
}
static void live_show(int a, int b) { /* the channels found late, from the hint line */
  (void)a;
  (void)b;
  live_focus(0, 0);
  S.whole = 1;
}
static void retry_focus(int a, int b) {
  (void)a;
  (void)b;
  ptr_off();
  S.zone = RETRY;
}
static void query_focus(int a, int b) {
  (void)a;
  (void)b;
  ptr_off();
  S.zone = query_is_field() ? QUERY_FIELD : KEYS;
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
    const char *label = item                 ? recent.q[i]
                        : i < history_last() ? T("Clear all")
                        : recentOff          ? T("Turn on search history")
                                             : T("Turn off and clear history");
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
      text_draw("×", dx + 31, y + (62 - text_line_height(32)) / 2, 32, 500, del ? NOIR_INK : WHITE_A(205), 0, 60,
                ALIGN_CENTER);
      hit_add(dx, y, 62, 62, history_focus, NULL, i, 1);
    }
  }
}
/* the last letter typed is Hebrew or Arabic: the next one goes to its left */
static int ends_rtl(const char *q) {
  for (const char *p = q + strlen(q); p > q;) {
    unsigned char c = (unsigned char)*--p;
    if ((c & 0xc0) == 0x80 || c <= '@')
      continue;
    return (c >= 0xd6 && c <= 0xdd) || c == 0xef;
  }
  return app_rtl();
}
/* the hint line over the results: made when the query, what was found or the language change */
enum { HINT_FOUND, HINT_CLOSEST, HINT_BUSY, HINT_FAILED, HINT_NONE };
static int hint_state(int busy) {
  if (!S.items.n)
    return S.nlive ? HINT_FOUND : busy ? HINT_BUSY : S.allFailed ? HINT_FAILED : HINT_NONE;
  if (busy || S.nlive)
    return HINT_FOUND;
  int near = 0; /* (no more than an actor's films or a translated name: the source knows why it sent them) */
  for (int i = 0; i < S.items.n; i++) {
    if (!S.rank[i].near && S.rank[i].tier % SEARCH_YEAR >= SEARCH_WORDS)
      return HINT_FOUND;
    near = near || S.rank[i].near;
  }
  return near ? HINT_CLOSEST : HINT_FOUND;
}
static void hint_draw(float rx, float ry, int rtl, int busy, int act) {
  static char h[260], hq[sizeof S.q];
  static int hn = -1;
  static unsigned hLg;
  int hs = hint_state(busy), al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  if (hLg != i18n_gen() || hn != hs || strcmp(hq, S.q)) {
    hLg = i18n_gen();
    hn = hs;
    snprintf(hq, sizeof hq, "%s", S.q);
    snprintf(h, sizeof h, "%s",
             hs == HINT_BUSY      ? T("Searching…")
             : hs == HINT_FAILED  ? T("Search is unavailable right now. Try again in a moment")
             : hs == HINT_CLOSEST ? T1("No title called “{q}”. These are the closest", "q", S.q)
             : hs == HINT_NONE    ? T1("No results for “{q}”", "q", S.q)
                                  : T1("Results for “{q}”", "q", S.q));
  }
  if (hs != HINT_FAILED && hs != HINT_NONE) {
    float side = 0; /* what the far end of the line says */
    int hidden = S.nlive && S.zone != LIVE && scroll_target() >= LIVE_H;
    if (hidden) { /* the channels are above the screen: Up leads there */
      const char *label = T("Live TV");
      float w = text_width(label, 22, 650, 0) + 74, x = rtl ? rx - GRID_W : rx + GRID_W - w, h2 = 38, y = ry - 5;
      noir_pill(x, y, w, h2, h2 / 2, 0, 0);
      gfx_circle(rtl ? x + w - 21 : x + 21, y + h2 / 2, 5, NOIR_LIVE);
      text_draw(label, rtl ? x + w - 36 : x + 36, y + (h2 - text_line_height(22)) / 2, 22, 650, WHITE_A(235), 0, 0, al);
      icon_draw("k_up", rtl ? x + 12 : x + w - 30, y + 10, 18, WHITE_A(205));
      hit_act(x, y - 6, w, h2 + 12, live_show, 0, 0);
      side = w + 24;
    } else if (busy && hs == HINT_FOUND) {
      const char *label = T("Searching…");
      side = text_draw(label, rtl ? rx - GRID_W : rx + GRID_W, ry, 22, 500, WHITE_A(160), 0, 320,
                       rtl ? ALIGN_LEFT : ALIGN_RIGHT) +
             24;
    }
    text_draw(h, rx, ry, 24, 600, WHITE_A(191), 0, GRID_W - side, al);
    return;
  }
  /* nothing to show: what happened, and what to do about it */
  const char *more = hs == HINT_FAILED ? NULL
                     : S.anyFailed     ? T("Some addons didn’t answer.")
                                       : T("Check the spelling, or try fewer words.");
  float cx = rx + (rtl ? -1 : 1) * GRID_W / 2, y = ry + (S.nsug ? 84 : 64);
  if (S.nsug)
    text_draw(T("Try one of these"), rx, ry, 24, 600, WHITE_A(191), 0, GRID_W, al);
  empty_art(hs == HINT_FAILED ? SB_ART_EMPTY_OFFLINE : SB_ART_EMPTY_RESULTS, cx, y, 360);
  y += 298;
  y += 43 * text_draw_wrapped(h, cx, y, GRID_W - 64, 2, 32, TEXT_DISPLAY, WHITE_A(235), 0, ALIGN_CENTER, 43) + 8;
  if (more) {
    text_draw(more, cx, y, 26, TEXT_READING, WHITE_A(190), 0, GRID_W - 64, ALIGN_CENTER);
    y += 46;
  }
  if (can_retry()) {
    const char *label = T("Try again");
    int f = act && S.zone == RETRY;
    float w = text_width(label, 26, 650, 0) + 72, x = cx - w / 2 + (f ? nudge_x(&S.nudge) : 0);
    y += 14 + (f ? nudge_y(&S.nudge) : 0);
    noir_pill(x, y, w, 62, 31, f, 0);
    text_draw(label, x + w / 2, y + (62 - text_line_height(26)) / 2, 26, 650, f ? NOIR_INK : WHITE_A(232), 0, 0,
              ALIGN_CENTER);
    hit_add(x, y, w, 62, retry_focus, retry, 0, 0);
  }
}
/* When a programme is on, in the viewer's own time */
static void live_when(const LiveHit *h, time_t now, char *out, size_t cap) {
  struct tm at, today;
  char clock[24] = "";
  out[0] = 0;
  if (!h->show.title[0])
    return;
  if (h->live) {
    snprintf(out, cap, "%s", T("On now"));
    return;
  }
  if (!localtime_r(&h->show.start, &at) || !localtime_r(&now, &today))
    return;
  sb_fmt_clock(&at, !strcmp(i18n_lang(), "en"), clock, sizeof clock);
  today.tm_hour = 12; /* (noon: a day either side stays that day when the clocks change) */
  today.tm_min = today.tm_sec = 0;
  struct tm noon = at;
  noon.tm_hour = 12;
  noon.tm_min = noon.tm_sec = 0;
  noon.tm_isdst = today.tm_isdst = -1;
  int days = (int)lround(difftime(mktime(&noon), mktime(&today)) / 86400);
  static const char *const D[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
  if (days == 1)
    snprintf(out, cap, "%s", T1("Tomorrow at {t}", "t", clock));
  else if (days > 1)
    snprintf(out, cap, "%s %s", T(D[at.tm_wday]), clock);
  else
    snprintf(out, cap, "%s", clock);
}
/* The lines of each card: made when the channels, the language or the minute change */
static struct {
  char top[256], mid[96], when[96], source[64];
  int lines; /* of top */
} liveText[LMAX];
static void live_words(void) {
  static unsigned lg, seen;
  static int n = -1;
  static time_t minute;
  if (lg == i18n_gen() && n == S.nlive && seen == liveMade && minute == S.liveMin)
    return;
  lg = i18n_gen();
  n = S.nlive;
  seen = liveMade;
  minute = S.liveMin;
  for (int i = 0; i < n; i++) {
    const LiveHit *h = &liveHit[i];
    const char *name = h->channel.name[0] ? h->channel.name : T("Live TV");
    snprintf(liveText[i].top, sizeof liveText[i].top, "%s", h->show.title[0] ? h->show.title : name);
    snprintf(liveText[i].mid, sizeof liveText[i].mid, "%.95s", h->show.title[0] ? name : "");
    live_when(h, time(NULL), liveText[i].when, sizeof liveText[i].when);
    snprintf(liveText[i].source, sizeof liveText[i].source, "%s", h->source);
    liveText[i].lines = text_wrap_count(liveText[i].top, LCARD_TW, 2, 26, 650, 0);
  }
}
static void live_draw(float rx, int rtl, int act) {
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  live_words();
  gfx_opacity_push(S.liveIn.on ? timer_x(&S.liveIn) : 1);
  text_draw(T("Live TV"), rx, 0, 26, 700, WHITE_A(242), 0, GRID_W, al);
  gfx_clip_push(rtl ? rx - GRID_W - 22 : rx - 22, LCARD_Y - 12, GRID_W + 44, LCARD_H + 36);
  for (int i = 0; i < S.nlive; i++) {
    const LiveHit *h = &liveHit[i];
    int f = act && S.zone == LIVE && S.li == i;
    float at = i * (LCARD_W + LCARD_GAP) + S.liveX.v;
    if (at >= GRID_W + 22 || at + LCARD_W <= -22)
      continue;
    float x = (rtl ? rx - at - LCARD_W : rx + at) + (f ? nudge_x(&S.nudge) : 0),
          y = LCARD_Y + (f ? nudge_y(&S.nudge) : 0);
    noir_pill(x, y, LCARD_W, LCARD_H, 18, f, 0);
    if (f) {
      liveMid[0] = x + LCARD_W / 2;
      liveMid[1] = grid_top() + S.gridY.v + y + LCARD_H / 2;
    }
    if (f && app_hold_progress() > 0)
      hold_trace_draw(x, y, LCARD_W, LCARD_H, 18, ease_apply(EASE_IN_OUT, app_hold_progress()));
    float px = rtl ? x + LCARD_W - 14 - 112 : x + 14, aspect = 0;
    gfx_rrect(px, y + 14, 112, LCARD_H - 28, 12, f ? RGBA(12, 16, 26, 215) : RGBA(8, 11, 18, 92));
    const char *image = h->channel.logo[0] ? h->channel.logo : h->channel.poster;
    GLuint logo = *image ? img_get(image, 100, 72, &aspect) : 0;
    if (logo && aspect > 0) {
      float w = fminf(100, 72 * aspect), hh = w / aspect;
      gfx_image(logo, px + 56 - w / 2, y + LCARD_H / 2 - hh / 2, w, hh, 5, WHITE_A(255), 0, 0, 1, 1);
    }
    float tx = rtl ? px - 18 : px + 112 + 18, tw = LCARD_TW, dir = rtl ? -1 : 1, used = 0;
    int channel = liveText[i].mid[0] != 0, last = liveText[i].when[0] || liveText[i].source[0];
    float ly = y + (LCARD_H - liveText[i].lines * 31 - (channel + last) * 29) / 2;
    text_draw_wrapped(liveText[i].top, tx, ly, tw, 2, 26, 650, f ? NOIR_INK : WHITE_A(250), 0, al, 31);
    ly += liveText[i].lines * 31 + 1;
    if (channel) {
      text_draw(liveText[i].mid, tx, ly, 22, 550, f ? NOIR_INK_SUB : WHITE_A(205), 0, tw, al);
      ly += 29;
    }
    if (liveText[i].when[0]) {
      if (h->live) {
        gfx_circle(tx + dir * 6, ly + text_line_height(22) / 2, 5.5f, f ? RGB(14, 128, 74) : NOIR_LIVE);
        used = 20;
      }
      used += text_draw(liveText[i].when, tx + dir * used, ly, 22, 650, f ? NOIR_INK : WHITE_A(242), 0, tw - used, al);
    }
    if (used > 0 && liveText[i].source[0]) {
      gfx_circle(tx + dir * (used + 13), ly + text_line_height(22) / 2 + 1, 2.5f, f ? NOIR_INK_SUB : WHITE_A(150));
      used += 26;
    }
    if (liveText[i].source[0] && used < tw - 40)
      text_draw(liveText[i].source, tx + dir * used, ly, 22, 500, f ? NOIR_INK_SUB : WHITE_A(175), 0, tw - used, al);
    hit_add(x, y, LCARD_W, LCARD_H, live_focus, NULL, i, 0);
  }
  gfx_clip_pop();
  gfx_opacity_pop();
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
  float cw = S.q[0] ? text_width(S.q, 32, 600, 0) : 0, room = 552 - 120;
  /* The end being typed stays in sight: a long query runs out at its start. Words in the other direction from the
     page's end where they began */
  int back = S.q[0] && ends_rtl(S.q);
  float slip = cw > room && back == rtl ? cw - room : 0;
  if (S.q[0]) {
    gfx_clip_push(rtl ? tx - room : tx, qy, room + 4, 76);
    if (sel_on())
      gfx_rect(rtl ? tx - (cw < room ? cw : room) : tx, qy + 20, cw < room ? cw : room, 36,
               col_alpha(ACC | 0xff000000u, 0.4f));
    text_draw(S.q, rtl ? tx + slip : tx - slip, qy + (76 - th) / 2, 32, 600, WHITE_A(255), 0, slip ? 0 : room,
              rtl ? ALIGN_RIGHT : ALIGN_LEFT);
    gfx_clip_pop();
    if (cw > room)
      cw = room;
  } else
    text_draw(livefind_available() ? T("Search titles and Live TV") : T("Search films and series"),
              rtl ? tx - 14 : tx + 14, qy + (76 - th) / 2, 32, 500, WHITE_A(133), 0, room,
              rtl ? ALIGN_RIGHT : ALIGN_LEFT);
  {
    float want = S.q[0] && back == rtl ? cw + 4 : S.q[0] ? -4 : 0;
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
    if (act && S.zone == KEYS) {
      gfx_offset_push(nudge_x(&S.nudge), nudge_y(&S.nudge));
      gfx_shadow(S.kfx.v, S.kfy.v + 6, S.kfw.v, 66, 15, 22, BLACK_A(118));
      gfx_rrect_v(S.kfx.v, S.kfy.v, S.kfw.v, 66, 15, NOIR_PEARL_TOP, NOIR_PEARL_BOT);
      gfx_ring(S.kfx.v, S.kfy.v, S.kfw.v, 66, 15, 1.5f, WHITE_A(250));
      gfx_offset_pop();
    }
    for (int i = 0; i < NK + 3; i++) {
      float x, y, w;
      key_rect(i, &x, &y, &w);
      int f = act && S.zone == KEYS && key_at(S.kr, S.kc) == i;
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
  if (S.drawn || busy)
    hint_draw(rx, ry, rtl, busy, act);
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
    float want = S.zone == CHIPS || app_ptr_hold() ? S.sugX.v : 0;
    if (S.zone == CHIPS && !app_ptr_hold()) {
      float L = xs[S.si] + want;
      if (L < 0)
        want -= L;
      else if (L + ws[S.si] > GRID_W)
        want -= L + ws[S.si] - GRID_W;
    }
    tween_to(&S.sugX, want, 0.25f, EASE_OUT); /* the focused one whole */
    gfx_clip_push(rtl ? rx - GRID_W : rx, ry - 6, GRID_W, 74);
    for (int i = 0; i < S.nsug; i++) {
      int f = act && S.zone == CHIPS && i == S.si;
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
  gfx_offset_push(0, gy + 12 + S.gridY.v);
  float lh = live_h();
  if (lh > 0 && S.gridY.v > -lh)
    live_draw(rx, rtl, act);
  gfx_offset_push(nudge_x(&S.nudge) * (S.zone == RESULTS), nudge_y(&S.nudge) * (S.zone == RESULTS));
  int fi = act && S.zone == RESULTS && S.ri < S.items.n ? S.ri : -1;
  float hp = app_hold_progress();
  /* the rows on screen, and the next one's pictures behind them */
  int r0 = (int)((-S.gridY.v - lh - SPITCH) / SPITCH), r1 = (int)((-S.gridY.v - lh + SB_H - gy) / SPITCH);
  if (r0 < 0)
    r0 = 0;
  for (int pass = 0; pass < 2; pass++)
    for (int i = r0 * SGC; i < S.items.n && i < (r1 + 2) * SGC; i++) {
      if ((i == fi) != pass)
        continue; /* the focused poster last, over its neighbours as it grows */
      int row = i / SGC;
      float x = rtl ? SB_W - RIGHT_X - PW - (i % SGC) * SCOLW : RIGHT_X + (i % SGC) * SCOLW, y = lh + row * SPITCH;
      const Item *it = &S.items.items[i];
      const TmdbLoc *L = tmdb_loc(it->type, it->id, 1); /* translated poster and name, in place when they land */
      const char *src = L && L->poster && L->poster[0] ? L->poster : S.pu[i];
      int channel = !strcmp(it->type, "tv");
      if (row > r1) {
        if (*src && !channel) {
          img_prefetch_mode(1);
          img_get_shaped(src, PW, PH, CARD_R, 0);
          img_prefetch_mode(0);
        }
        continue;
      }
      unsigned long long lk = lift_key(&S, i);
      float lift = lift_begin(lk, pass, pass ? hp : 0, x, y, PW, PH, CARD_R);
      if (channel) { /* a channel sends its logo as the poster: whole, on a plate */
        float aspect = 0;
        const char *logo = it->logo[0] ? it->logo : src;
        GLuint t = *logo ? img_get(logo, 176, 176, &aspect) : 0;
        gfx_rrect_v(x, y, PW, PH, CARD_R, NOIR_OBS_TOP, NOIR_OBS_BASE);
        gfx_ring(x, y, PW, PH, CARD_R, 1.2f, WHITE_A(38));
        if (t && aspect > 0) {
          float w = fminf(176, 176 * aspect), h = w / aspect;
          gfx_image(t, x + (PW - w) / 2, y + (PH - h) / 2, w, h, 6, WHITE_A(255), 0, 0, 1, 1);
        }
      } else {
        GLuint t = *src ? img_get_shaped(src, PW, PH, CARD_R, 0) : 0;
        if (t && i == 0 && (qLogged & 6) == 4) {
          qLogged |= 2;
          SSTAT("first poster on screen");
        }
        if (!t && (!*src || img_shaped_failed(src, PW, PH, CARD_R, 0)))
          ph_surface(x, y, PW, PH, CARD_R);
        else
          ph_picture(t, x, y, PW, PH, CARD_R, WHITE_A(255));
      }
      if (pass && hp > 0)
        hold_trace_draw(x, y, PW, PH, CARD_R, ease_apply(EASE_IN_OUT, hp));
      lift_end(lk, x, y, PW, PH, CARD_R);
      hit_add(x, y, PW, SPITCH - 8, res_focus, NULL, i, 0);
      float under =
          fminf(1, (y + S.gridY.v + SPITCH) / 90); /* the names of a row that has gone up do not stay behind */
      if (under > 0) {
        gfx_opacity_push(under);
        text_draw_wrapped(L && L->name && L->name[0] ? L->name : it->name, rtl ? x + PW - 2 : x + 2,
                          y + PH + 8 + 16 * lift, PW - 4, 2, 25, 600, pass ? WHITE_A(255) : WHITE_A(212), 0, al, 29);
        gfx_opacity_pop();
      }
    }

  gfx_offset_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
  gfx_clip_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
}
#ifndef SB_SEARCH_TEST
Screen searchScreen = { .enter = enter,
                        .leave = leave,
                        .key = key,
                        .tick = tick,
                        .draw = draw,
                        .focused = focused,
                        .open = open_result,
                        .text = text_in,
                        .edit = edit,
                        .origin = origin };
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
  return S.q[0] && (S.askPending || S.catPending || S.loading);
}
int search_sug_list(const char **out, int max) {
  int n = 0;
  for (int i = 0; i < S.nsug && n < max; i++)
    out[n++] = S.sug[i];
  return n;
}
void search_now(void) {
  S.whole = 1;
  if (S.askPending) {
    S.askPending = 0;
    ask();
  }
  cat_now();
}
void search_shown(int n) {
  if (n > S.items.n)
    n = S.items.n;
  S.moved = 1;
  if (n > S.seen)
    S.seen = n;
  S.nearEnd = S.items.n - n < 12;
}
int search_failed(void) {
  return can_retry();
}
void search_retry(void) {
  if (can_retry())
    ask_again();
}
