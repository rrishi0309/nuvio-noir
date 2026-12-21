/* The Sport screen's keys, focus and reminders against made-up channels: no window, no network, and a clock of its own. */
#include <time.h>
static time_t now;
static time_t the_time(void) { return now; }
#define time(p) the_time()
#include "../../src/screens/sports.c"
#undef time
#include <assert.h>

/* ---- the app around it ---- */
Scr SCR = SCR_SPORT;
Screen *screens[SCR_N], *app_overlay;
TopNav topNav;
int app_splash_done = 1;
uint32_t ACC, ACC2, ACC3;
static double clockNow = 100;
static float idle = 5;
static int rtl, playing, choosing, best, saver;
static int bar, searches, opened, toasts, tunes;
static char toasted[300], tuned[80];
static unsigned scope = 1, changes = 1;
double app_now(void) { return clockNow; }
float app_idle(void) { return idle; }
float app_hold_progress(void) { return 0; }
int app_rtl(void) { return rtl; }
int best_on(void) { return best; }
void bg_clear(void) {}
int form_touch(void) { return 0; }
int player_open(void) { return playing; }
int profiles_is_open(void) { return choosing; }
int saver_on(void) { return saver; }
void saver_stop(void) { saver = 0; }
void topnav_focus(void) { bar++; }
void app_go(Scr s, const void *params, int noStack) {
  assert(!noStack);
  searches += s == SCR_SEARCH;
  if (s == SCR_SPORT) {
    SCR = s;
    opened++;
    sportScreen.enter(params);
  }
}
void player_choose_best(const char *type, const char *id, const char *vid) {
  assert(best && !strcmp(type, "tv") && !strcmp(id, vid));
  snprintf(tuned, sizeof tuned, "%s", id);
  tunes++;
}
void streams_show(const char *type, const char *id, const char *vid, const char *title, const char *ep) {
  assert(!best && !strcmp(type, "tv") && !strcmp(id, vid) && *title && !*ep);
  snprintf(tuned, sizeof tuned, "%s", id);
  tunes++;
}
void partyapp_toast(const char *msg, int ms) {
  snprintf(toasted, sizeof toasted, "%s", msg);
  toasts++;
}
const char *i18n_lang(void) { return "de"; }
const char *T(const char *en) { return en; }
const char *T2(const char *en, const char *k1, const char *v1, const char *k2, const char *v2) {
  static char out[4][400];
  static int turn;
  char *o = out[turn++ & 3];
  size_t n = 0;
  for (const char *p = en; *p && n < 390;) {
    const char *v = NULL, *close = *p == '{' ? strchr(p, '}') : NULL;
    if (close)
      v = !strncmp(p + 1, k1, strlen(k1)) ? v1 : k2 && !strncmp(p + 1, k2, strlen(k2)) ? v2 : NULL;
    if (v) {
      n += (size_t)snprintf(o + n, 400 - n, "%s", v);
      p = close + 1;
    } else
      o[n++] = *p++;
  }
  o[n] = 0;
  return o;
}
const char *T1(const char *en, const char *k1, const char *v1) { return T2(en, k1, v1, NULL, NULL); }

void sb_fmt_runtime(int minutes, char *out, size_t cap) { snprintf(out, cap, "%d min", minutes); }

/* ---- what is stored, a set for each profile ---- */
static cJSON *kept[2];
static cJSON *root(void) {
  cJSON **p = &kept[scope & 1];
  return *p ? *p : (*p = cJSON_CreateObject());
}
unsigned store_scope_serial(void) { return scope; }
unsigned store_serial(void) { return changes; }
cJSON *store_node(const char *k) { return cJSON_GetObjectItemCaseSensitive(root(), k); }
int store_set_node(const char *k, cJSON *n) {
  changes++;
  if (store_node(k) == n)
    return 1;
  cJSON_DeleteItemFromObjectCaseSensitive(root(), k);
  return cJSON_AddItemToObject(root(), k, n);
}
cJSON *store_branch(const char *k, int array) {
  if (!store_node(k))
    store_set_node(k, cJSON_CreateArray());
  return store_node(k);
}
void store_remove(const char *k) {
  cJSON_DeleteItemFromObjectCaseSensitive(root(), k);
  changes++;
}
static void profile(void) {
  scope++;
  changes++;
}

