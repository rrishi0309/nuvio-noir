/* Drive the modal with the real hit registry and synthetic metadata. */
#include "screens/calendar.c"
#include "../glass_stubs.h"
#include <assert.h>

Scr SCR = SCR_LIB;
Screen *app_overlay;
uint32_t ACC3;
static cJSON *library, *marks, *cache;
static unsigned scope, revision;
static int profile, rtl, calls, pending, entered, synchronous, signed_in = 1;
static double clock_now;
static DetailParams opened;
static struct {
  void (*cb)(cJSON *, void *);
  void *ud;
  char id[64];
} queue[PENDING];

int app_rtl(void) {
  return rtl;
}
int app_mirror_key(int k) {
  return rtl && k == K_LEFT ? K_RIGHT : rtl && k == K_RIGHT ? K_LEFT : k;
}
double app_now(void) {
  return clock_now;
}
unsigned store_scope_serial(void) {
  return scope;
}
int prof_current(void) {
  return profile;
}
int sb_signed_in(void) {
  return signed_in;
}
unsigned lib_version(void) {
  return revision;
}
cJSON *lib_all(void) {
  return library;
}
cJSON *lib_get(const char *id) {
  return cJSON_GetObjectItemCaseSensitive(library, id);
}
double lib_seen_at(const cJSON *item) {
  return nm_row_ms(cJSON_GetObjectItemCaseSensitive(js_obj(item, "state"), "lastWatched"));
}
int lib_in_history(const char *id) {
  const cJSON *state = js_obj(lib_get(id), "state");
  return js_num(state, "timeOffset", 0) > 0 || js_arr(state, "nvEps");
}
cJSON *store_node(const char *key) {
  assert(!strcmp(key, "cwDismissed"));
  return marks;
}
cJSON *sb_meta_cached(const char *type, const char *id) {
  assert(!strcmp(type, "series"));
  return cJSON_GetObjectItemCaseSensitive(cache, id);
}
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *ud) {
  assert(app_overlay && !strcmp(type, "series") && eligible(lib_get(id)));
  assert(pending < PENDING);
  calls++;
  if (synchronous) {
    cb(NULL, ud);
    return;
  }
  queue[pending].cb = cb;
  queue[pending].ud = ud;
  strcpy(queue[pending++].id, id);
}
static void answer(cJSON *meta) {
  assert(pending > 0);
  pending--;
  queue[pending].cb(meta, queue[pending].ud);
  cJSON_Delete(meta); /* an immediate cache eviction */
}
void app_go(Scr s, const void *p, int noStack) {
  assert(s == SCR_DETAIL && !noStack && !app_overlay);
  opened = *(const DetailParams *)p;
  entered++;
}
void toast(const char *msg, int ms, const char *key) {
  assert(0);
}

/* Layout is exactly 1920 × 1080, so the transforms are identities. */
int form_touch(void) {
  return 0;
}
int gfx_clip_get(float *x, float *y, float *w, float *h) {
  return 0;
}
void gfx_xform_point(float *x, float *y) {}
void gfx_offset_push(float x, float y) {
  assert(!x && !y);
}
void gfx_scale_push(float x, float y, float a, float b) {
  assert(x == 1 && y == 1);
}
void gfx_offset_pop(void) {}
void gfx_scale_pop(void) {}
void gfx_rect(float x, float y, float w, float h, uint32_t c) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) {}
void gfx_circle(float x, float y, float r, uint32_t c) {}
void icon_draw(const char *s, float x, float y, float size, uint32_t c) {}
int app_ptr_over(float x, float y, float w, float h) {
  return 0;
}
uint32_t acc_a(float a) {
  return 0;
}
const char *T(const char *s) {
  return s;
}
const char *T2(const char *s, const char *a, const char *b, const char *c, const char *d) {
  return s;
}
int text_line_height(int px) {
  return px;
}
float text_width(const char *s, int px, int wt, float t) {
  return strlen(s) * px * 0.55f;
}
float text_draw(const char *s, float x, float y, int px, int wt, uint32_t c, float t, float w, int a) {
  assert(x >= 0 && x <= SB_W && y >= 0 && y <= SB_H && w > 0);
  return w;
}
int text_draw_wrapped(const char *s, float x, float y, float w, int n, int px, int wt, uint32_t c, float t, int a,
                      float line) {
  return 1;
}
float key_hint(float x, float y, int k, const char *s, uint32_t c, int a) {
  return 100;
}

