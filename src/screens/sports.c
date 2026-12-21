#include "screens/sports.h"
#include "core/best.h"
#include "core/f1cal.h"
#include "core/form.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/livefind.h"
#include "core/livekept.h"
#include "core/partyapp.h"
#include "core/reltime.h"
#include "core/store.h"
#include "screens/cwmenu.h"
#include "screens/player.h"
#include "screens/profiles.h"
#include "screens/saver.h"
#include "screens/search.h"
#include "screens/streams.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EDGE 124.0f
#define WIDTH (SB_W - 2 * EDGE)
#define TITLE_Y 104.0f
#define CHIP_Y 212.0f
#define CHIP_H 54.0f
#define LIST_Y 292.0f
#define ROW_H 95.0f
#define ROW_BOX 87.0f
#define ROWS 8
#define SIDE_W 536.0f
#define SIDE_GAP 32.0f
#define ROWS_MAX 200

enum { SHOW_ALL = SPORT_COUNT, SHOW_REMINDERS, CHIPS }; /* the chips after the sports */
enum { Z_FIND, Z_CHIPS, Z_LIST, Z_SIDE };
static struct {
  int on, sport, zone, row, top, session;
  int fromBar; /* the bar above had the focus: Down comes to the first control */
  int chip[CHIPS], chips;
  float scroll, scrollTo; /* the chips, when they do not all fit */
  LiveRow rows[ROWS_MAX];
  int n;
  Reminder kept[REMINDERS_MAX];
  int nkept;
  char keyId[64]; /* what the focused row is, whatever moves around it */
  time_t keyStart;
  unsigned version, scope, cal, store, lang;
  time_t minute;
  LiveInfo info;
} S;

/* ---- tuning in ---- */
static void tune(const char *id, const char *name) {
  if (best_on())
    player_choose_best("tv", id, id);
  else
    streams_show("tv", id, id, name, "");
}
void live_find_open(void) {
  app_go(SCR_SEARCH, NULL, 0);
#if SB_WEBOS
  search_open_keyboard();
#endif
}

