/* The episode calendar. Only the open sheet asks for metadata. Keep compact copies
   of the dates and labels: the next answer may evict a series from the shared cache. */
#include "screens/calendar.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/nuvio_merge.h"
#include "core/prof.h"
#include "core/reltime.h"
#include "core/store.h"
#include "core/upnext.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/icon.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

enum { SHOWS = 64, LOOKUPS = 12, PENDING = 2, VIDEOS = 2048, EVENTS = 2048, MONTHS = 12, VISIBLE = 6 };
typedef struct {
  char id[64], name[256];
  double recent;
  int done, gone;
} Show;
typedef struct {
  int month, day, show, season, episode;
  char title[144];
} Event;
typedef struct {
  unsigned scope, library;
  int profile;
  Scr from;
  int today, now, month; /* months counted from January of year 0 */
  Show shows[SHOWS];
  int count, cached, next, asked, waiting, partial;
  uintptr_t request[SHOWS];
  Event *events;
  int n, capacity;
  int rows[EVENTS], length, pos, top, moved, days[32];
  double opened;
} Calendar;
static Calendar *C;
static Screen sheet;
static uintptr_t serial;

static void copy_label(char *out, size_t cap, const char *s) {
  size_t n = strlen(s);
  if (n >= cap) {
    n = cap - 1;
    while (n && ((unsigned char)s[n] & 0xc0) == 0x80)
      n--;
  }
  memcpy(out, s, n);
  out[n] = 0;
}

