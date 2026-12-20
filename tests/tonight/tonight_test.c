/* Drive the TV sheet with the real hit registry and a fixed local clock. */
#include <assert.h>
#include <time.h>

static time_t wall;
static time_t fixture_time(time_t *out) {
  if (out)
    *out = wall;
  return wall;
}
#define time fixture_time
#include "screens/tonight.c"
#undef time

Scr SCR = SCR_LIB;
Screen *app_overlay;
static cJSON *library, *cache;
static unsigned scope, library_version;
static int profile, rtl, share_on, share_allowed = 1, guest_count, open_count, play_count, cache_calls;
static MovieGuest eligible_guests[12];
static char opened[64];
static double monotonic;
static const char *last_icon;
static char rendered[8192];
static struct {
  void (*cb)(cJSON *, void *);
  void *context;
  char id[64];
} requests[2];

int app_rtl(void) { return rtl; }
int app_mirror_key(int k) {
  return rtl && k == K_LEFT ? K_RIGHT : rtl && k == K_RIGHT ? K_LEFT : k;
}
double app_now(void) { return monotonic; }
unsigned store_scope_serial(void) { return scope; }
int prof_current(void) { return profile; }
int prof_count(void) { return guest_count + 1; }
int sb_signed_in(void) { return 1; }
unsigned lib_version(void) { return library_version; }
cJSON *lib_all(void) { return library; }
cJSON *lib_get(const char *id) { return cJSON_GetObjectItemCaseSensitive(library, id); }
int lib_movie_watched(const cJSON *row) {
  return js_num(js_obj(row, "state"), "timesWatched", 0) > 0;
}
int movie_can_share(void) { return share_allowed; }
int movie_sharing(void) { return share_on; }
int movie_share(int on) {
  if (on && !share_allowed)
    return 0;
  share_on = on;
  return 1;
}
int movie_guests(MovieGuest *out, int cap) {
  assert(cap >= guest_count);
  memcpy(out, eligible_guests, (size_t)guest_count * sizeof *out);
  return guest_count;
}
cJSON *sb_meta_cached(const char *type, const char *id) {
  assert(!strcmp(type, "movie"));
  return cJSON_GetObjectItemCaseSensitive(cache, id);
}
void sb_meta(const char *type, const char *id, void (*cb)(cJSON *, void *), void *context) {
  assert(!strcmp(type, "movie"));
  for (size_t i = 0; i < sizeof requests / sizeof *requests; i++)
    if (!requests[i].cb) {
      requests[i].cb = cb;
      requests[i].context = context;
      strcpy(requests[i].id, id);
      cache_calls++;
      return;
    }
  assert(0);
}
static void answer(int i, const char *meta) {
  assert(requests[i].cb);
  cJSON *node = cJSON_Parse(meta);
  requests[i].cb(node, requests[i].context);
  requests[i].cb = NULL;
  cJSON_Delete(node);
}
int sb_runtime_min(const char *s) { return atoi(s); }
void addon_extra_add(char *extra, size_t cap, const char *name, const char *value) { assert(0); }
void sb_fill_item(Item *item, const cJSON *row, const char *type) {
  memset(item, 0, sizeof *item);
  snprintf(item->id, sizeof item->id, "%s", js_str(row, "_id", ""));
}
void sb_fmt_runtime(int mn, char *out, size_t cap) { snprintf(out, cap, "%d min", mn); }
void app_open_item(const Item *item) {
  assert(!app_overlay);
  open_count++;
  strcpy(opened, item->id);
}
void app_play_from_start(const Item *item) {
  assert(!app_overlay);
  play_count++;
  strcpy(opened, item->id);
}
void toast(const char *msg, int ms, const char *key) { assert(0); }
int form_touch(void) { return 0; }
int gfx_clip_get(float *x, float *y, float *w, float *h) { return 0; }
void gfx_xform_point(float *x, float *y) {}
void gfx_rect(float x, float y, float w, float h, uint32_t ink) {}
void gfx_rrect(float x, float y, float w, float h, float radius, uint32_t ink) {}
void gfx_ring(float x, float y, float w, float h, float radius, float thick, uint32_t ink) {}
void icon_draw(const char *name, float x, float y, float size, uint32_t ink) { last_icon = name; }
uint32_t acc_a(float a) { return 0; }
const char *T(const char *s) { return s; }
const char *i18n_lang(void) { return rtl ? "ar" : "en"; }
float text_width(const char *s, int px, int weight, float tracking) { return strlen(s) * px * 0.5f; }
int text_line_height(int px) { return px; }
const char *T1(const char *s, const char *k, const char *v) {
  static char buffers[4][256];
  static unsigned next;
  char *out = buffers[next++ % 4];
  const char *begin = strchr(s, '{');
  const char *end = strchr(begin, '}');
  snprintf(out, 256, "%.*s%s%s", (int)(begin - s), s, v, end + 1);
  return out;
}
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t ink, float tracking, float maxW, int align) {
  size_t n = strlen(rendered);
  snprintf(rendered + n, sizeof rendered - n, "%s\n", s);
  return 0;
}
int text_draw_wrapped(const char *s, float x, float y, float w, int lines, int px, int weight, uint32_t ink,
                      float tracking, int align, float lineHeight) {
  text_draw(s, x, y, px, weight, ink, tracking, w, align);
  return 1;
}