static void reset(const char *items) {
  assert(!app_overlay && !C && !pending && !outstanding);
  cJSON_Delete(library);
  cJSON_Delete(marks);
  cJSON_Delete(cache);
  library = cJSON_Parse(items);
  assert(library);
  marks = cJSON_CreateObject();
  cache = cJSON_CreateObject();
  SCR = SCR_LIB;
  rtl = calls = 0;
}
static void show(void) {
  calendar_show();
  assert(app_overlay == &sheet && C && !calls);
  /* Fixed date, independent of the test machine's current day. */
  C->month = C->now = 2024 * 12 + 1;
  C->today = 5;
  clock_now++;
}
static void paint(void) {
  hit_begin();
  app_overlay->draw();
}
static void tap(int x, int y) {
  const Hit *h = hit_at(x, y);
  assert(h && h->act);
  h->act(h->a, h->b);
}
static void test_dates(void) {
  reset("{}");
  show();
  assert(weekday(C->now) == 4 && days_in(C->now) == 29 && days_in(C->now + 12) == 28);
  assert(days_in(2100 * 12 + 1) == 28 && days_in(2000 * 12 + 1) == 29);
  const struct {
    const char *s;
    int month, day;
  } cases[] = {
    { "2024-02-01", 2, 1 },
    { "2024-02-01T00:00:00Z", 1, 31 },
    { "2024-02-29T23:30:00.123-08:00", 3, 1 },
    { "2024-03-01T05:30+0530", 2, 29 },
    { "2024-02-01 07:00", 2, 1 },
    { "2024-06-01T06:00Z", 6, 1 },
    { "2024-02-01T01:00+14", 1, 31 },
    { "2024-02-30", 0, 0 },
    { "2024-02-01T24:01Z", 0, 0 },
    { "2024-02-01T14:00:ZZ", 0, 0 },
    { "2024-02-01T04:23+14:40", 0, 0 },
    { "2024-02-01T11:22-05:", 0, 0 },
    { "2024-02-01more", 0, 0 },
    { "2024-02-01T01:00Zx", 0, 0 },
    { "2024-02-01T", 0, 0 },
    { "TBA", 0, 0 },
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    cJSON *v = cJSON_CreateObject();
    cJSON_AddStringToObject(v, "released", cases[i].s);
    Event e = { 0 };
    assert(release_day(v, &e) == !!cases[i].day);
    if (cases[i].day)
      assert(e.month == 2024 * 12 + cases[i].month - 1 && e.day == cases[i].day);
    cJSON_Delete(v);
  }
  cJSON *conflict = cJSON_Parse("{\"released\":\"2024-02-01\",\"firstAired\":\"2028-01-02\"}");
  Event e = { 0 };
  assert(!release_day(conflict, &e));
  cJSON_Delete(conflict);
  paint();
  assert(hit_at(300, 500)->shield);
  tap(30, 30);
  assert(!C && !calls);
}