static int days_in(int month) {
  static const int days[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  int y = month / 12;
  return days[month % 12] + (month % 12 == 1 && y % 4 == 0 && (y % 100 != 0 || y % 400 == 0));
}
static int weekday(int month) { /* Sunday first, independent of DST */
  struct tm t = { .tm_year = month / 12 - 1900, .tm_mon = month % 12, .tm_mday = 1 };
  timegm(&t);
  return t.tm_wday;
}
static int digit(char c) {
  return c >= '0' && c <= '9';
}
static int pair(const char *p) {
  return digit(p[0]) && digit(p[1]) ? 10 * (p[0] - '0') + p[1] - '0' : -1;
}
/* The common release reader treats an unzoned timestamp as UTC. Check the
   spelling and ranges first: timegm would silently roll Feb 30 into March. */
static int valid_time(const char *p) {
  if (*p != 'T' && *p != ' ')
    return 0;
  int h = pair(p + 1);
  if (h < 0 || h > 23 || p[3] != ':' || pair(p + 4) < 0 || pair(p + 4) > 59)
    return 0;
  p += 6;
  if (*p == ':') {
    if (pair(++p) < 0 || pair(p) > 59)
      return 0;
    p += 2;
    if (*p == '.') {
      if (!digit(*++p))
        return 0;
      while (digit(*p))
        p++;
    }
  }
  if (!*p || (*p == 'Z' && !p[1]))
    return 1;
  if (*p != '+' && *p != '-')
    return 0;
  h = pair(++p);
  if (h < 0 || h > 14)
    return 0;
  p += 2;
  if (!*p)
    return 1;
  p += *p == ':';
  int m = pair(p);
  return m >= 0 && m < 60 && (h != 14 || !m) && !p[2];
}
static int release_day(const cJSON *video, Event *e) {
  const char *keys[] = { "released", "firstAired" };
  time_t best = 0;
  int found = 0;
  /* As on the title page, take the later valid release. A date alone is
     already a calendar day. Only a timestamp can cross a local day boundary. */
  for (int i = 0; i < 2; i++) {
    const char *p = js_str(video, keys[i], "");
    if (strlen(p) < 10 || p[4] != '-' || p[7] != '-' || pair(p) < 0 || pair(p + 2) < 0)
      continue;
    int y = pair(p) * 100 + pair(p + 2), m = pair(p + 5), d = pair(p + 8);
    int month = y * 12 + m - 1;
    if (m < 1 || m > 12 || month < C->now - MONTHS - 1 || d < 1 || d > days_in(month) || (p[10] && !valid_time(p + 10)))
      continue;
    if (month > C->now + MONTHS + 1)
      return 0; /* a later release outside our window supersedes the earlier one */
    time_t at;
    if (!sb_parse_release(p, &at) || (found && (at < best || (at == best && p[10]))))
      continue;
    if (p[10]) {
      struct tm local;
      if (!localtime_r(&at, &local))
        continue;
      month = (local.tm_year + 1900) * 12 + local.tm_mon;
      d = local.tm_mday;
    }
    e->month = month;
    e->day = d;
    found = 1;
    best = at;
  }
  return found && abs(e->month - C->now) <= MONTHS;
}

static int eligible(const cJSON *item) {
  const char *id = js_str(item, "_id", "");
  if (!*id || strlen(id) >= sizeof C->shows[0].id || !item->string || strcmp(id, item->string) ||
      strcmp(js_str(item, "type", ""), "series") || !*js_str(item, "name", ""))
    return 0;
  NmStatus status = nm_status(item);
  if (status == NM_HOLD || status == NM_DROPPED)
    return 0;
  if (!js_bool(item, "removed", 1))
    return 1;
  /* never saved: one in the middle of an episode, or one whose last episode was seen in the last 60 days, as Continue
     Watching has it: its next one is what the calendar is for */
  const cJSON *state = js_obj(item, "state");
  double offset = js_num(state, "timeOffset", 0), duration = js_num(state, "duration", 0);
  if (!js_bool(item, "temp", 0))
    return 0;
  if ((offset <= 0 || sb_place_done(offset, duration, 0)) &&
      (lib_seen_at(item) < ((double)time(NULL) - 60.0 * 86400) * 1000 || !lib_in_history(id)))
    return 0;
  const cJSON *mark = js_obj(store_node("cwDismissed"), id);
  return !mark ||
         (nm_row_ms(cJSON_GetObjectItemCaseSensitive(state, "lastWatched")) > js_num(mark, "at", 0) &&
          (offset != js_num(mark, "offset", 0) || strcmp(js_str(state, "video_id", ""), js_str(mark, "vid", ""))));
}
static void collect(void) {
  const cJSON *item;
  cJSON_ArrayForEach(item, lib_all()) {
    if (!eligible(item))
      continue;
    const char *id = js_str(item, "_id", "");
    double recent = nm_row_ms(cJSON_GetObjectItemCaseSensitive(item, "_mtime"));
    if (!recent)
      recent = nm_row_ms(cJSON_GetObjectItemCaseSensitive(js_obj(item, "state"), "lastWatched"));
    if (C->count == SHOWS) {
      C->partial = 1;
      if (recent <= C->shows[SHOWS - 1].recent)
        continue;
    }
    int pos = 0;
    while (pos < C->count && C->shows[pos].recent >= recent)
      pos++;
    if (C->count < SHOWS)
      C->count++;
    int n = C->count - 1;
    memmove(C->shows + pos + 1, C->shows + pos, (size_t)(n - pos) * sizeof(Show));
    Show *show = C->shows + pos;
    show->recent = recent;
    strcpy(show->id, id);
    copy_label(show->name, sizeof show->name, js_str(item, "name", ""));
  }
}

static int compare_rows(const void *a, const void *b) {
  const Event *x = &C->events[*(const int *)a], *y = &C->events[*(const int *)b];
  if (x->day != y->day)
    return x->day - y->day;
  if (x->show != y->show) {
    int byName = strcmp(C->shows[x->show].name, C->shows[y->show].name);
    return byName ? byName : x->show - y->show;
  }
  if (x->season != y->season)
    return x->season - y->season;
  return x->episode - y->episode;
}
static void select_row(int pos) {
  C->pos = pos;
  if (C->top > pos)
    C->top = pos;
  if (C->top <= pos - VISIBLE)
    C->top = pos - VISIBLE + 1;
  if (C->top > C->length - VISIBLE)
    C->top = C->length > VISIBLE ? C->length - VISIBLE : 0;
}
static void agenda(void) {
  /* A newly arrived show can sort before the focused one. Keep the same
     episode under OK once the viewer starts browsing. */
  int keep = C->length && C->moved ? C->rows[C->pos] : -1;
  C->length = 0;
  memset(C->days, 0, sizeof C->days);
  for (int i = 0; i < C->n; i++) {
    const Event *e = C->events + i;
    if (e->month == C->month && !C->shows[e->show].gone) {
      C->rows[C->length++] = i;
      C->days[e->day]++;
    }
  }
  qsort(C->rows, (size_t)C->length, sizeof C->rows[0], compare_rows);
  int pos = 0;
  for (int i = 0; i < C->length; i++) {
    if (C->rows[i] == keep) {
      pos = i;
      break;
    }
    if (C->month == C->now && C->events[C->rows[i]].day < C->today)
      pos = i + 1;
  }
  if (pos && pos == C->length)
    pos--;
  if (keep < 0)
    C->top = pos;
  select_row(pos);
}

static void read_show(int index, const cJSON *meta) {
  Show *s = C->shows + index;
  s->done = 1;
  const cJSON *videos = js_arr(meta, "videos");
  if (!videos || strcmp(js_str(meta, "id", s->id), s->id) || strcmp(js_str(meta, "type", "series"), "series")) {
    C->partial = 1;
    return;
  }
  int start = C->n, visited = 0;
  /* Long-running shows usually put their newest episodes at the end. */
  const cJSON *first = videos->child;
  for (const cJSON *v = first ? first->prev : NULL; v; v = v == first ? NULL : v->prev) {
    if (++visited > VIDEOS || C->n == EVENTS) {
      C->partial = 1;
      break;
    }
    double sn = js_num(v, "season", -1), en = js_num(v, "episode", js_num(v, "number", 0));
    const char *name = js_str(v, "title", "");
    if (!*name)
      name = js_str(v, "name", "");
    while (*name == ' ')
      name++;
    if (!(sn >= 1 && sn <= 9999 && en >= 1 && en <= 99999) || sn != (int)sn || en != (int)en || sb_video_is_tba(v) ||
        (!strncasecmp(name, "TBA", 3) && (!name[3] || name[3] == ' ')) || !strcasecmp(name, "To be announced"))
      continue;
    Event e = { .show = index, .season = (int)sn, .episode = (int)en };
    if (!release_day(v, &e))
      continue;
    int j = start;
    while (j < C->n && (C->events[j].season != e.season || C->events[j].episode != e.episode))
      j++;
    if (j < C->n)
      continue;
    if (C->capacity == C->n) {
      int cap = C->capacity ? C->capacity * 2 : 32;
      Event *more = realloc(C->events, (size_t)cap * sizeof *more);
      if (!more) {
        C->partial = 1;
        break;
      }
      C->capacity = cap;
      C->events = more;
    }
    copy_label(e.title, sizeof e.title, name);
    C->events[C->n++] = e;
  }
  if (C->n != start)
    agenda();
}

static void dismiss(void) {
  if (C)
    free(C->events);
  free(C);
  C = NULL;
  if (app_overlay == &sheet)
    app_overlay = NULL;
}
static int active(void) {
  if (!C)
    return 0;
  if (app_overlay != &sheet || SCR != C->from || C->scope != store_scope_serial() || C->profile != prof_current() ||
      !sb_signed_in()) {
    dismiss();
    return 0;
  }
  if (C->library != lib_version()) {
    /* Sync can remove a title while the calendar is up. Don't restart the
       lookup budget on a sync, and never retain a pointer into the library. */
    C->library = lib_version();
    for (int i = 0; i < C->count; i++)
      C->shows[i].gone = !eligible(lib_get(C->shows[i].id));
    agenda();
  }
  return 1;
}

/* sb_meta owns its requests and may call back synchronously. Keep the limit
   across rapid close/reopen cycles too. A ticket never points into freed UI. */
static int outstanding;
static void received(cJSON *meta, void *ud) {
  outstanding--;
  if (!active())
    return;
  for (int i = 0; i < C->count; i++)
    if (C->request[i] == (uintptr_t)ud) {
      C->request[i] = 0;
      C->waiting--;
      if (!C->shows[i].gone)
        read_show(i, meta);
      return;
    }
}
static int loading(void) {
  return C->next < C->count || C->waiting;
}
static void tick(float dt) {
  (void)dt;
  if (!active() || !loading())
    return;
  /* At most one cached list or one new lookup each frame. Read memory
     before any network answers can displace it. */
  while (C->cached < C->count) {
    int i = C->cached++;
    if (C->shows[i].gone)
      continue;
    const cJSON *meta = sb_meta_cached("series", C->shows[i].id);
    if (meta) {
      read_show(i, meta);
      return;
    }
  }
  if (app_now() - C->opened >= 20) {
    /* The shared loader owns any outstanding requests. Give a slow or
       offline service a finite window, then leave the cached agenda usable. */
    C->partial = 1;
    C->next = C->count;
    C->waiting = 0;
    memset(C->request, 0, sizeof C->request);
    return;
  }
  while (C->next < C->count) {
    int i = C->next;
    Show *s = &C->shows[i];
    if (s->done || s->gone) {
      C->next++;
      continue;
    }
    if (C->asked >= LOOKUPS) {
      C->partial = 1;
      C->next = C->count;
      return;
    }
    /* On a quick reopen, let the prior visit's lookups fill the shared
       cache before starting more. Their callbacks cannot populate this UI. */
    if (outstanding > C->waiting || outstanding >= PENDING || app_now() - C->opened < 0.25)
      return;
    C->next++;
    C->asked++;
    C->waiting++;
    outstanding++;
    if (!++serial)
      serial++;
    C->request[i] = serial;
    sb_meta("series", s->id, received, (void *)serial);
    return;
  }
}

static void details(void) {
  /* Settings may itself have been opened from a detail page. That page has
     one saved title, so pushing another would overwrite the return target. */
  if (SCR != SCR_LIB || !C->length)
    return;
  const Event *e = &C->events[C->rows[C->pos]];
  const Show *show = C->shows + e->show;
  const cJSON *item = lib_get(show->id);
  if (!eligible(item))
    return;
  DetailParams p = { 0 };
  p.focusSeason = e->season;
  p.focusEpisode = e->episode;
  strcpy(p.it.type, "series");
  strcpy(p.it.id, show->id);
  strcpy(p.it.name, show->name);
  copy_label(p.it.poster, sizeof p.it.poster, js_str(item, "poster", ""));
  copy_label(p.it.background, sizeof p.it.background, js_str(item, "background", ""));
  copy_label(p.it.logo, sizeof p.it.logo, js_str(item, "logo", ""));
  dismiss();
  app_go(SCR_DETAIL, &p, 0);
}
static void change_month(int month) {
  if (abs(month - C->now) > MONTHS)
    return;
  C->month = month;
  C->moved = 0;
  agenda();
}
static int key(int k) {
  if (!active())
    return 1;
  if (k == K_BACK || k == K_EXIT)
    dismiss();
  else if (k == K_LEFT || k == K_RIGHT)
    change_month(C->month + (k == K_LEFT ? -1 : 1));
  else if (k == K_GREEN)
    change_month(C->now);
  else if (k == K_OK)
    details();
  else if (C->length && (k == K_UP || k == K_DOWN || k == K_CH_UP || k == K_CH_DOWN)) {
    int step = k == K_UP ? -1 : k == K_DOWN ? 1 : k == K_CH_UP ? -VISIBLE : VISIBLE;
    int pos = C->pos + step;
    C->moved = 1;
    select_row(pos < 0 ? 0 : pos >= C->length ? C->length - 1 : pos);
  }
  return 1;
}
static void action(int k, int unused) {
  (void)unused;
  key(k);
}
static void jump(int day, int month) {
  if (!active() || C->month != month)
    return;
  if (!day) {
    change_month(C->now);
    return;
  }
  for (int i = 0; i < C->length; i++)
    if (C->events[C->rows[i]].day == day) {
      C->moved = 1;
      select_row(i);
      return;
    }
}
/* Hit data uses the stable event index. An answer arriving between pointer
   down and release must never open the title that slid into the old row. */
static void focus(int event, int open) {
  if (!active())
    return;
  for (int i = C->top; i < C->length && i < C->top + VISIBLE; i++)
    if (C->rows[i] == event) {
      C->moved = 1;
      select_row(i);
      if (open)
        details();
      return;
    }
}
static void click(int event, int unused) {
  (void)unused;
  focus(event, 1);
}

/* Logical coordinates. The app has already mirrored Left and Right. */
static float x_at(float x, float w) {
  return app_rtl() ? 1920 - x - w : x;
}
static void label(const char *s, float x, float y, float w, int px, int weight, uint32_t color) {
  text_draw(s, x_at(x, 0), y - text_line_height(px) / 2.0f, px, weight, color, 0, w, ALIGN_START);
}
static void center(const char *s, float x, float y, float w, int px, int weight, uint32_t color) {
  text_draw(s, x_at(x, 0), y - text_line_height(px) / 2.0f, px, weight, color, 0, w, ALIGN_CENTER);
}
static void arrow(float x, int k, int enabled) {
  float left = x_at(x - 32, 64);
  if (enabled) {
    int hover = app_ptr_over(left, 212, 64, 64);
    gfx_circle(left + 32, 244, 31, hover ? NOIR_PEARL_TOP : WHITE_A(18u));
    gfx_ring(left + 1, 213, 62, 62, 31, 1.2f, WHITE_A(hover ? 245u : 34u));
    hit_act(left, 212, 64, 64, action, k, 0);
    icon_draw(app_mirror_key(k) == K_LEFT ? "k_left" : "k_right", left + 15, 227, 34, hover ? NOIR_INK : WHITE_A(255u));
  } else
    icon_draw(app_mirror_key(k) == K_LEFT ? "k_left" : "k_right", left + 15, 227, 34, WHITE_A(65u));
}
static const char *const weekdays[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const shortDays[] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char *const months[] = { "January", "February", "March",     "April",   "May",      "June",
                                      "July",    "August",   "September", "October", "November", "December" };

static void grid(int first) {
  char buf[128];
  int today = C->month == C->now ? C->today : 0;
  int selected = C->length ? C->events[C->rows[C->pos]].day : 0;
  snprintf(buf, sizeof buf, "%s %d", T(months[C->month % 12]), C->month / 12);
  center(buf, 514, 244, 550, 38, TEXT_DISPLAY, WHITE_A(255u));
  arrow(182, K_LEFT, C->month > C->now - MONTHS);
  arrow(846, K_RIGHT, C->month < C->now + MONTHS);
  for (int i = 0; i < 7; i++)
    center(T(shortDays[i]), 514 + (i - 3) * 106, 323, 102, 24, 600, WHITE_A(190u));
  int days = days_in(C->month);
  for (int d = 1; d <= days; d++) {
    int i = first + d - 1, dots = C->days[d], sel = d == selected;
    float cx = 514 + (i % 7 - 3) * 106, cy = 396 + (i / 7) * 86, x = x_at(cx - 46, 92);
    if (sel) {
      noir_cta(x, cy - 38, 92, 76, 20, 1, 1);
    } else if (dots) {
      gfx_rrect(x, cy - 38, 92, 76, 20, acc_a(0.22f));
      gfx_ring(x, cy - 38, 92, 76, 20, 1.2f, col_alpha(ACC2 | 0xff000000u, 0.45f));
    }
    if (d == today || (dots && app_ptr_over(x, cy - 38, 92, 76)))
      gfx_ring(x, cy - 38, 92, 76, 20, 2.5f, WHITE_A(235u));
    snprintf(buf, sizeof buf, "%d", d);
    center(buf, cx, cy - (dots ? 6 : 0), 86, 30, dots || d == today ? 700 : 450,
           sel ? ACC_FG : WHITE_A(dots || d == today ? 255 : 168u));
    if (dots) {
      hit_act(x, cy - 38, 92, 76, jump, d, C->month);
      if (dots > 3)
        dots = 3;
      for (int j = 0; j < dots; j++)
        gfx_circle(x + 46 + 11 * (j - (dots - 1) * 0.5f), cy + 22, 3.8f, sel ? ACC_FG : ACC2);
    }
  }
}
static void draw_agenda(int first) {
  char buf[320], season[12], episode[12];
  label(T("Episodes"), 976, 244, 525, 33, TEXT_DISPLAY, WHITE_A(255u));
  if (!C->length) {
    const char *msg = !C->count   ? T("Save a series to see its release dates.")
                      : loading() ? T("Checking release dates…")
                                  : T("No known releases this month.");
    text_draw_wrapped(msg, x_at(1362, 0), 532, 680, 3, 29, 500, WHITE_A(200u), 0, ALIGN_CENTER, 40);
    return;
  }
  snprintf(buf, sizeof buf, "%d / %d", C->pos + 1, C->length);
  text_draw(buf, x_at(1740, 0), 244 - text_line_height(24) / 2.0f, 24, 600, WHITE_A(185u), 0, 215, ALIGN_END);
  for (int i = C->top; i < C->length && i < C->top + VISIBLE; i++) {
    int index = C->rows[i], sel = C->pos == i;
    const Event *e = C->events + index;
    float x = x_at(964, 784), cy = 333 + (i - C->top) * 98;
    hit_add(x, cy - 46, 784, 92, focus, click, index, 0);
    if (sel) {
      noir_pill(x, cy - 46, 784, 92, 18, 1, 0);
    } else {
      gfx_rrect(x, cy - 46, 784, 92, 18, WHITE_A(10u));
      gfx_ring(x, cy - 46, 784, 92, 18, 1.0f, WHITE_A(20u));
    }
    snprintf(buf, sizeof buf, "%02d", e->day);
    center(buf, 1039, cy - 13, 128, 32, 700, sel ? NOIR_INK : ACC3);
    int day = (first + e->day - 1) % 7;
    const char *wd = e->month == C->now && e->day == C->today ? T("Today") : T(weekdays[day]);
    if (text_width(wd, 22, 500, 0) > 138)
      wd = T(shortDays[day]);
    center(wd, 1039, cy + 19, 138, 22, 500, sel ? NOIR_INK_SUB : WHITE_A(205u));
    gfx_rect(x_at(1114, 1), cy - 25, 1, 50, sel ? RGBA(10, 14, 23, 52u) : WHITE_A(42u));
    label(C->shows[e->show].name, 1138, cy - 16, 580, 28, 700, sel ? NOIR_INK : WHITE_A(255u));
    snprintf(season, sizeof season, "%d", e->season);
    snprintf(episode, sizeof episode, "%d", e->episode);
    snprintf(buf, sizeof buf, "%s%s%s", T2("S{s}E{e}", "s", season, "e", episode), e->title[0] ? "  ·  " : "",
             e->title);
    label(buf, 1138, cy + 18, 580, 23, sel ? 500 : 450, sel ? NOIR_INK_SUB : WHITE_A(198u));
  }
  if (C->length > VISIBLE) {
    float h = fmaxf(24, 580.0f * VISIBLE / C->length), x = x_at(1764, 5);
    gfx_rrect(x, 288, 5, 580, 2.5f, WHITE_A(30u));
    gfx_rrect(x, 288 + (580 - h) * C->top / (C->length - VISIBLE), 5, h, 2.5f, ACC2);
  }
}
static void draw(void) {
  if (!active())
    return;
  noir_scrim(0.78f);
  hit_act(0, 0, SB_W, SB_H, action, K_BACK, 0);
  float scale = fminf(SB_W / 1920.0f, SB_H / 1080.0f);
  gfx_offset_push((SB_W - 1920 * scale) / 2, (SB_H - 1080 * scale) / 2);
  gfx_scale_push(scale, scale, 0, 0);
  hit_shield(92, 70, 1736, 940);
  gfx_shadow(92, 86, 1736, 940, 38, 76, BLACK_A(175u));
  gfx_rrect_v(92, 70, 1736, 940, 38, NOIR_OBS_TOP, NOIR_OBS_BASE);
  gfx_rrect_v(92, 70, 1736, 940 * 0.36f, 38, WHITE_A(14u), WHITE_A(0u));
  lglass_rim(92, 70, 1736, 940, 38, 0, 0.30f, 1);
  gfx_ring(92, 70, 1736, 940, 38, 1.5f, WHITE_A(44u));
  label(T("Release calendar"), 146, 136, 1000, 48, TEXT_DISPLAY, WHITE_A(255u));
  float w = key_hint(x_at(1768, 0), 136, K_BACK, T("Back"), WHITE_A(228u), !app_rtl());
  hit_act(x_at(1754 - w, w + 28), 101, w + 28, 70, action, K_BACK, 0);
  noir_divider(146, 192, 1628, 0.9f);
  gfx_rrect_v(x_at(922, 1), 224, 1.5f, 320, 0, WHITE_A(0u), WHITE_A(46u));
  gfx_rrect_v(x_at(922, 1), 544, 1.5f, 320, 0, WHITE_A(46u), WHITE_A(0u));
  int first = weekday(C->month);
  grid(first);
  draw_agenda(first);
  noir_divider(146, 896, 1628, 0.9f);
  float tx = x_at(148, 220);
  int hover = app_ptr_over(tx, 921, 220, 60);
  if (hover)
    noir_pill(tx, 921, 220, 60, 30, 0, 1);
  key_hint(x_at(160, 0), 951, K_GREEN, T("Today"), WHITE_A(245u), app_rtl());
  hit_act(tx, 921, 220, 60, jump, 0, C->month);
  if (loading() ? C->length > 0 : C->partial)
    label(loading() ? T("Checking release dates…") : T("Some release dates may be missing."), 399, 951, 754, 23, 500,
          WHITE_A(200u));
  if (C->length) {
    key_hint(x_at(1190, 0), 951, K_UP, NULL, WHITE_A(220u), app_rtl());
    key_hint(x_at(1240, 0), 951, K_DOWN, T("Scroll"), WHITE_A(220u), app_rtl());
    hit_act(x_at(1184, 50), 918, 50, 66, action, K_UP, 0);
    hit_act(x_at(1234, 220), 918, 220, 66, action, K_DOWN, 0);
    if (SCR == SCR_LIB) {
      w = key_hint(x_at(1768, 0), 951, K_OK, T("Details"), WHITE_A(245u), !app_rtl());
      hit_act(x_at(1754 - w, w + 28), 918, w + 28, 66, click, C->rows[C->pos], 0);
    }
  }
  gfx_scale_pop();
  gfx_offset_pop();
}
static Screen sheet = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };

void calendar_show(void) {
  if (app_overlay || (SCR != SCR_LIB && SCR != SCR_SET) || !sb_signed_in())
    return;
  time_t now = time(NULL);
  struct tm local;
  if (!localtime_r(&now, &local))
    return;
  dismiss();
  C = calloc(1, sizeof *C);
  if (!C) {
    toast(T("Could not load title"), 2000, NULL);
    return;
  }
  C->scope = store_scope_serial();
  C->profile = prof_current();
  C->library = lib_version();
  C->from = SCR;
  C->today = local.tm_mday;
  C->month = C->now = (local.tm_year + 1900) * 12 + local.tm_mon;
  C->opened = app_now();
  collect();
  app_overlay = &sheet;
}
