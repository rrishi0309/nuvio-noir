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
#include "../glass_stubs.h"
#undef time

Scr SCR = SCR_LIB;
Screen *app_overlay;
static cJSON *library, *cache;
static unsigned scope, library_version, metadata_version;
static int profile, rtl, share_on, share_allowed = 1, guest_count, open_count, play_count, cache_calls;
static int async_guests, guest_checks;
static void (*guest_reply)(int, const char *, void *);
static void *guest_context;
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
unsigned sb_meta_version(void) { return metadata_version; }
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
void movie_confirm_guests(void (*cb)(int, const char *, void *), void *ud) {
  guest_checks++;
  if (async_guests) {
    assert(!guest_reply);
    guest_reply = cb;
    guest_context = ud;
  } else
    cb(1, NULL, ud);
}
static void confirm_guest_reply(int ok) {
  assert(guest_reply);
  void (*cb)(int, const char *, void *) = guest_reply;
  guest_reply = NULL;
  cb(ok, ok ? NULL : "fixture unavailable", guest_context);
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
  cJSON *node = meta ? cJSON_Parse(meta) : NULL;
  requests[i].cb(node, requests[i].context);
  requests[i].cb = NULL;
  cJSON_Delete(node);
}
static void cache_meta(const char *id, const char *json) {
  cJSON *meta = cJSON_Parse(json);
  assert(meta);
  cJSON_DeleteItemFromObjectCaseSensitive(cache, id);
  assert(cJSON_AddItemToObject(cache, id, meta));
  metadata_version++;
}
int sb_runtime_min(const char *s) { return atoi(s); }
static unsigned chance;
int plat_random(void *buf, int n) {
  assert(n == (int)sizeof chance);
  memcpy(buf, &chance, sizeof chance);
  return 1;
}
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
GLuint img_get_shaped(const char *url, int w, int h, float radius, int fit) { return 0; }
int img_shaped_failed(const char *url, int w, int h, float radius, int fit) { return 0; }
int ph_picture(GLuint tex, float x, float y, float w, float h, float r, uint32_t tint) { return 0; }
void ph_surface(float x, float y, float w, float h, float r) {}
void gfx_xform_point(float *x, float *y) {}
void gfx_rect(float x, float y, float w, float h, uint32_t ink) {}
void gfx_rrect(float x, float y, float w, float h, float radius, uint32_t ink) {}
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
  for (int i = 0; i < (int)(sizeof requests / sizeof *requests); i++)
    if (requests[i].cb)
      answer(i, NULL);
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
  async_guests = guest_checks = 0;
  assert(!guest_reply);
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
#define COMPLETED "\"completed\":{" SAVED("completed") "\"nvStatus\":\"completed\",\"runtime\":80}"
#define DROPPED "\"dropped\":{" SAVED("dropped") "\"nvStatus\":\"dropped\",\"runtime\":70}"
#define GROUP_MOVIE "\"joint\":{" SAVED("joint") "\"runtime\":100,\"genres\":[\"Action\",\"Science Fiction\"]}"

static void facts_and_cutoff(void) {
  reset("{" A "," B "," COLD "," LATE "," SEEN "," COMPLETED "," DROPPED "}");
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
  assert(!tonight_saved(lib_get("completed")) && !tonight_saved(lib_get("dropped")));
  assert(tonight_taste_source(lib_get("seen")) && tonight_taste_source(lib_get("completed")));
  assert(!tonight_taste_source(lib_get("dropped")));
  assert(tonight_genre("sCiEnCe FiCtIoN") == tonight_genre("Sci-Fi"));
  time_t spring = local(2026, 3, 8, 1, 55, 0);
  assert(tonight_first_finish(spring) == local(2026, 3, 8, 3, 0, 0));
  cJSON *meta = cJSON_Parse("{\"id\":\"cold\",\"runtime\":\"85 min\",\"release_date\":\"2026-12-31T23:50:00-07:00\"}");
  tonight_read(&cold, lib_get("cold"), meta);
  assert(cold.minutes == 85 && cold.released == local(2026, 12, 31, 23, 50, 0));
  cJSON_Delete(meta);
}