/* ---- words ---- */
static int cut(const char *s, int most) { /* how many bytes to keep: never part of a letter */
  int n = (int)strlen(s);
  if (n <= most)
    return n;
  for (n = most; n && ((unsigned char)s[n] & 0xc0) == 0x80;)
    n--;
  return n;
}
static void clock_text(time_t t, char *out, size_t cap) {
  struct tm tm;
  out[0] = 0;
  if (localtime_r(&t, &tm))
    sb_fmt_clock(&tm, !strcmp(i18n_lang(), "en"), out, cap);
}
static int days_from_now(time_t t, time_t now) { /* by the calendar on the wall, so a clock change does not matter */
  struct tm a, b;
  if (!localtime_r(&t, &a) || !localtime_r(&now, &b))
    return 0;
  a.tm_hour = b.tm_hour = 12;
  a.tm_min = a.tm_sec = b.tm_min = b.tm_sec = 0;
  a.tm_isdst = b.tm_isdst = -1;
  return (int)lround(difftime(mktime(&a), mktime(&b)) / 86400);
}
static const char *const WEEKDAYS[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char *const MONTHS[] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
static void day_text(time_t t, time_t now, int utc, char *out, size_t cap) {
  struct tm tm;
  int days = days_from_now(t, now);
  if (!utc && days >= 0 && days < 2)
    snprintf(out, cap, "%s", days ? T("Tomorrow") : T("Today"));
  else if (utc ? gmtime_r(&t, &tm) == NULL : localtime_r(&t, &tm) == NULL)
    out[0] = 0;
  else if (days > 0 && days < 7)
    snprintf(out, cap, "%s", T(WEEKDAYS[tm.tm_wday]));
  else {
    char d[8];
    snprintf(d, sizeof d, "%d", tm.tm_mday);
    snprintf(out, cap, "%s", T2("{month} {day}", "month", T(MONTHS[tm.tm_mon]), "day", d));
  }
}
static void when_text(time_t t, time_t now, char *out, size_t cap) {
  char clock[24], day[64];
  clock_text(t, clock, sizeof clock);
  day_text(t, now, 0, day, sizeof day);
  snprintf(out, cap, "%s · %s", day, clock);
}
static void left_text(time_t end, time_t now, char *out, size_t cap) {
  int minutes = (int)((end - now + 30) / 60);
  char length[32];
  sb_fmt_runtime(minutes, length, sizeof length);
  snprintf(out, cap, "%s", minutes > 0 ? T1("{t} left", "t", length) : T("Less than a minute left"));
}
static const char *chip_name(int c) {
  return c == SHOW_ALL ? T("Sport channels") : c == SHOW_REMINDERS ? T("Reminders") : T(livewords_sport(c));
}

/* ---- the list ---- */
static const char *row_id(int i) {
  return i < 0 || i >= S.n ? "" : S.sport == SHOW_REMINDERS ? S.kept[i].channel : livefind_id(S.rows[i].channel);
}
static const char *row_name(int i) {
  const char *s = livefind_name(S.rows[i].channel);
  return *s || S.sport != SHOW_REMINDERS ? s : S.kept[i].name;
}
static void remember_row(void) {
  snprintf(S.keyId, sizeof S.keyId, "%s", row_id(S.row));
  S.keyStart = S.row < S.n ? S.rows[S.row].show.start : 0;
}
static void keep_in_view(void) {
  if (S.row >= S.n)
    S.row = S.n ? S.n - 1 : 0;
  if (S.top > S.n - ROWS)
    S.top = S.n - ROWS;
  if (S.row < S.top)
    S.top = S.row;
  if (S.row >= S.top + ROWS)
    S.top = S.row - ROWS + 1;
  if (S.top < 0)
    S.top = 0;
}
static void read_chips(time_t now) {
  unsigned got = livefind_sports(now);
  S.chips = 0;
  for (int c = 0; c < CHIPS; c++)
    if (c == SPORT_F1 || c == S.sport || (c < SHOW_REMINDERS ? got >> c & 1 : S.nkept > 0))
      S.chip[S.chips++] = c;
}
/* The rows again, with the highlight on the same programme and at the same height. */
static void rebuild(time_t now, int same) {
  int below = S.row - S.top, at = -1;
  S.nkept = reminders(S.kept, REMINDERS_MAX, now);
  if (S.sport == SHOW_REMINDERS) {
    S.n = S.nkept;
    for (int i = 0; i < S.n; i++) {
      LiveRow *r = &S.rows[i];
      memset(r, 0, sizeof *r);
      r->channel = *S.kept[i].channel ? livefind_find(S.kept[i].channel) : -1;
      r->show.start = S.kept[i].start;
      r->show.end = S.kept[i].end;
      _Static_assert(sizeof r->show.title == sizeof S.kept[i].title, "the same length");
      memcpy(r->show.title, S.kept[i].title, sizeof r->show.title);
    }
  } else
    S.n = livefind_sport(S.sport, now, S.rows, ROWS_MAX);
  livefind_info(&S.info);
  read_chips(now);
  S.version = livefind_version();
  S.store = store_serial();
  S.cal = f1cal_version();
  S.minute = now / 60;
  for (int pass = 0; same && pass < 2 && at < 0; pass++) /* the programme, else its channel */
    for (int i = 0; i < S.n && at < 0; i++)
      if (!strcmp(row_id(i), S.keyId) && (pass || S.rows[i].show.start == S.keyStart))
        at = i;
  if (at >= 0) {
    S.row = at;
    S.top = at - below;
  } else if (!same)
    S.row = S.top = 0;
  keep_in_view();
  remember_row();
}
static void select_row(int i) {
  S.zone = Z_LIST;
  S.row = i < 0 ? 0 : i;
  keep_in_view();
  remember_row();
}
static void select_sport(int sport) {
  S.sport = sport;
  S.session = 0;
  rebuild(time(NULL), 0);
}
static int failed_list(void) {
  return !S.n && S.info.failed && !livefind_loading() && S.sport != SHOW_REMINDERS;
}

/* ---- the race weekend ---- */
static int show_f1(void) {
  return S.sport == SPORT_F1;
}
/* The row for a session: on one of the viewer's channels while it runs. The nearest start wins. */
static int session_row(const F1Session *s) {
  int best = -1;
  double off = 0;
  if (!show_f1() || s->dayOnly)
    return -1;
  for (int i = 0; i < S.n; i++) {
    const TvShow *p = &S.rows[i].show;
    double d = fabs(difftime(p->start, s->start));
    if (*p->title && p->start <= s->start + 900 && p->end > s->start + 600 && d <= 3 * 3600 && (best < 0 || d < off)) {
      best = i;
      off = d;
    }
  }
  return best;
}
static int side_can(int i, time_t now) { /* a session that is not over */
  const F1Race *r = f1cal_next(now);
  return show_f1() && r && i >= 0 && i < r->n && r->session[i].end > now;
}
static int side_first(time_t now) {
  for (int i = 0; i < F1_KINDS; i++)
    if (side_can(i, now))
      return i;
  return -1;
}
static int side_retry(time_t now) {
  return show_f1() && f1cal_state(now) == F1CAL_FAILED;
}
static int side_enter(time_t now) {
  int i = side_can(S.session, now) ? S.session : side_first(now);
  if (i < 0 && !side_retry(now))
    return 0;
  S.session = i < 0 ? 0 : i;
  S.zone = Z_SIDE;
  return 1;
}

/* ---- shapes ---- */
static float at_x(float x, float w) {
  return app_rtl() ? SB_W - x - w : x;
}
static void label(const char *s, float x, float y, float w, int px, int weight, uint32_t color) {
  text_draw(s, at_x(x, 0), y - text_line_height(px) / 2.0f, px, weight, color, 0, w, ALIGN_START);
}
static void label_end(const char *s, float x, float y, float w, int px, int weight, uint32_t color) {
  text_draw(s, at_x(x, 0), y - text_line_height(px) / 2.0f, px, weight, color, 0, w, ALIGN_END);
}
static void centred(const char *s, float x, float y, float w, int px, int weight, uint32_t color) {
  text_draw(s, at_x(x, 0), y - text_line_height(px) / 2.0f, px, weight, color, 0, w, ALIGN_CENTER);
}
/* A pill with an optional icon before its words. x is the logical left edge. */
static void button(const char *icon, const char *s, float x, float y, float w, float h, int focus, int selected) {
  noir_pill(at_x(x, w), y, w, h, h / 2, focus, selected);
  uint32_t color = focus ? NOIR_INK : WHITE_A(240);
  if (icon)
    icon_draw(icon, at_x(x + 24, 26), y + h / 2 - 13, 26, color);
  centred(s, x + w / 2 + (icon ? 17 : 0), y + h / 2, w - (icon ? 84 : 36), 25, 650, color);
}
static float button_w(const char *icon, const char *s, float most) {
  return fminf(most, text_width(s, 25, 650, 0) + (icon ? 86 : 60));
}

/* ---- the small card: a programme or a session that is still to come ---- */
enum { DO_REMIND, DO_FORGET, DO_WATCH, DO_SHOW, DO_CLOSE };
static struct {
  Reminder what;
  char about[300], id[64], name[96]; /* id, name: the channel to watch or show */
  time_t start; /* the programme to show in the list */
  const char *note;
  int todo[4], n, at;
} K;
static Screen card;
static void card_close(void) {
  if (app_overlay == &card)
    app_overlay = NULL;
}
static void card_open(void) {
  if (app_overlay)
    return;
  K.at = 0;
  app_overlay = &card;
}
static void card_add(int what) {
  K.todo[K.n++] = what;
}
static void card_do(int what) {
  time_t now = time(NULL);
  card_close();
  if (what == DO_REMIND) {
    if (reminder_add(&K.what, now))
      partyapp_toast(T("Reminder set. Keep Noir open until then."), 3600);
    else {
      char n[8];
      snprintf(n, sizeof n, "%d", REMINDERS_MAX);
      partyapp_toast(K.what.start > now ? T1("You can keep {n} reminders. Remove one to add another.", "n", n)
                                        : T("It has already started."), 4200);
    }
    rebuild(now, 1);
  } else if (what == DO_FORGET) {
    reminder_remove(K.what.channel, K.what.start, K.what.title);
    if (S.sport == SHOW_REMINDERS && reminders(S.kept, REMINDERS_MAX, now) == 0) {
      S.zone = Z_CHIPS; /* the list is empty now */
      select_sport(SPORT_F1);
    } else
      rebuild(now, 1);
  } else if (what == DO_WATCH)
    tune(K.id, K.name);
  else if (what == DO_SHOW)
    for (int i = 0; i < S.n; i++)
      if (S.rows[i].show.start == K.start && !strcmp(row_id(i), K.id)) {
        select_row(i);
        break;
      }
}
static const char *card_label(int what) {
  return what == DO_REMIND   ? T("Remind me")
         : what == DO_FORGET ? T("Remove reminder")
         : what == DO_WATCH  ? T("Watch this channel now")
         : what == DO_SHOW   ? T("Show it in the list")
                             : T("Back");
}
static int card_key(int k) {
  if (k == K_BACK || k == K_EXIT)
    card_close();
  else if (k == K_UP || k == K_DOWN)
    K.at = (K.at + (k == K_DOWN ? 1 : K.n - 1)) % K.n;
  else if (k == K_OK)
    card_do(K.todo[K.at]);
  return 1;
}
static void card_hit(int what, int act) {
  for (int i = 0; i < K.n; i++)
    if (K.todo[i] == what) {
      K.at = i;
      if (act)
        card_do(what);
      return;
    }
}
static void card_focus(int what, int unused) {
  (void)unused;
  card_hit(what, 0);
}
static void card_act(int what, int unused) {
  (void)unused;
  card_hit(what, 1);
}
static void close_act(int a, int b) {
  (void)a;
  (void)b;
  if (app_overlay && app_overlay->key)
    app_overlay->key(K_BACK);
}
static void card_draw_all(void) {
  const float w = 860, pad = 52;
  int lines = text_wrap_count(K.what.title, w - 2 * pad, 2, 36, TEXT_DISPLAY, 0);
  int notes = K.note ? text_wrap_count(K.note, w - 2 * pad, 3, 23, 500, 0) : 0;
  float h = 46 + lines * 46 + 12 + 34 + (notes ? 18 + notes * 32 : 0) + 30 + K.n * 72 + 38;
  float x = (SB_W - w) / 2, y = (SB_H - h) / 2;
  noir_scrim(0.8f);
  hit_act(0, 0, SB_W, SB_H, close_act, 0, 0);
  noir_card_frame(NULL, x, y, w, h, 34);
  hit_shield(x, y, w, h);
  float ty = y + 46;
  text_draw_wrapped(K.what.title, at_x(x + pad, 0), ty, w - 2 * pad, 2, 36, TEXT_DISPLAY, WHITE_A(255), 0, ALIGN_START, 46);
  ty += lines * 46 + 12;
  label(K.about, x + pad, ty + 17, w - 2 * pad, 25, 500, WHITE_A(215));
  ty += 34;
  if (notes) {
    text_draw_wrapped(K.note, at_x(x + pad, 0), ty + 18, w - 2 * pad, 3, 23, 500, WHITE_A(178), 0, ALIGN_START, 32);
    ty += 18 + notes * 32;
  }
  ty += 30;
  for (int i = 0; i < K.n; i++) {
    float by = ty + i * 72;
    button(K.todo[i] == DO_WATCH ? "play" : NULL, card_label(K.todo[i]), x + pad, by, w - 2 * pad, 62, K.at == i, 0);
    hit_add(x + pad, by, w - 2 * pad, 62, card_focus, card_act, K.todo[i], 0);
  }
}
static Screen card = { .key = card_key, .draw = card_draw_all, .instantClose = 1 };

static void open_row(void) {
  if (S.zone != Z_LIST || S.row >= S.n)
    return;
  const LiveRow *r = &S.rows[S.row];
  time_t now = time(NULL);
  const char *id = row_id(S.row), *name = row_name(S.row);
  int keeps = S.sport == SHOW_REMINDERS;
  if (!keeps && (!*r->show.title || r->show.start <= now)) {
    tune(id, name);
    return;
  }
  memset(&K, 0, sizeof K);
  snprintf(K.id, sizeof K.id, "%s", id);
  snprintf(K.name, sizeof K.name, "%.*s", cut(name, sizeof K.name - 1), name);
  snprintf(K.what.channel, sizeof K.what.channel, "%s", id);
  snprintf(K.what.name, sizeof K.what.name, "%s", K.name);
  snprintf(K.what.title, sizeof K.what.title, "%s", r->show.title);
  K.what.start = r->show.start;
  K.what.end = r->show.end;
  char when[120];
  when_text(r->show.start, now, when, sizeof when);
  snprintf(K.about, sizeof K.about, "%s%s%s", when, *name ? " · " : "", name);
  int on = keeps || reminder_on(id, r->show.start, r->show.title);
  if (!on)
    K.note = T("Noir has to be open when it starts to remind you.");
  card_add(on ? DO_FORGET : DO_REMIND);
  if (*id)
    card_add(DO_WATCH);
  card_add(DO_CLOSE);
  card_open();
}
static void open_session(void) {
  time_t now = time(NULL);
  const F1Race *race = f1cal_next(now);
  if (side_retry(now)) {
    f1cal_retry();
    return;
  }
  if (!side_can(S.session, now))
    return;
  const F1Session *s = &race->session[S.session];
  int row = session_row(s), live = s->start <= now;
  memset(&K, 0, sizeof K);
  snprintf(K.what.title, sizeof K.what.title, "%s · %s", race->name, T(f1cal_label(s->kind)));
  K.what.start = s->start;
  K.what.end = s->end;
  if (s->dayOnly) {
    day_text(s->start, now, 1, K.about, sizeof K.about);
    K.note = T("Its start time is not out yet.");
  } else {
    char when[120];
    when_text(s->start, now, when, sizeof when);
    snprintf(K.about, sizeof K.about, "%s%s%s", when, row >= 0 ? " · " : "", row >= 0 ? row_name(row) : "");
    int on = reminder_on("", s->start, K.what.title);
    if (!live)
      card_add(on ? DO_FORGET : DO_REMIND);
    if (row >= 0) {
      const char *id = row_id(row);
      snprintf(K.id, sizeof K.id, "%s", id);
      snprintf(K.name, sizeof K.name, "%.*s", cut(row_name(row), sizeof K.name - 1), row_name(row));
      K.start = S.rows[row].show.start;
      card_add(live ? DO_WATCH : DO_SHOW);
    } else
      K.note = T("None of your channels lists this session yet.");
    if (row >= 0 && !live && !on)
      K.note = T("Noir has to be open when it starts to remind you.");
  }
  card_add(DO_CLOSE);
  card_open();
}

/* ---- keys ---- */
static void chip_step(int dir) {
  for (int i = 0; i < S.chips; i++)
    if (S.chip[i] == S.sport) {
      if (i + dir >= 0 && i + dir < S.chips)
        select_sport(S.chip[i + dir]);
      return;
    }
}
static void try_again(void) {
  livefind_retry();
}
static int into_page(time_t now) {
  if (S.n || failed_list()) {
    S.zone = Z_LIST;
    return 1;
  }
  return side_enter(now);
}
static int key(int k) {
  time_t now = time(NULL);
  if (k == K_BACK || k == K_EXIT)
    return 0;
  if (S.fromBar) {
    S.fromBar = 0;
    if (k == K_DOWN) {
      S.zone = Z_FIND;
      return 1;
    }
  }
  if (k == K_YELLOW) {
    if (S.info.failed)
      try_again();
    return 1;
  }
  if (S.zone == Z_FIND) {
    if (k == K_UP) {
      S.fromBar = 1;
      topnav_focus();
    } else if (k == K_DOWN)
      S.zone = Z_CHIPS;
    else if (k == K_OK)
      live_find_open();
  } else if (S.zone == Z_CHIPS) {
    if (k == K_UP)
      S.zone = Z_FIND;
    else if (k == K_LEFT || k == K_RIGHT)
      chip_step(k == K_RIGHT ? 1 : -1);
    else if (k == K_DOWN || k == K_OK)
      into_page(now);
  } else if (S.zone == Z_LIST) {
    if (!S.n && k == K_OK)
      try_again();
    else if (k == K_UP) {
      if (S.row > 0)
        select_row(S.row - 1);
      else
        S.zone = Z_CHIPS;
    } else if (k == K_DOWN) {
      if (S.row + 1 < S.n)
        select_row(S.row + 1);
    } else if (k == K_CH_UP || k == K_CH_DOWN) {
      int to = S.row + (k == K_CH_UP ? -ROWS : ROWS);
      select_row(to < S.n ? to : S.n - 1);
    } else if (k == K_RIGHT)
      side_enter(now);
    else if (k == K_OK)
      open_row();
  } else {
    int i = S.session;
    if (k == K_LEFT) {
      if (S.n || failed_list())
        S.zone = Z_LIST;
    } else if (k == K_UP || k == K_DOWN) {
      i += k == K_DOWN ? 1 : -1;
      if (side_can(i, now))
        S.session = i;
      else if (k == K_UP)
        S.zone = Z_CHIPS;
    } else if (k == K_OK)
      open_session();
  }
  return 1;
}
static void enter(const void *params) {
  bg_clear();
  if (!S.on || params || S.scope != store_scope_serial()) {
    memset(&S, 0, sizeof S);
    S.on = 1;
    S.scope = store_scope_serial();
    S.sport = SPORT_F1;
    S.zone = Z_CHIPS;
  }
  rebuild(time(NULL), 1);
}
void sports_open(void) {
  int fresh = 1;
  app_go(SCR_SPORT, &fresh, 0);
}
static void tick(float dt) {
  time_t now = time(NULL);
  if (S.scope != store_scope_serial()) { /* another profile: nothing of the last one stays */
    int fresh = 1;
    card_close();
    enter(&fresh);
  }
  livefind_want();
  if (show_f1())
    f1cal_want(now);
  if (S.version != livefind_version() || S.minute != now / 60 || S.store != store_serial() || S.cal != f1cal_version())
    rebuild(now, 1);
  /* The highlight never rests on something that has gone. */
  if (S.zone == Z_LIST && !S.n && !failed_list())
    S.zone = Z_CHIPS;
  if (S.zone == Z_SIDE && !side_can(S.session, now) && !side_enter(now))
    S.zone = Z_CHIPS;
  S.scroll += (S.scrollTo - S.scroll) * fminf(1, dt * 14);
}
static const Item *focused(void) {
  static Item it;
  if (S.zone != Z_LIST || S.row >= S.n || !*row_id(S.row))
    return NULL;
  if (!livefind_item(S.rows[S.row].channel, &it)) { /* a reminder for a channel that is not in the lists now */
    memset(&it, 0, sizeof it);
    snprintf(it.id, sizeof it.id, "%s", row_id(S.row));
    snprintf(it.type, sizeof it.type, "tv");
    snprintf(it.name, sizeof it.name, "%s", row_name(S.row));
  }
  return &it;
}
static void open_focused(const Item *it) {
  (void)it;
  open_row();
}
static float list_w(void) {
  return show_f1() ? WIDTH - SIDE_W - SIDE_GAP : WIDTH;
}
static int origin(float *x, float *y) {
  if (S.zone != Z_LIST || !S.n)
    return 0;
  *x = at_x(EDGE + list_w() / 2, 0);
  *y = LIST_Y + (S.row - S.top + 0.5f) * ROW_H;
  return 1;
}
int sports_channel_step(const char *id, int step, Item *out) {
  int from = -1;
  if (S.sport == SHOW_REMINDERS)
    return 0;
  for (int i = 0; i < S.n && from < 0; i++)
    if ((i == S.row || strcmp(row_id(S.row), id)) && !strcmp(row_id(i), id))
      from = i;
  for (int i = from + step; from >= 0 && i >= 0 && i < S.n; i += step) {
    if (*S.rows[i].show.title && !S.rows[i].live)
      continue; /* only what is on */
    if (!strcmp(row_id(i), id) || !livefind_item(S.rows[i].channel, out))
      continue;
    select_row(i);
    return 1;
  }
  return 0;
}

/* ---- the pointer ---- */
static void find_focus(int a, int b) {
  (void)a;
  (void)b;
  S.zone = Z_FIND;
}
static void chip_act(int sport, int unused) {
  (void)unused;
  S.zone = Z_CHIPS;
  if (sport != S.sport)
    select_sport(sport);
}
static int find_row(int channel, int minute) {
  for (int i = 0; i < S.n; i++)
    if (S.rows[i].channel == channel && (int)(S.rows[i].show.start / 60) == minute)
      return i;
  return -1;
}
static void row_focus(int channel, int minute) {
  int i = find_row(channel, minute);
  if (i >= 0)
    select_row(i);
}
static void retry_focus(int a, int b) {
  (void)a;
  (void)b;
  if (failed_list())
    S.zone = Z_LIST;
}
static void retry_act(int a, int b) {
  (void)a;
  (void)b;
  try_again();
}
static void side_focus(int i, int unused) {
  (void)unused;
  if (side_can(i, time(NULL)) || side_retry(time(NULL))) {
    S.session = i;
    S.zone = Z_SIDE;
  }
}

/* ---- drawing ---- */
static void draw_status(void) {
  char msg[300];
  int again = 0;
  if (livefind_loading())
    snprintf(msg, sizeof msg, "%s", T("Looking through your channels…"));
  else if (S.info.failed && S.n) {
    snprintf(msg, sizeof msg, "%s", T("Some addons did not answer, so something may be missing."));
    again = 1;
  } else if (S.n >= ROWS_MAX) {
    char n[8];
    snprintf(n, sizeof n, "%d", S.n);
    snprintf(msg, sizeof msg, "%s", T1("Showing the first {n}. Find the others by name.", "n", n));
  } else if (S.info.silent == 1)
    snprintf(msg, sizeof msg, "%s", T1("{name} sends no programme times, so only its channels show.", "name", S.info.silentName));
  else if (S.info.silent)
    snprintf(msg, sizeof msg, "%s", T("Some addons send no programme times, so only their channels show."));
  else if (S.info.partial)
    snprintf(msg, sizeof msg, "%s", T("Your addons list more than Noir can check, so something may be missing."));
  else
    snprintf(msg, sizeof msg, "%s", T("On now and in the next 24 hours"));
  float y = TITLE_Y + 75, w = again ? 900 : WIDTH - 40;
  label(msg, EDGE + 2, y, w, 23, 500, WHITE_A(196));
  if (again) {
    float x = EDGE + 2 + fminf(w, text_width(msg, 23, 500, 0)) + 34, tw = text_width(T("Try again"), 23, 650, 0) + 34;
    gfx_circle(at_x(x + 10, 0), y, 10.5f, RGBA(245, 197, 24, 70));
    gfx_circle(at_x(x + 10, 0), y, 6.5f, NOIR_GOLD);
    label(T("Try again"), x + 32, y, 300, 23, 650, WHITE_A(240));
    hit_act(at_x(x - 8, tw + 16), y - 24, tw + 16, 48, retry_act, 0, 0);
  }
}
static void draw_chips(void) {
  float x = EDGE, total = 0, sx = 0, sw = 0, w[CHIPS];
  for (int i = 0; i < S.chips; i++) {
    w[i] = text_width(chip_name(S.chip[i]), 25, 600, 0) + 52;
    if (S.chip[i] == S.sport) {
      sx = total;
      sw = w[i];
    }
    total += w[i] + 12;
  }
  total -= 12;
  float over = total - WIDTH, want = 0;
  if (over > 0) {
    want = sx + sw / 2 - WIDTH / 2;
    want = want < 0 ? 0 : want > over ? over : want;
  }
  S.scrollTo = want;
  gfx_clip_push(EDGE - 24, CHIP_Y - 20, WIDTH + 48, CHIP_H + 40);
  for (int i = 0; i < S.chips; i++) {
    float cx = x - S.scroll;
    int here = S.chip[i] == S.sport, focus = here && S.zone == Z_CHIPS && !topNav.active;
    if (cx + w[i] > EDGE - 24 && cx < EDGE + WIDTH + 24) {
      noir_pill(at_x(cx, w[i]), CHIP_Y, w[i], CHIP_H, CHIP_H / 2, focus, here);
      centred(chip_name(S.chip[i]), cx + w[i] / 2, CHIP_Y + CHIP_H / 2, 0, 25, here ? 650 : 600,
              focus ? NOIR_INK : WHITE_A(here ? 255 : 214));
      hit_act(at_x(cx, w[i]), CHIP_Y, w[i], CHIP_H, chip_act, S.chip[i], 0);
    }
    x += w[i] + 12;
  }
  gfx_clip_pop();
}
static void draw_logo(int channel, float x, float y, int focus) {
  const char *url = livefind_picture(channel);
  float aspect = 0, left = at_x(x, 112);
  GLuint tex = *url ? img_get(url, 100, 62, &aspect) : 0;
  gfx_rrect(left, y, 112, 67, 12, focus ? RGBA(12, 16, 26, 215) : RGBA(8, 11, 18, 92));
  if (tex && aspect > 0) {
    float w = fminf(98, 58 * aspect), h = w / aspect;
    gfx_image(tex, left + 56 - w / 2, y + 33.5f - h / 2, w, h, 5, WHITE_A(255), 0, 0, 1, 1);
  } else
    icon_draw("play", left + 43, y + 20.5f, 26, WHITE_A(120));
}
static void draw_row(int i, time_t now) {
  const LiveRow *r = &S.rows[i];
  const TvShow *p = &r->show;
  float w = list_w(), y = LIST_Y + (i - S.top) * ROW_H, x = EDGE;
  int focus = i == S.row && S.zone == Z_LIST && !topNav.active, live = *p->title && p->start <= now;
  uint32_t ink = focus ? NOIR_INK : WHITE_A(250), dim = focus ? NOIR_INK_SUB : WHITE_A(184);
  char buf[400], more[100];
  noir_pill(at_x(x, w), y, w, ROW_BOX, 18, focus, 0);
  if (*p->title) {
    clock_text(p->start, buf, sizeof buf);
    label(buf, x + 26, y + 28, 150, 27, 650, ink);
    if (live)
      snprintf(buf, sizeof buf, "%s", T("On now"));
    else
      day_text(p->start, now, 0, buf, sizeof buf);
    label(buf, x + 26, y + 59, 150, 22, live ? 700 : 500, !live ? dim : focus ? RGB(0, 104, 58) : NOIR_LIVE);
  } else
    label(T("Live"), x + 26, y + 43, 150, 25, 650, dim);
  draw_logo(r->channel, x + 186, y + 10, focus);
  float tx = x + 322, tw = w - 322 - 28;
  int several = S.info.addons > 1 && r->channel >= 0;
  const char *name = row_name(i), *source = several ? livefind_source(r->channel) : "";
  int set = *p->title && !live && (S.sport == SHOW_REMINDERS || reminder_on(row_id(i), p->start, p->title));
  const char *mark = set ? T("Reminder set") : !focus ? "" : live || !*p->title ? T("Watch") : T("Remind me");
  float mw = *mark ? text_width(mark, 22, 650, 0) + (set ? 34 : 0) : 0;
  if (*p->title) {
    label(p->title, tx, y + 28, tw, 27, focus ? 680 : 600, ink);
    snprintf(buf, sizeof buf, "%s%s%s", *name ? name : T("Formula 1"), *source ? " · " : "", source);
    if (live) {
      left_text(p->end, now, more, sizeof more);
      size_t n = strlen(buf);
      snprintf(buf + n, sizeof buf - n, " · %s", more);
    }
  } else {
    label(name, tx, y + 28, tw, 27, focus ? 680 : 600, ink);
    snprintf(buf, sizeof buf, "%s%s%s", T("No programme times"), *source ? " · " : "", source);
  }
  label(buf, tx, y + 58, tw - mw - (mw > 0 ? 24 : 0), 22, 500, dim);
  if (mw > 0) {
    label_end(mark, x + w - 28, y + 58, 0, 22, 650, focus ? NOIR_INK : NOIR_GOLD);
    if (set)
      icon_draw("check", at_x(x + w - 28 - mw, 24), y + 46, 24, focus ? NOIR_INK : NOIR_GOLD);
  }
  if (live && p->end > p->start) {
    float part = (float)(now - p->start) / (float)(p->end - p->start) * tw;
    gfx_rrect(at_x(tx, tw), y + ROW_BOX - 11, tw, 4, 2, focus ? col_alpha(NOIR_INK, 0.18f) : WHITE_A(36));
    if (part > 2)
      gfx_rrect(at_x(tx, part), y + ROW_BOX - 11, part, 4, 2, focus ? NOIR_INK_SUB : NOIR_LIVE);
  }
  if (focus && app_hold_progress() > 0)
    hold_trace_draw(at_x(x, w), y, w, ROW_BOX, 18, ease_apply(EASE_IN_OUT, app_hold_progress()));
  hit_add(at_x(x, w), y, w, ROW_BOX, row_focus, NULL, r->channel, (int)(p->start / 60));
}
static void draw_empty(void) {
  float w = list_w(), cx = EDGE + w / 2, y = LIST_Y + 150;
  char msg[300];
  if (livefind_loading()) {
    for (int i = 0; i < 4; i++)
      ph_surface(at_x(EDGE, w), LIST_Y + i * ROW_H, w, ROW_BOX, 18);
    return;
  }
  int failed = failed_list();
  if (failed)
    snprintf(msg, sizeof msg, "%s", T("Your Live TV addons did not answer."));
  else if (S.sport == SHOW_ALL || !S.info.channels)
    snprintf(msg, sizeof msg, "%s", T("No live channels"));
  else
    snprintf(msg, sizeof msg, "%s", T1("No {sport} on your channels in the next 24 hours.", "sport", chip_name(S.sport)));
  int lines = text_draw_wrapped(msg, at_x(cx, 0), y, w - 120, 3, 31, 650, WHITE_A(240), 0, ALIGN_CENTER, 42);
  y += lines * 42 + 14;
  if (failed) {
    float bw = button_w(NULL, T("Try again"), 420);
    button(NULL, T("Try again"), cx - bw / 2, y + 10, bw, 60, S.zone == Z_LIST && !topNav.active, 0);
    hit_add(at_x(cx - bw / 2, bw), y + 10, bw, 60, retry_focus, NULL, 0, 0);
  } else
    text_draw_wrapped(S.info.channels ? T("Choose another sport above, or find a channel by name.")
                                      : T("Try again later, or add another Live TV addon."),
                      at_x(cx, 0), y, w - 120, 3, 24, 500, WHITE_A(184), 0, ALIGN_CENTER, 34);
}
static void draw_side(time_t now) {
  float x = EDGE + list_w() + SIDE_GAP, y = LIST_Y, w = SIDE_W, pad = 28;
  int state = f1cal_state(now);
  const F1Race *race = f1cal_next(now);
  const F1Session *next = f1cal_session(race, now);
  float h = race ? 176 + race->n * 74 + 52 : 300;
  gfx_rrect_v(at_x(x, w), y, w, h, 24, WHITE_A(20), WHITE_A(9));
  gfx_ring(at_x(x, w), y, w, h, 24, 1.2f, WHITE_A(32));
  if (!race) {
    char year[8];
    snprintf(year, sizeof year, "%d", f1cal_season(now));
    label(T("Race weekends"), x + pad, y + 40, w - 2 * pad, 27, 700, WHITE_A(245));
    const char *msg = state == F1CAL_LOADING  ? T("Loading…")
                      : state == F1CAL_FAILED ? T("Couldn't load the race calendar.")
                                              : T1("The season is over and the {year} calendar is not out yet. It will show here.", "year", year);
    text_draw_wrapped(msg, at_x(x + pad, 0), y + 68, w - 2 * pad, 4, 24, 500, WHITE_A(196), 0, ALIGN_START, 34);
    if (state == F1CAL_FAILED) {
      float bw = button_w(NULL, T("Try again"), w - 2 * pad);
      button(NULL, T("Try again"), x + pad, y + 160, bw, 58, S.zone == Z_SIDE && !topNav.active, 0);
      hit_add(at_x(x + pad, bw), y + 160, bw, 58, side_focus, NULL, 0, 0);
    }
  } else {
    int live = next && next->start <= now && !next->dayOnly;
    label(live ? T("Race weekend, on now") : T("Next race weekend"), x + pad, y + 36, w - 2 * pad, 22, 700, live ? NOIR_LIVE : ACC3);
    label(race->name, x + pad, y + 78, w - 2 * pad, 34, TEXT_DISPLAY, WHITE_A(255));
    label(*race->place ? race->place : race->circuit, x + pad, y + 118, w - 2 * pad, 22, 500, WHITE_A(184));
    for (int i = 0; i < race->n; i++) {
      const F1Session *s = &race->session[i];
      float ry = y + 150 + i * 74, rw = w - 24, rx = x + 12;
      int over = s->end <= now, on = s->start <= now && !over && !s->dayOnly, coming = s == next;
      int focus = S.zone == Z_SIDE && S.session == i && !over && !topNav.active;
      char day[64], clock[24], name[200], sub[400];
      if (focus || coming)
        noir_pill(at_x(rx, rw), ry, rw, 68, 16, focus, coming);
      uint32_t ink = focus ? NOIR_INK : WHITE_A(over ? 118 : 246), dim = focus ? NOIR_INK_SUB : WHITE_A(over ? 100 : 184);
      day_text(s->start, now, s->dayOnly, day, sizeof day);
      clock_text(s->start, clock, sizeof clock);
      snprintf(name, sizeof name, "%s", T(f1cal_label(s->kind)));
      char title[300];
      snprintf(title, sizeof title, "%s · %s", race->name, name);
      int row = over ? -1 : session_row(s);
      int set = !over && !s->dayOnly && reminder_on("", s->start, title);
      if (over)
        snprintf(sub, sizeof sub, "%s · %s", day, T("Finished"));
      else if (on)
        snprintf(sub, sizeof sub, "%s%s%s", T("On now"), row >= 0 ? " · " : "", row >= 0 ? row_name(row) : "");
      else
        snprintf(sub, sizeof sub, "%s%s%s", day, row >= 0 ? " · " : "", row >= 0 ? row_name(row) : "");
      float cw = over || s->dayOnly ? 0 : text_width(clock, 27, 650, 0);
      label(name, rx + 18, ry + 23, rw - 60 - cw - (set ? 34 : 0), 26, focus || coming ? 700 : 600, ink);
      label(sub, rx + 18, ry + 49, rw - 36, 22, on ? 650 : 500, on && !focus ? NOIR_LIVE : dim);
      if (cw > 0)
        label_end(clock, rx + rw - 18, ry + 24, 0, 27, 650, ink);
      if (set)
        icon_draw("check", at_x(rx + rw - 18 - cw - 34, 24), ry + 12, 24, focus ? NOIR_INK : NOIR_GOLD);
      if (!over)
        hit_add(at_x(rx, rw), ry, rw, 68, side_focus, NULL, i, 0);
    }
  }
  if (race || state == F1CAL_BREAK)
    label(T1("Schedule: {name}", "name", "Jolpica F1"), x + pad, y + h - 30, w - 2 * pad, 22, 500, WHITE_A(150));
}
static void draw(void) {
  time_t now = time(NULL);
  if (S.scope != store_scope_serial())
    return; /* never the last profile's list, not even for a frame */
  label(T("Sport"), EDGE, TITLE_Y + 30, 700, 46, TEXT_DISPLAY, WHITE_A(255));
  const char *find = T("Find a channel or programme");
  float bw = button_w("chip_search", find, 760), bx = EDGE + WIDTH - bw;
  button("chip_search", find, bx, TITLE_Y, bw, 58, S.zone == Z_FIND && !topNav.active, 0);
  hit_add(at_x(bx, bw), TITLE_Y, bw, 58, find_focus, NULL, 0, 0);
  draw_status();
  draw_chips();
  if (!S.n)
    draw_empty();
  for (int i = S.top; i < S.n && i < S.top + ROWS; i++)
    draw_row(i, now);
  if (S.n > ROWS) {
    float all = ROWS * ROW_H - (ROW_H - ROW_BOX), h = fmaxf(40, all * ROWS / S.n), x = EDGE - 22;
    gfx_rrect(at_x(x, 5), LIST_Y, 5, all, 2.5f, WHITE_A(26));
    gfx_rrect(at_x(x, 5), LIST_Y + (all - h) * S.top / (S.n - ROWS), 5, h, 2.5f, WHITE_A(150));
  }
  if (show_f1())
    draw_side(now);
}
Screen sportScreen = { .enter = enter, .key = key, .tick = tick, .draw = draw, .focused = focused, .open = open_focused,
                       .origin = origin };

/* ---- a reminder comes due ---- */
#define NOTICE_WAIT 1.5f /* seconds without a key first, so it is not answered by accident */
#define NOTICE_S 40
static struct {
  Reminder r;
  int have, at;
  double since, shown;
} N;
static Screen notice;
static void notice_close(void) {
  N.have = 0;
  if (app_overlay == &notice)
    app_overlay = NULL;
}
static void notice_text(char *out, size_t cap) {
  char clock[24];
  clock_text(N.r.start, clock, sizeof clock);
  if (N.r.start > time(NULL))
    snprintf(out, cap, "%s", T1("Starts at {t}", "t", clock));
  else
    snprintf(out, cap, "%s", T("On now"));
}
static void notice_toast(void) {
  char what[64], msg[256];
  notice_text(what, sizeof what);
  snprintf(msg, sizeof msg, "%.60s: %.*s%s%.*s", what, cut(N.r.title, 120), N.r.title, *N.r.name ? " · " : "",
           cut(N.r.name, 60), N.r.name);
  partyapp_toast(msg, 7000); /* this one is never written to the log */
  N.have = 0;
}
static void notice_do(int at) {
  Reminder r = N.r;
  notice_close();
  if (at)
    return;
  if (*r.channel)
    tune(r.channel, r.name);
  else if (SCR != SCR_SPORT)
    sports_open();
  else
    select_sport(SPORT_F1);
}
static int notice_key(int k) {
  if (app_now() - N.shown < 0.7)
    return 1;
  if (k == K_LEFT || k == K_RIGHT)
    N.at = k == K_RIGHT;
  else if (k == K_OK)
    notice_do(N.at);
  else if (k == K_BACK || app_now() - N.shown > 2.5) /* an arrow pressed while browsing does not take it away unread */
    notice_close();
  return 1;
}
static void notice_focus(int at, int unused) {
  (void)unused;
  N.at = at;
}
static void notice_act(int at, int unused) {
  (void)unused;
  notice_do(at);
}
static void notice_draw(void) {
  const char *yes = *N.r.channel ? T("Watch") : T("See channels"), *no = T("Not now");
  float in = (float)fmin(1, (app_now() - N.shown) / 0.3), yw = button_w("play", yes, 380), nw = button_w(NULL, no, 380);
  float w = 1240, h = 156, x = (SB_W - w) / 2, y = SB_H - 56 - h + 30 * (1 - in), tw = w - 40 - 30 - yw - 14 - nw - 34;
  char what[64];
  notice_text(what, sizeof what);
  gfx_opacity_push(in);
  noir_card_frame(NULL, x, y, w, h, 32);
  hit_shield(x, y, w, h);
  label(what, x + 40, y + 38, tw, 23, 700, N.r.start > time(NULL) ? NOIR_GOLD : NOIR_LIVE);
  label(N.r.title, x + 40, y + 77, tw, 30, 700, WHITE_A(255));
  label(*N.r.name ? N.r.name : T("Formula 1"), x + 40, y + 116, tw, 23, 500, WHITE_A(190));
  float bx = x + w - 34 - nw;
  button(NULL, no, bx, y + 48, nw, 60, N.at == 1, 0);
  hit_add(at_x(bx, nw), y + 48, nw, 60, notice_focus, notice_act, 1, 0);
  bx -= 14 + yw;
  button("play", yes, bx, y + 48, yw, 60, N.at == 0, 0);
  hit_add(at_x(bx, yw), y + 48, yw, 60, notice_focus, notice_act, 0, 0);
  gfx_opacity_pop();
}
static Screen notice = { .key = notice_key, .draw = notice_draw, .instantClose = 1 };

void sports_tick(void) {
  livefind_rest();
  if (app_overlay == &notice && (player_open() || app_now() - N.shown > NOTICE_S))
    notice_close();
  if (!app_splash_done || SCR == SCR_LOGIN || profiles_is_open())
    return; /* nobody has said who is watching */
  static unsigned scope;
  if (scope != store_scope_serial()) {
    scope = store_scope_serial();
    notice_close();
  }
  if (!N.have) {
    if (!reminder_due(time(NULL), &N.r))
      return;
    N.have = 1;
    N.at = 0;
    N.since = app_now();
  }
  if (app_overlay == &notice)
    return;
  /* Over a film, a sheet or a text line it is only told, and the keys stay where they are. */
  if (player_open() || app_overlay || form_touch() || (screens[SCR] && screens[SCR]->text)) {
    notice_toast();
    return;
  }
  if (app_idle() < NOTICE_WAIT && app_now() - N.since < 12)
    return;
  if (saver_on())
    saver_stop();
  N.shown = app_now();
  app_overlay = &notice;
}
