#include "core/trackorder.h"
#include "core/prefetch.h"
#include "core/oledidle.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void tracks(void) {
  const TrackOrder audio[] = {
    { .role = 2, .language = 4 }, { .language = 1 }, { .language = 4 },
    { .role = 1, .language = 4 }, { .language = 4, .atmos = 1 }, { .language = 1 }
  };
  const int want[] = { 4, 2, 1, 5, 3, 0 };
  int order[6];
  track_order(audio, order, 6);
  assert(!memcmp(order, want, sizeof want));
  const TrackOrder text[] = { { .label = "Spanish" }, { .language = 1, .label = "French" }, { .label = "English" } };
  track_order(text, order, 3);
  assert(order[0] == 1 && order[1] == 2 && order[2] == 0);
  assert(track_subtitle_flags("English (SDH) [forced]") == (TRACK_SDH | TRACK_FORCED));
  assert(!track_subtitle_flags("unforced nonSDH"));
}

static double now;
static unsigned issued, cancelled, replies;
static struct {
  NetCb cb;
  void *ud;
} fake[PREFETCH_REQUESTS + 1];

double app_now(void) { return now; }
unsigned net_get_bg_max(const char *url, int timeout, size_t maxBody, NetCb cb, void *ud) {
  assert(!strcmp(url, "fixture") && timeout == 5000 && maxBody == 256);
  assert(issued < sizeof fake / sizeof *fake);
  fake[issued].cb = cb;
  fake[issued].ud = ud;
  return ++issued;
}
unsigned net_addon_get(const char *url, int timeout, int bg, size_t maxBody, NetCb cb, void *ud) {
  assert(bg && !strcmp(url, "listing"));
  return net_get_bg_max("fixture", timeout, maxBody, cb, ud);
}
void net_cancel(unsigned id) {
  assert(id > 0 && id <= issued);
  cancelled++;
}
static void callback(int st, const unsigned char *b, size_t n, void *ud) {
  assert(st == 200 && !b && !n && !ud);
  replies++;
}
static void warming(void) {
  assert(prefetch_addon("listing", 256, callback, NULL));
  for (int i = 1; i < PREFETCH_REQUESTS; i++)
    assert(prefetch_get("fixture", 256, callback, NULL));
  fake[0].cb(200, NULL, 0, fake[0].ud);
  assert(replies == 1 && !prefetch_get("fixture", 256, callback, NULL));
  prefetch_cancel();
  assert(cancelled == PREFETCH_REQUESTS - 1);
  now = 11.99;
  assert(!prefetch_get("fixture", 256, callback, NULL));
  now = 12;
  assert(prefetch_get("fixture", 256, callback, NULL));
  for (int i = 1; i < PREFETCH_REQUESTS; i++)
    fake[i].cb(200, NULL, 0, fake[i].ud);
  assert(replies == 1);
  fake[PREFETCH_REQUESTS].cb(200, NULL, 0, fake[PREFETCH_REQUESTS].ud);
  assert(replies == 2);
}
static void idle_timer(void) {
  OledIdle idle = { .activeAt = 100 };
  assert(!oled_idle(&idle, 279, 100, 3, 0).shade);
  OledDim dim = oled_idle(&idle, 282, 100, 3, 0);
  assert(dim.shade > 0.6f && dim.dx > 0 && dim.dy > 0);
  assert(!oled_idle(&idle, 283, 283, 3, 0).shade);
  assert(!oled_idle(&idle, 500, 283, 3, 1).shade);
  assert(!oled_idle(&idle, 600, 283, 3, 0).shade);
  assert(oled_idle(&idle, 682, 283, 3, 0).shade > 0.6f);
  assert(!oled_idle(&idle, 1000, 283, 0, 0).shade);
}

#include "core/recent.h"
#include "core/catalog_score.h"
static void history(void) {
  Recent h = {0};
  recent_commit(&h, "  ");
  assert(!h.n);
  for (int i = 0; i < 10; ++i) {
    char s[] = "Film 0";
    s[5] += i;
    recent_commit(&h, s);
  }
  recent_commit(&h, " film 4 ");
  assert(h.n == 8 && !strcmp(h.q[0], "film 4") && !strcmp(h.q[7], "Film 2"));
  recent_remove(&h, 0);
  assert(h.n == 7 && !strcmp(h.q[0], "Film 9"));
  recent_commit(&h, "夕暮れ");
  assert(!strcmp(h.q[0], "夕暮れ"));
}
int main(void) {
  history();
  char label[24];
  assert(poster_score("2026   123 min   IMDb 8.3", label, sizeof label) && !strcmp(label, "IMDb 8.3"));
  assert(poster_score("TMDB 7.86", label, sizeof label) && !strcmp(label, "TMDB 7.9"));
  assert(!poster_score("PG-13", label, sizeof label) && !poster_score("IMDb 77%", label, sizeof label));
  tracks();
  warming();
  idle_timer();
  puts("Track ordering, prefetch and OLED idle timer passed");
}