/* ---- the channels: a sport, a channel and its programme ---- */
typedef struct { int sport, channel, from, to; const char *title; } Line; /* minutes from `base` */
static Line lines[400];
static int nlines, loading, failed, retries, channels = 9;
static unsigned version = 1;
static time_t base;
static LiveInfo info;
unsigned livefind_version(void) { return version; }
void livefind_want(void) {}
void livefind_rest(void) {}
int livefind_loading(void) { return loading; }
void livefind_retry(void) { retries++; }
void livefind_info(LiveInfo *out) {
  *out = info;
  out->channels = nlines;
  out->failed = failed;
}
static const char *const IDS[] = { "a", "b", "c", "d", "e", "f", "g", "h", "i" };
const char *livefind_id(int i) { return i < 0 || i >= channels ? "" : IDS[i % 9]; }
const char *livefind_name(int i) { return livefind_id(i); }
const char *livefind_picture(int i) { return ""; }
const char *livefind_source(int i) { return "Addon"; }
int livefind_find(const char *id) {
  for (int i = 0; i < channels; i++)
    if (!strcmp(livefind_id(i), id))
      return i;
  return -1;
}
int livefind_item(int i, Item *out) {
  memset(out, 0, sizeof *out);
  snprintf(out->id, sizeof out->id, "%s", livefind_id(i));
  snprintf(out->name, sizeof out->name, "%s", livefind_id(i));
  snprintf(out->type, sizeof out->type, "tv");
  return *out->id != 0;
}
static int on(const Line *l, time_t t) { return !l->title || base + l->to * 60 > t; }
int livefind_sport(int sport, time_t t, LiveRow *out, int max) {
  int n = 0;
  for (int i = 0; i < nlines && n < max; i++)
    if (lines[i].sport == sport && on(&lines[i], t)) {
      out[n] = (LiveRow){ .channel = lines[i].channel };
      if (lines[i].title) {
        out[n].show.start = base + lines[i].from * 60;
        out[n].show.end = base + lines[i].to * 60;
        snprintf(out[n].show.title, sizeof out[n].show.title, "%s", lines[i].title);
        out[n].live = out[n].show.start <= t;
      }
      n++;
    }
  return n;
}
unsigned livefind_sports(time_t t) {
  unsigned got = 0;
  for (int i = 0; i < nlines; i++)
    got |= on(&lines[i], t) ? 1u << lines[i].sport : 0;
  return got;
}
static void list(const Line *l, int n) {
  memcpy(lines, l, (size_t)n * sizeof *l);
  nlines = n;
  version++;
}
#define LIST(...) list((const Line[]){ __VA_ARGS__ }, sizeof((const Line[]){ __VA_ARGS__ }) / sizeof(Line))

/* ---- the race weekend ---- */
static F1Race race;
static int raceState = F1CAL_BREAK, wants, raceRetries;
void f1cal_want(time_t t) { wants++; }
int f1cal_state(time_t t) { return f1cal_next(t) ? F1CAL_READY : raceState; }
const F1Race *f1cal_next(time_t t) { return race.n && race.session[race.n - 1].end > t ? &race : NULL; }
const F1Session *f1cal_session(const F1Race *r, time_t t) {
  for (int i = 0; r && i < r->n; i++)
    if (r->session[i].end > t)
      return &r->session[i];
  return NULL;
}
int f1cal_season(time_t t) { return 2027; }
void f1cal_retry(void) { raceRetries++; }
unsigned f1cal_version(void) { return 1; }
const char *f1cal_label(int kind) { return kind == F1_RACE ? "Race" : kind == F1_QUALIFYING ? "Qualifying" : "Practice 1"; }