static cJSON *series(int count) {
  cJSON *m = cJSON_CreateObject(), *videos = cJSON_AddArrayToObject(m, "videos");
  for (int i = 1; i <= count; i++) {
    cJSON *v = cJSON_CreateObject();
    cJSON_AddItemToArray(videos, v);
    cJSON_AddNumberToObject(v, "season", 1);
    cJSON_AddNumberToObject(v, "episode", i);
    char date[24];
    snprintf(date, sizeof date, "2024-02-%02d", 1 + (i - 1) % 28);
    cJSON_AddStringToObject(v, "released", date);
  }
  return m;
}
#define SAVED "\"a\":{\"_id\":\"a\",\"type\":\"series\",\"removed\":false,\"name\":\"Alpha\"}"
static void test_status(void) {
  reset("{" SAVED "}");
  cJSON *item = lib_get("a");
  assert(eligible(item));
  assert(nm_status_choose(item, NM_HOLD, 100) && !eligible(item));
  assert(nm_status_choose(item, NM_DROPPED, 200) && !eligible(item));
  show();
  assert(!C->count && !calls);
  key(K_BACK);
  assert(nm_status_choose(item, NM_PLAN, 300) && eligible(item));
  assert(nm_status_choose(item, NM_WATCHING, 400) && eligible(item));
  assert(nm_status_choose(item, NM_COMPLETED, 500) && eligible(item));
}
/* a show followed without saving it stays on the calendar between its episodes */
static void test_followed(void) {
  char recent[40], old[40], text[900];
  double now = (double)time(NULL) * 1000;
  nm_ms_iso(now - 5 * 86400000.0, recent, sizeof recent);
  nm_ms_iso(now - 90 * 86400000.0, old, sizeof old);
#define SHOW(id, state) "\"" id "\":{\"_id\":\"" id "\",\"name\":\"N\",\"type\":\"series\",\"removed\":true,\"temp\":true,\"state\":{" state "}}"
  snprintf(text, sizeof text,
           "{" SHOW("end", "\"timeOffset\":99,\"duration\":100,\"lastWatched\":\"%s\"") "," SHOW(
               "marked", "\"nvEps\":[\"1:1\"],\"lastWatched\":\"%s\"") "," SHOW("looked", "\"lastWatched\":\"%s\"") "," SHOW(
               "left", "\"nvEps\":[\"1:1\"],\"lastWatched\":\"%s\"") "}",
           recent, recent, recent, old);
  reset(text);
  assert(eligible(lib_get("end")) && eligible(lib_get("marked")));
  assert(!eligible(lib_get("looked")) && !eligible(lib_get("left")));
  cJSON_AddItemToObject(marks, "marked", cJSON_Parse("{\"at\":1,\"offset\":0}")); /* taken off Continue Watching */
  assert(!eligible(lib_get("marked")));
}
static void test_agenda(void) {
  reset(
      "{" SAVED ","
      "\"b\":{\"_id\":\"b\",\"name\":\"Beta\",\"type\":\"series\",\"removed\":true,\"temp\":true,\"state\":{\"timeOffset\":25}},"
      "\"c\":{\"_id\":\"c\",\"name\":\"Movie\",\"type\":\"movie\",\"removed\":false},"
      "\"d\":{\"_id\":\"d\",\"name\":\"Gone\",\"type\":\"series\",\"removed\":true,\"state\":{\"timeOffset\":22}},"
      "\"e\":{\"_id\":\"e\",\"name\":\"Done\",\"type\":\"series\",\"removed\":true,\"temp\":true,\"state\":{\"timeOffset\":99,\"duration\":100}},"
      "\"f\":{\"_id\":\"f\",\"name\":\"Hidden\",\"type\":\"series\",\"removed\":true,\"temp\":true,\"state\":{\"timeOffset\":5}}}");
  cJSON_AddItemToObject(marks, "f", cJSON_Parse("{\"offset\":5}"));
  cJSON_AddItemToObject(cache, "a", series(18));
  show();
  assert(C->count == 2);
  tick(0);
  assert(!calls && C->length == 18 && C->pos == 4);
  tick(0);
  assert(calls == 1 && pending == 1 && !strcmp(queue[0].id, "b"));
  key(K_CH_DOWN);
  assert(C->pos == 10 && C->top == 5);
  answer(cJSON_Parse("{\"videos\":["
                     "{\"season\":1,\"episode\":4,\"released\":\"2024-02-01\",\"firstAired\":\"2024-02-03\"},"
                     "{\"season\":1,\"episode\":4,\"released\":\"2024-02-03\"},"
                     "{\"season\":0,\"episode\":1,\"released\":\"2024-02-03\"},"
                     "{\"season\":2,\"episode\":1,\"released\":\"2024-02-03\",\"name\":\" TBA\"},"
                     "{\"season\":2,\"episode\":2,\"released\":\"2024-02-03\",\"title\":\"tba\"},"
                     "{\"episode\":1,\"released\":\"2024-02-03\"},"
                     "{\"season\":1,\"number\":2,\"released\":\"invalid\",\"firstAired\":\"2024-02-03\"}]}"));
  assert(C->length == 20 && C->days[3] == 3 && C->events[C->rows[C->pos]].day == 11);
  assert(C->events[C->rows[3]].episode == 2 && C->events[C->rows[4]].episode == 4);
  paint();
  tap(832, 396); /* Feb 3, Saturday */
  assert(C->pos == 2);
  rtl = 1;
  paint();
  tap(1920 - 846, 244);
  assert(C->month == C->now + 1 && !C->length);
  paint();
  tap(1920 - 258, 951);
  assert(C->month == C->now && C->length == 20);
  paint();
  const Hit *row = hit_at(1920 - 1100, 431);
  assert(row && row->focus);
  row->focus(row->a, row->b);
  assert(C->pos == C->top + 1);
  Event selected = C->events[C->rows[C->pos]];
  tap(1920 - 1100, 431);
  assert(!C && entered == 1 && !strcmp(opened.it.id, "a") && !opened.it.cw && !opened.openStreams);
  assert(opened.focusSeason == selected.season && opened.focusEpisode == selected.episode);
}
static void test_scope(void) {
  reset("{" SAVED "}");
  show();
  tick(0);
  key(K_BACK);
  calls = 0;
  show();
  tick(0);
  assert(!calls); /* do not duplicate the previous visit's in-flight fetch */
  answer(series(2));
  assert(!C->n && !C->waiting);
  tick(0);
  profile++;
  answer(series(1));
  assert(!C && !app_overlay);
  calls = 0;
  SCR = SCR_SET;
  cJSON_AddItemToObject(cache, "a", series(4));
  show();
  tick(0);
  key(K_OK);
  assert(C && entered == 1);
  revision++;
  cJSON_DeleteItemFromObject(library, "a");
  paint();
  assert(!C->length);
  scope++;
  paint();
  assert(!C && !app_overlay && !calls);
  signed_in = 0;
  calendar_show();
  assert(!app_overlay);
  signed_in = 1;
}
static void test_limits(void) {
  reset("{}");
  for (int i = 0; i < SHOWS + 6; i++) {
    char id[32];
    snprintf(id, sizeof id, "id-%d", i);
    cJSON *item = cJSON_AddObjectToObject(library, id);
    cJSON_AddStringToObject(item, "_id", id);
    cJSON_AddStringToObject(item, "name", id);
    cJSON_AddStringToObject(item, "type", "series");
    cJSON_AddBoolToObject(item, "removed", 0);
    cJSON_AddNumberToObject(item, "_mtime", i);
  }
  show();
  assert(C->count == SHOWS && C->partial && !strcmp(C->shows[SHOWS - 1].id, "id-6"));
  for (int i = 0; i < 60; i++)
    tick(0);
  assert(calls == PENDING);
  for (int i = 0; i < 80; i++) {
    if (pending)
      answer(NULL);
    tick(0);
  }
  assert(!loading() && !pending && calls == LOOKUPS && !C->length && C->partial);
  for (int i = 0; i < 30; i++)
    key(K_LEFT);
  assert(C->month == C->now - MONTHS);
  for (int i = 0; i < 60; i++)
    key(K_RIGHT);
  assert(C->month == C->now + MONTHS && calls == LOOKUPS);
  key(K_GREEN);
  assert(C->month == C->now);
  key(K_BACK);
  reset("{" SAVED "}");
  cJSON_AddItemToObject(cache, "a", series(VIDEOS + 10));
  show();
  tick(0);
  assert(C->partial && C->n == VIDEOS && !calls);
  key(K_BACK);
  reset("{" SAVED "}");
  show();
  tick(0);
  clock_now += 25;
  tick(0);
  assert(!loading() && C->partial);
  answer(series(1));
  assert(!C->n && !C->waiting);
  key(K_BACK);
  reset("{" SAVED "}");
  synchronous = 1;
  show();
  tick(0);
  assert(!loading() && C->partial && !outstanding);
  key(K_BACK);
}
int main(void) {
  test_dates();
  test_status();
  test_followed();
  test_agenda();
  test_scope();
  test_limits();
  cJSON_Delete(library);
  cJSON_Delete(cache);
  cJSON_Delete(marks);
  puts("calendar: dates, agenda, input, scope, offline and limits passed");
  return 0;
}