static time_t local(int y, int m, int d, int h, int mn, int s) {
  struct tm t = { .tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d, .tm_hour = h, .tm_min = mn, .tm_sec = s,
                  .tm_isdst = -1 };
  return mktime(&t);
}
static void reset(const char *json) {
  dismiss();
  cJSON_Delete(library);
  cJSON_Delete(cache);
  library = cJSON_Parse(json);
  cache = cJSON_CreateObject();
  assert(library && cache);
  library_version++;
  scope++;
  wall = local(2026, 12, 31, 23, 30, 15);
  share_allowed = 1;
  share_on = guest_count = rtl = open_count = play_count = cache_calls = 0;
  monotonic = 1;
}
static void press(int k) {
  assert(app_overlay == &sheet);
  assert(app_overlay->key(app_mirror_key(k)));
}
static void paint(void) {
  assert(app_overlay == &sheet);
  rendered[0] = 0;
  hit_begin();
  app_overlay->draw();
}
static void tap(float x, float y) {
  paint();
  const Hit *target = hit_at(x, y);
  assert(target && target->act && !target->shield);
  if (target->focus)
    target->focus(target->a, target->b);
  target->act(target->a, target->b);
}
static void tick_at(double at) {
  monotonic = at;
  if (app_overlay)
    app_overlay->tick(0.1f);
}

#define SAVED(id) "\"_id\":\"" id "\",\"name\":\"" id "\",\"type\":\"movie\",\"removed\":false,"
#define A "\"a\":{" SAVED("a") "\"runtime\":89,\"genres\":[\"Comedy\",\"Sci-Fi\"]}"
#define B "\"b\":{" SAVED("b") "\"runtime\":90,\"genres\":[\"Comedy\"]}"
#define COLD "\"cold\":{" SAVED("cold") "\"genres\":[\"Comedy\"]}"
#define LATE "\"future\":{" SAVED("future") "\"runtime\":90,\"released\":\"2027-01-01\"}"
#define SEEN "\"seen\":{" SAVED("seen") "\"runtime\":90,\"state\":{\"timesWatched\":1}}"
#define GROUP_MOVIE "\"joint\":{" SAVED("joint") "\"runtime\":100,\"genres\":[\"Action\",\"Science Fiction\"]}"

static void facts_and_cutoff(void) {
  reset("{" A "," B "," COLD "," LATE "," SEEN "}");
  TonightMovie a, b, cold, future;
  tonight_read(&a, lib_get("a"), NULL);
  tonight_read(&b, lib_get("b"), NULL);
  tonight_read(&cold, lib_get("cold"), NULL);
  tonight_read(&future, lib_get("future"), NULL);
  time_t midnight = local(2027, 1, 1, 0, 0, 0);
  assert(tonight_first_finish(wall) == midnight);
  assert(tonight_fits(&a, wall, wall + 89 * 60, 0, NULL, 0));
  assert(!tonight_fits(&b, wall, wall + 90 * 60 - 1, 0, NULL, 0));
  assert(!tonight_fits(&a, wall, wall - 1, 0, NULL, 0));
  assert(!tonight_fits(&cold, wall, midnight + 7200, 0, NULL, 0));
  assert(!tonight_fits(&future, wall, midnight + 7200, 0, NULL, 0));
  assert(tonight_fits(&future, midnight, midnight + 7200, 0, NULL, 0));
  assert(!tonight_saved(lib_get("seen")));
  assert(tonight_genre("sCiEnCe FiCtIoN") == tonight_genre("Sci-Fi"));
  time_t spring = local(2026, 3, 8, 1, 55, 0);
  assert(tonight_first_finish(spring) == local(2026, 3, 8, 3, 0, 0));
  cJSON *meta = cJSON_Parse("{\"id\":\"cold\",\"runtime\":\"85 min\",\"release_date\":\"2026-12-31T23:50:00-07:00\"}");
  tonight_read(&cold, lib_get("cold"), meta);
  assert(cold.minutes == 85 && cold.released == local(2026, 12, 31, 23, 50, 0));
  cJSON_Delete(meta);
}