/* ---- drawing: only which words come out, and that they start on the screen ---- */
static char words[6000];
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t c, float tr, float w, int align) {
  assert(px >= 22 && x >= -200 && x <= SB_W + 200 && y > 0 && y < SB_H && w >= 0 && (int)strlen(s) >= 0);
  size_t n = strlen(words);
  snprintf(words + n, sizeof words - n, "[%s]", s);
  return 10;
}
int text_draw_wrapped(const char *s, float x, float y, float w, int most, int px, int weight, uint32_t c, float tr, int align,
                      float lh) {
  text_draw(s, x, y, px, weight, c, tr, w, align);
  return 1;
}
int text_line_height(int px) { return px; }
float text_width(const char *s, int px, int weight, float tr) { return (float)strlen(s) * px * .5f; }
int text_wrap_count(const char *s, float w, int most, int px, int weight, float tr) { return 1; }
void gfx_circle(float cx, float cy, float r, uint32_t c) {}
void gfx_clip_pop(void) {}
void gfx_clip_push(float x, float y, float w, float h) {}
void gfx_image(GLuint t, float x, float y, float w, float h, float r, uint32_t c, float a, float b, float d, float e) {}
float gfx_opacity_now(void) { return 1; }
void gfx_opacity_pop(void) {}
void gfx_opacity_push(float k) {}
void gfx_rect(float x, float y, float w, float h, uint32_t c) {}
void gfx_ring(float x, float y, float w, float h, float r, float t, uint32_t c) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) { assert(w >= 0 && h >= 0); }
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t a, uint32_t b) { assert(w > 0 && h > 0); }
void gfx_shadow(float x, float y, float w, float h, float r, float b, uint32_t c) {}
void gfx_shadow_under(float x, float y, float w, float h, float r, float blur, uint32_t c, float bx, float by, float bw, float bh,
                      float br) {}
void hit_act(float x, float y, float w, float h, HitFn act, int a, int b) { assert(act && x >= -100); }
void hit_add(float x, float y, float w, float h, HitFn focus, HitFn act, int a, int b) { assert(focus); }
void hit_shield(float x, float y, float w, float h) {}
void hold_trace_draw(float x, float y, float w, float h, float r, float p) {}
void icon_draw(const char *name, float x, float y, float size, uint32_t c) {}
GLuint img_get(const char *url, int w, int h, float *aspect) { return 0; }
void lglass_rim(float x, float y, float w, float h, float r, float a, float b, int tl) {}
void sglass_draw(const SGlass *g, float x, float y, float w, float h, float r) {}
void ph_surface(float x, float y, float w, float h, float r) {}

static int shows(const char *s) {
  for (rtl = 0; rtl < 2; rtl++) {
    words[0] = 0;
    sportScreen.draw();
    if (app_overlay)
      app_overlay->draw();
    if (!strstr(words, s)) {
      rtl = 0;
      return 0;
    }
  }
  rtl = 0;
  return 1;
}
static void tickle(void) {
  clockNow += 1. / 60;
  sportScreen.tick(1.f / 60);
  sports_tick();
}
/* As the app does it: an overlay first, and OK on a channel comes through `open`. */
static void press(int k) {
  if (app_overlay)
    app_overlay->key(k);
  else if (k == K_OK && sportScreen.focused())
    sportScreen.open(sportScreen.focused());
  else
    sportScreen.key(k);
  tickle();
}
static const char *at(void) {
  const Item *it = sportScreen.focused();
  return it ? it->id : "";
}
static time_t utc(int y, int m, int d, int h, int min) {
  struct tm tm = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = h, .tm_min = min };
  return timegm(&tm);
}
static void zone(const char *tz) {
  setenv("TZ", tz, 1);
  tzset();
}
static void open_fresh(void) {
  app_overlay = NULL;
  SCR = SCR_HOME;
  sports_open();
  tickle();
}