/* another evening, another first pick; and one left in its credits is not offered as unwatched */
static void first_pick(void) {
  const char *want[] = { "a", "b", "a" };
  reset("{" A "," B "," SEEN "}");
  for (int i = 0; i < 3; i++) {
    chance = (unsigned)i << 1;
    tonight_show();
    pick();
    assert(!strcmp(C.result, want[i]));
    pick();
    assert(!strcmp(C.result, want[i][0] == 'a' ? "b" : "a"));
    dismiss();
  }
  chance = 2; /* it starts at b, which is over in time but was left in its credits */
  cJSON_AddItemToObject(lib_get("b"), "state", cJSON_Parse("{\"timeOffset\":5160000,\"duration\":5340000}"));
  tonight_show();
  pick();
  assert(C.n == 1 && !strcmp(C.result, "a"));
  pick();
  assert(C.notice == NO_OTHER && !strcmp(C.result, "a"));
  dismiss();
  chance = 0;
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
  assert(strstr(rendered, "89 min") && strstr(rendered, "Ends at 12:59 AM") &&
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
  assert(!guest_checks);
}

static void joint_selection(void) {
  assert(C.group && C.guestAction == GUEST_LIST);
  confirm_guest_reply(1);
  assert(C.ng == 1 && C.guestFocus == 10);
  press(K_OK);
  press(K_DOWN);
  press(K_OK);
  assert(!C.group && C.ns == 1);
}

static void guest_revalidation(void) {
  reset("{" A "," GROUP_MOVIE "}");
  cache_meta("a", "{\"runtime\":89,\"genres\":[\"Comedy\",\"Sci-Fi\"]}");
  cache_meta("joint", "{\"runtime\":100,\"genres\":[\"Action\",\"Science Fiction\"]}");
  async_guests = 1;
  eligible_guests[0] = (MovieGuest){ .id = 10, .name = "Sam", .genres = { "Action" }, .n = 1 };
  guest_count = 1;
  tonight_show();
  tick_at(2);
  assert(!guest_checks);
  activate(GROUP);
  assert(guest_checks == 1);
  paint();
  assert(!strstr(rendered, "Sam"));
  guest_count = 0; /* PIN added since the last cached roster */
  confirm_guest_reply(1);
  assert(C.group && !C.ng);
  press(K_BACK);
  activate(GROUP);
  confirm_guest_reply(0);
  assert(C.group && !C.ng && C.notice == GROUP_UNAVAILABLE);
  press(K_BACK);

  guest_count = 1;
  activate(GROUP);
  joint_selection();
  activate(PICK);
  activate(PICK);
  tick_at(4);
  assert(guest_checks == 4 && C.ns == 1 && !C.result[0]);
  confirm_guest_reply(0);
  assert(!C.result[0] && C.groupBlocked);
  activate(PICK);
  assert(guest_checks == 4 && !C.result[0]);

  activate(GROUP);
  joint_selection();
  activate(PICK);
  assert(!C.result[0]);
  confirm_guest_reply(1);
  assert(!strcmp(C.result, "joint"));
  activate(OPEN);
  assert(!open_count && app_overlay);
  guest_count = 0;
  confirm_guest_reply(1);
  assert(!open_count && !C.result[0] && C.groupBlocked);

  guest_count = 1;
  activate(GROUP);
  joint_selection();
  activate(PICK);
  confirm_guest_reply(1);
  press(K_PLAY);
  assert(!play_count && app_overlay);
  confirm_guest_reply(0);
  assert(!play_count && !C.result[0] && C.groupBlocked);

  activate(GROUP);
  joint_selection();
  activate(PICK);
  confirm_guest_reply(1);
  press(K_PLAY);
  confirm_guest_reply(1);
  assert(play_count == 1 && !strcmp(opened, "joint") && !app_overlay);

  tonight_show();
  activate(GROUP);
  joint_selection();
  activate(PICK);
  confirm_guest_reply(1);
  activate(OPEN);
  confirm_guest_reply(1);
  assert(open_count == 1 && !strcmp(opened, "joint") && !app_overlay);

  tonight_show();
  activate(GROUP);
  joint_selection();
  activate(PICK);
  confirm_guest_reply(1);
  activate(OPEN);
  press(K_BACK);
  tonight_show();
  confirm_guest_reply(1);
  assert(open_count == 1 && app_overlay && !C.result[0]);
  press(K_BACK);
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
  tap(700, 827); /* centre of Done below the guest list */
  assert(!C.group);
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

static void late_metadata(void) {
  reset("{\"late\":{" SAVED("late") "\"year\":2020}}");
  tonight_show();
  C.genre = 5; /* Comedy */
  tick_at(1.1);
  assert(cache_calls == 1 && !strcmp(requests[0].id, "late"));
  /* The disk reply ends the callback. The complete network reply only updates the cache. */
  const char *disk = "{\"id\":\"late\",\"year\":2020}";
  cache_meta("late", disk);
  answer(0, disk);
  tick_at(1.2);
  pick();
  assert(C.notice == NO_MATCH && !C.result[0]);
  cache_meta("late", "{\"id\":\"late\",\"runtime\":55,\"genres\":[\"Comedy\"]}");
  pick(); /* Input can arrive before the next tick. */
  assert(!strcmp(C.result, "late"));
  cache_meta("late", "{\"id\":\"late\",\"runtime\":60,\"genres\":[\"Comedy\"]}");
  tick_at(1.3);
  assert(C.movies[0].minutes == 60);
  press(K_BACK);
}

static void rotate_lookups(void) {
  reset("{}");
  for (int i = 0; i <= LOOKUPS; i++) {
    char id[64];
    snprintf(id, sizeof id, "movie%d", i);
    cJSON *row = cJSON_Parse("{\"type\":\"movie\",\"name\":\"Movie\",\"removed\":false}");
    assert(row && cJSON_AddStringToObject(row, "_id", id) && cJSON_AddItemToObject(library, id, row));
  }
  tonight_show();
  for (int i = 0; i < LOOKUPS; i++) {
    tick_at(1.1 + i * 0.1);
    assert(cache_calls == i + 1);
    answer(0, NULL);
  }
  tick_at(3.0);
  assert(cache_calls == LOOKUPS);
  press(K_BACK);
  tonight_show();
  tick_at(3.1);
  assert(!strcmp(requests[0].id, "movie12"));
  answer(0, "{\"id\":\"movie12\",\"runtime\":90}");
  pick();
  assert(!strcmp(C.result, "movie12"));
  tick_at(3.2);
  assert(!strcmp(requests[0].id, "movie0"));
  answer(0, NULL);
  press(K_BACK);
  scope++;
  tonight_show();
  tick_at(3.3);
  assert(!strcmp(requests[0].id, "movie0"));
  answer(0, NULL);
  press(K_BACK);
}

static void watched_only(void) {
  reset("{" SEEN ",\"history\":{\"_id\":\"history\",\"name\":\"History\",\"type\":\"movie\",\"removed\":true,"
        "\"temp\":true,\"state\":{\"timesWatched\":1}}}");
  assert(!tonight_taste_source(lib_get("history")));
  tonight_show();
  assert(C.n == 0 && !sb_meta_cached("movie", "seen"));
  tick_at(1.1);
  assert(cache_calls == 1 && !strcmp(requests[0].id, "seen"));
  const char *meta = "{\"id\":\"seen\",\"genres\":[\"Drama\"]}";
  cache_meta("seen", meta);
  answer(0, meta);
  assert(tonight_genres(sb_meta_cached("movie", "seen")) == tonight_genre("Drama"));
  tick_at(1.2);
  pick();
  assert(cache_calls == 1 && C.notice == NO_MATCH && !C.result[0]);
  press(K_BACK);
}

int main(void) {
  facts_and_cutoff();
  first_pick();
  remote_and_pointer();
  consent_and_scope();
  guest_revalidation();
  empty_and_async();
  late_metadata();
  rotate_lookups();
  watched_only();
  cJSON_Delete(library);
  cJSON_Delete(cache);
  puts("tonight tests passed");
  return 0;
}