static void remote_and_pointer(void) {
  reset("{" A "," B "," COLD "," LATE "," SEEN "}");
  tonight_show();
  paint();
  assert(strstr(rendered, "Tomorrow at 1:30 AM"));
  press(K_DOWN); /* Genre */
  press(K_RIGHT); /* Action */
  press(K_RIGHT); /* Adventure */
  press(K_RIGHT); /* Animation */
  press(K_RIGHT); /* Biography */
  press(K_RIGHT); /* Comedy */
  press(K_DOWN);
  press(K_DOWN);
  press(K_DOWN);
  press(K_OK);
  assert(!strcmp(C.result, "a"));
  paint();
  assert(strstr(rendered, "89 min") && strstr(rendered, "Ends at Tomorrow at 12:59 AM") &&
         strstr(rendered, "Matches Comedy"));
  press(K_OK);
  assert(!strcmp(C.result, "b"));
  press(K_OK);
  assert(!strcmp(C.result, "a"));
  rtl = 1;
  int before = C.slot;
  tap(SB_W - 822, 277); /* visually left points forward in RTL */
  assert(C.slot == before + 1 && !strcmp(last_icon, "k_left"));
  press(K_RIGHT);
  assert(C.slot == before);
  tap(SB_W - 370, 616);
  assert(!strcmp(C.result, "a"));
  tap(SB_W - 370, 681);
  assert(open_count == 1 && !strcmp(opened, "a") && !app_overlay);
  tonight_show();
  tap(SB_W - 370, 616);
  press(K_PLAY);
  assert(play_count == 1 && !strcmp(opened, "a") && !app_overlay);
}

static void consent_and_scope(void) {
  reset("{" A "," B "," GROUP_MOVIE "}");
  eligible_guests[0] = (MovieGuest){ .id = 10, .name = "Sam", .genres = { "Sci-Fi" }, .n = 1 };
  eligible_guests[1] = (MovieGuest){ .id = 11, .name = "Morgan", .genres = { "Action" }, .n = 1 };
  guest_count = 2;
  tonight_show();
  tap(340, 490);
  assert(share_on);
  tap(340, 490);
  assert(!share_on);
  tap(340, 420);
  press(K_OK);
  press(K_DOWN);
  press(K_OK);
  press(K_DOWN);
  press(K_OK);
  tap(340, 611);
  assert(!strcmp(C.result, "joint"));
  guest_count = 1; /* revoke after the result was displayed, before another tick */
  tap(340, 689);
  assert(!open_count && !C.result[0] && C.groupBlocked);
  paint();
  assert(strstr(rendered, "Your group changed"));
  tap(340, 611);
  assert(!C.result[0]); /* no silent switch to a solo recommendation */
  tap(340, 420);
  tap(700, 790);
  tap(340, 611);
  assert(!strcmp(C.result, "a"));
  scope++;
  press(K_PLAY);
  assert(!app_overlay && !play_count);
  tonight_show();
  profile++;
  tick_at(2);
  assert(!app_overlay);
}

static void empty_and_async(void) {
  reset("{}");
  tonight_show();
  paint();
  assert(strstr(rendered, "Save an unwatched movie"));
  press(K_BACK);
  reset("{" COLD "}");
  tonight_show();
  tick_at(1.1);
  assert(cache_calls == 1 && C.waiting == 1);
  press(K_BACK);
  tonight_show();
  tick_at(1.2);
  assert(cache_calls == 2 && C.waiting == 1);
  answer(0, "{\"id\":\"cold\",\"runtime\":20}");
  assert(C.waiting == 1 && C.movies[0].minutes == 0);
  answer(1, "{\"id\":\"cold\",\"runtime\":55,\"genres\":[\"Comedy\"]}");
  tap(340, 611);
  assert(!strcmp(C.result, "cold"));
  tap(340, 611);
  assert(C.notice == NO_OTHER && !strcmp(C.result, "cold"));
  paint();
  assert(strstr(rendered, "No other saved movie"));
  cJSON_AddItemToObject(lib_get("cold"), "state", cJSON_Parse("{\"timesWatched\":1}"));
  library_version++;
  tap(340, 690);
  assert(!open_count && !C.result[0]);
  press(K_BACK);
}

int main(void) {
  facts_and_cutoff();
  remote_and_pointer();
  consent_and_scope();
  empty_and_async();
  cJSON_Delete(library);
  cJSON_Delete(cache);
  puts("tonight tests passed");
  return 0;
}