static void focus_and_rows(void) {
  now = base = utc(2026, 6, 6, 12, 0);
  LIST({ SPORT_F1, 0, -30, 60, "Qualifying" }, { SPORT_F1, 1, 90, 120, "Paddock" }, { SPORT_F1, 0, 60, 180, "Race build-up" },
       { SPORT_TENNIS, 2, -10, 90, "Tennis" }, { SPORT_COUNT, 2, -10, 90, "Tennis" }, { SPORT_COUNT, 3, 0, 0, NULL });
  open_fresh();
  assert(!*at() && S.zone == Z_CHIPS && S.sport == SPORT_F1 && S.chips == 3); /* Formula 1, tennis, all channels */
  assert(shows("Qualifying") && shows("On now and in the next 24 hours") && shows("The season is over and the 2027"));
  press(K_DOWN);
  press(K_DOWN);
  assert(!strcmp(at(), "b"));
  /* late results above: the same programme, at the same height */
  LIST({ SPORT_F1, 4, -60, 60, "Early" }, { SPORT_F1, 0, -30, 60, "Qualifying" }, { SPORT_F1, 1, 90, 120, "Paddock" },
       { SPORT_F1, 0, 60, 180, "Race build-up" });
  tickle();
  assert(!strcmp(at(), "b") && S.row == 2);
  press(K_DOWN);
  assert(!strcmp(at(), "a") && S.rows[S.row].show.start == base + 3600);
  now = base + 121 * 60; /* the others are over */
  tickle();
  assert(S.n == 1 && !strcmp(at(), "a") && S.row == 0);
  press(K_DOWN); /* no further */
  assert(!strcmp(at(), "a"));
  now = base + 181 * 60;
  tickle();
  assert(!S.n && S.zone == Z_CHIPS && shows("No Formula 1 on your channels")); /* never on something that has gone */
  press(K_DOWN);
  assert(S.zone == Z_CHIPS);
  press(K_UP);
  assert(S.zone == Z_FIND);
  press(K_OK);
  assert(searches == 1);
  press(K_UP);
  assert(bar == 1);
  press(K_DOWN); /* back down from the bar */
  assert(S.zone == Z_FIND);
  assert(!sportScreen.key(K_BACK)); /* the app goes back to the Live TV tab */
}
static void many_and_none(void) {
  now = base;
  for (int i = 0; i < 400; i++)
    lines[i] = (Line){ SPORT_FOOTBALL, i % 9, i, i + 60, "Match" };
  nlines = 400;
  version++;
  open_fresh();
  press(K_RIGHT);
  assert(S.sport == SPORT_FOOTBALL && S.n == ROWS_MAX && shows("Showing the first 200."));
  press(K_DOWN);
  for (int i = 0; i < 40; i++)
    press(K_CH_DOWN);
  assert(S.row == ROWS_MAX - 1 && S.top == ROWS_MAX - ROWS && shows("Match"));
  for (int i = 0; i < 40; i++)
    press(K_CH_UP);
  assert(!S.row && !S.top && S.zone == Z_LIST);
  /* channels by number: the pointer's row may have moved or gone since it was drawn */
  row_focus(2, (int)((base + 2 * 60) / 60));
  assert(S.row == 2);
  row_focus(8, 1);
  assert(S.row == 2);
  nlines = 0;
  version++;
  loading = 1;
  open_fresh();
  assert(shows("Looking through your channels") && !strstr(words, "No live channels"));
  loading = 0;
  tickle();
  assert(shows("No live channels") && shows("add another Live TV addon"));
  failed = 1;
  version++;
  tickle();
  assert(shows("did not answer") && !strstr(words, "No live channels"));
  press(K_DOWN);
  press(K_OK);
  assert(retries == 1);
  press(K_YELLOW);
  assert(retries == 2);
  failed = 0;
}
static void sessions(void) {
  now = base;
  race = (F1Race){ .name = "Test Grand Prix", .place = "Town", .n = 4,
                   .session = { { base - 90000, base - 86400, F1_PRACTICE1, 0 }, { base - 600, base + 3900, F1_QUALIFYING, 0 },
                                { base + 86400, base + 95400, F1_RACE, 0 }, { base + 172800, base + 259200, F1_RACE, 1 } } };
  LIST({ SPORT_F1, 5, -20, 70, "F1: Qualifying" }, { SPORT_F1, 6, 1430, 1600, "F1: Race" });
  open_fresh();
  assert(wants && shows("Race weekend, on now") && shows("Finished") && shows("Schedule: Jolpica F1"));
  press(K_DOWN);
  press(K_RIGHT);
  assert(S.zone == Z_SIDE && S.session == 1 && !*at()); /* never on one that is over */
  press(K_OK); /* it is on: watch it */
  assert(app_overlay && K.todo[0] == DO_WATCH && !strcmp(K.id, "f"));
  press(K_OK);
  assert(!app_overlay && tunes == 1 && !strcmp(tuned, "f"));
  press(K_DOWN);
  press(K_OK);
  assert(shows("Test Grand Prix · Race") && K.todo[0] == DO_REMIND && K.todo[1] == DO_SHOW);
  press(K_OK);
  assert(reminder_on("", base + 86400, "Test Grand Prix · Race") && strstr(toasted, "Keep Noir open"));
  press(K_OK);
  assert(K.todo[0] == DO_FORGET);
  press(K_DOWN);
  press(K_OK);
  assert(S.zone == Z_LIST && !strcmp(at(), "g")); /* to its row */
  press(K_RIGHT);
  press(K_DOWN);
  press(K_DOWN);
  press(K_OK);
  assert(shows("Its start time is not out yet.") && K.n == 1 && K.todo[0] == DO_CLOSE);
  press(K_BACK);
  press(K_UP);
  press(K_UP);
  press(K_UP);
  assert(S.zone == Z_CHIPS);
  race.n = 0;
  raceState = F1CAL_FAILED;
  nlines = 0;
  version++;
  tickle();
  press(K_DOWN);
  assert(S.zone == Z_SIDE && shows("Couldn't load the race calendar."));
  press(K_OK);
  assert(raceRetries == 1);
  raceState = F1CAL_BREAK;
  tickle();
  assert(S.zone == Z_CHIPS);
}
static void reminding(void) {
  int before = tunes;
  now = base;
  store_remove("tvReminders");
  LIST({ SPORT_FOOTBALL, 0, -30, 60, "Now" }, { SPORT_FOOTBALL, 1, 30, 120, "Later" });
  open_fresh();
  assert(S.chips == 2);
  press(K_RIGHT);
  press(K_DOWN);
  press(K_OK); /* on now: straight to it */
  assert(tunes == before + 1 && !strcmp(tuned, "a") && !app_overlay);
  press(K_DOWN);
  press(K_OK);
  assert(shows("Remind me") && shows("Noir has to be open"));
  press(K_OK);
  assert(shows("Reminder set") && reminder_on("b", base + 1800, "Later"));
  press(K_UP);
  press(K_UP);
  press(K_RIGHT);
  assert(S.sport == SHOW_REMINDERS && S.n == 1 && shows("Later"));

  /* another profile while its card is open: nothing of the last one stays */
  press(K_DOWN);
  press(K_OK);
  assert(app_overlay == &card);
  profile();
  tickle();
  assert(!app_overlay && S.sport == SPORT_F1 && S.zone == Z_CHIPS && !S.nkept && !shows("Later"));
  now = base + 1500;
  for (int i = 0; i < 200; i++)
    tickle();
  assert(!app_overlay && !strcmp(tuned, "a"));
  profile(); /* and back */
  now = base + 1400;
  tickle();
  assert(S.nkept == 1 && !N.have);
  now = base + 1500;

  /* due: it waits for a pause in the keys, then OK tunes in */
  SCR = SCR_HOME;
  idle = .2f;
  sports_tick();
  assert(!app_overlay && N.have);
  idle = 5;
  saver = 1;
  sports_tick();
  assert(app_overlay == &notice && !saver && shows("Starts at") && shows("Later"));
  assert(!reminder_on("b", base + 1800, "Later")); /* once */
  notice_key(K_OK);
  assert(app_overlay == &notice); /* too soon to be meant */
  clockNow += 1;
  notice_key(K_DOWN);
  assert(app_overlay == &notice); /* still unread */
  before = tunes;
  best = 1;
  notice_key(K_OK);
  assert(!app_overlay && tunes == before + 1 && !strcmp(tuned, "b"));
  best = 0;
  for (int i = 0; i < 500; i++)
    sports_tick();
  assert(!app_overlay);

  /* over a film, a sheet or a text line only a few words, and the keys stay where they are */
  static Screen sheet, typing = { .text = (void (*)(const char *))1 };
  Reminder r = { .channel = "c", .name = "c", .title = "Final", .start = now + 60, .end = now + 999 };
  for (int k = 0; k < 4; k++) {
    now += 1000;
    r.start = now + 60;
    r.end = now + 3000;
    assert(reminder_add(&r, now));
    playing = k == 0;
    app_overlay = k == 1 ? &sheet : NULL;
    SCR = k == 2 ? SCR_SEARCH : SCR_HOME;
    screens[SCR_SEARCH] = &typing;
    choosing = k == 3;
    now += 60;
    int was = toasts;
    for (int i = 0; i < 100; i++)
      sports_tick();
    assert(app_overlay == (k == 1 ? &sheet : NULL) && toasts == was + (k < 3));
    if (k < 3)
      assert(strstr(toasted, "Final") && !reminder_on("c", r.start, "Final"));
  }
  choosing = 0; /* chosen: now it may say so. Nobody answers, and it leaves by itself. */
  app_overlay = NULL;
  sports_tick();
  assert(app_overlay == &notice);
  clockNow += 41;
  sports_tick();
  assert(!app_overlay);
  /* a race session without a channel opens the Sport screen */
  snprintf(r.channel, sizeof r.channel, "%s", "");
  r.name[0] = 0;
  r.start = now + 60;
  assert(reminder_add(&r, now));
  now += 60;
  sports_tick();
  clockNow += 1;
  int was = opened;
  assert(shows("See channels"));
  notice_key(K_OK);
  assert(opened == was + 1 && SCR == SCR_SPORT);
}
static void channel_keys(void) {
  Item it;
  now = base;
  LIST({ SPORT_FOOTBALL, 0, -30, 60, "One" }, { SPORT_FOOTBALL, 1, 30, 120, "Later" }, { SPORT_FOOTBALL, 2, -5, 60, "Two" },
       { SPORT_FOOTBALL, 3, 0, 0, NULL });
  open_fresh();
  press(K_RIGHT);
  press(K_DOWN);
  assert(sports_channel_step("a", 1, &it) && !strcmp(it.id, "c")); /* past what has not started */
  assert(!strcmp(at(), "c") && sports_channel_step("c", 1, &it) && !strcmp(it.id, "d"));
  assert(!sports_channel_step("d", 1, &it) && sports_channel_step("d", -1, &it) && !strcmp(it.id, "c"));
  assert(!sports_channel_step("nowhere", 1, &it));
}
static void days(void) {
  char out[120];
  static const struct { const char *tz; int y, m, d, h, min; const char *want; } CASE[] = {
    { "UTC0", 2026, 6, 6, 23, 59, "Today · 23:59" }, { "UTC0", 2026, 6, 7, 0, 0, "Tomorrow · 00:00" },
    { "UTC0", 2026, 6, 8, 12, 0, "Monday · 12:00" }, { "UTC0", 2026, 6, 13, 12, 0, "Jun 13 · 12:00" },
    { "UTC0", 2026, 6, 5, 12, 0, "Jun 5 · 12:00" },
    { "AST4", 2026, 6, 7, 1, 0, "Today · 21:00" }, /* tomorrow in London is still today there */
    { "IST-5:30", 2026, 6, 6, 18, 45, "Tomorrow · 00:15" }, { "NZST-12", 2026, 6, 6, 12, 5, "Today · 00:05" },
  };
  for (size_t i = 0; i < sizeof CASE / sizeof *CASE; i++) {
    zone(CASE[i].tz);
    now = utc(2026, 6, 6, i == 7 ? 12 : 18, 0);
    when_text(utc(CASE[i].y, CASE[i].m, CASE[i].d, CASE[i].h, CASE[i].min), now, out, sizeof out);
    if (strcmp(out, CASE[i].want))
      fprintf(stderr, "%zu: %s, not %s\n", i, out, CASE[i].want);
    assert(!strcmp(out, CASE[i].want));
  }
  /* the nights the clocks change have 23 or 25 hours */
  zone("CET-1CEST,M3.5.0,M10.5.0/3");
  now = utc(2026, 3, 28, 22, 30); /* 23:30 */
  when_text(utc(2026, 3, 29, 21, 45), now, out, sizeof out);
  assert(!strcmp(out, "Tomorrow · 23:45"));
  now = utc(2026, 10, 24, 22, 5); /* 00:05 on the 25th */
  when_text(utc(2026, 10, 25, 22, 55), now, out, sizeof out);
  assert(!strcmp(out, "Today · 23:55"));
  /* a day without a time is that day everywhere */
  zone("PST8");
  now = utc(2026, 6, 6, 18, 0);
  day_text(utc(2026, 6, 20, 0, 0), now, 1, out, sizeof out);
  assert(!strcmp(out, "Jun 20"));
  zone("UTC0");
}
int main(void) {
  zone("UTC0");
  screens[SCR_SPORT] = &sportScreen;
  focus_and_rows();
  many_and_none();
  sessions();
  reminding();
  channel_keys();
  days();
  cJSON_Delete(kept[0]);
  cJSON_Delete(kept[1]);
  puts("Sport screen: focus, late results, race sessions, reminders, profiles, time zones and midnight passed");
  return 0;
}
