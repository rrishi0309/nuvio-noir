/* Preview settings and the TV's muted startup use no real account or device. */
#include "../../src/core/bgtrailer.c"
#include "../../src/screens/btrailer.c"
#include <assert.h>

static int ram = 2400;
static char mode[24], master[24], volume[24];
int plat_mem_total_mb(void) { return ram; }
static char *pref(const char *key) {
  if (!strcmp(key, "bgTrailer")) return master;
  if (!strcmp(key, "bgPreview")) return mode;
  assert(!strcmp(key, "bgTrailerVol"));
  return volume;
}
void store_set(const char *key, const char *value) {
  snprintf(pref(key), sizeof mode, "%s", value);
}
const char *store_get(const char *key, const char *fallback) {
  return *pref(key) ? pref(key) : fallback;
}

unsigned anim_moves;
static int playing, gate, unavailable, proxyStops, volRequest, loads;
static char loaded[128];
int player_open(void) {
  return playing;
}
double app_now(void) {
  return 20;
}
void trailer_cancel(unsigned id) {
  (void)id;
}
void video_buffer_ahead(int secs) {
  assert(!secs);
}
void video_silent_start(void) {
  gate++;
}
void video_pause(void) {}
void video_unload(void) {}
void video_set_volume(int pct, int ms) {
  assert(pct == 0 || ms == 1800);
  volRequest = pct;
}
void video_load(const char *url) {
  loads++;
  snprintf(loaded, sizeof loaded, "%s", url);
}
int video_load_at(const char *url, double at) {
  assert(at > 0);
  video_load(url);
  return 1;
}
int hproxy_muted_preview(const char *url, char *out, size_t cap) {
  assert(!strcmp(url, "clip.mp4"));
  snprintf(out, cap, "local.mp4");
  return !unavailable;
}
void hproxy_stop_preview(void) {
  proxyStops++;
}

static void browsing_audio(void) {
  btr_init();
  bgt_set_preference("bgPreview", "imdb");
  store_set("bgTrailerVol", "0");
  st = S_LOAD;
  h_load("clip.mp4", "video/mp4", "title", NULL);
  preview_volume();
  assert(loads == 1 && !strcmp(loaded, "local.mp4") && !volRequest && !gate);
  btr_release();
  assert(proxyStops == 1);
  unavailable = 1;
  st = S_LOAD;
  h_load("clip.mp4", "video/mp4", "title", NULL);
  assert(loads == 1 && !B.own && !gate);
  btr_release();
  store_set("bgTrailerVol", "20");
  st = S_LOAD;
  isTrailer = 1;
  h_load("clip.mp4", "video/mp4", "title", NULL);
  assert(loads == 2 && !strcmp(loaded, "clip.mp4") && gate == 1 && !volRequest);
  preview_volume();
  assert(volRequest == 20);
  btr_release();
  playing = 1;
  h_load("clip.mp4", "video/mp4", "title", NULL);
  assert(loads == 2 && gate == 1);
}

/* the title steps back once the preview runs, and is whole again before it ends */
static void title_steps(void) {
  memset(&CD, 0, sizeof CD);
  double t = 100;
  CD.on = 1;
  CD.since = t;
  for (; t < 101; t += 0.1)
    title_tick(t, 30, 0.1f);
  assert(btr_title_small() == 0); /* read first */
  for (; t < 103; t += 0.1)
    title_tick(t, 28, 0.1f);
  assert(btr_title_small() == 1);
  title_tick(t, 2.1, 0.1f);
  title_tick(t + 0.1, 9, 0.1f); /* the clock jumps about: it does not turn round again */
  for (t += 0.2; t < 105; t += 0.1)
    title_tick(t, 1, 0.1f);
  assert(btr_title_small() == 0);
  CD.back = 0;
  CD.small = 0;
  CD.since = t;
  for (double e = t + 3; t < e; t += 0.1)
    title_tick(t, e - t, 0.1f);
  assert(btr_title_small() == 0); /* too short a preview: it stays */
  /* a key: whole at once */
  CD.on = 1;
  tween_set(&CD.s, 1);
  B.byKey = 1;
  h_hide(1, NULL);
  B.byKey = 0;
  assert(btr_title_small() == 0);
  /* the timed stop is known ahead */
  clip = 1;
  st = S_SHOW;
  showAt = now_s() - 20;
  assert(bgt_left() > 9.5 && bgt_left() < 10.5);
  st = S_OFF;
  assert(bgt_left() > 1e6);
  clip = 0;
  puts("The title steps back and returns before the end");
}
int main(void) {
  assert(!strcmp(bgt_preference(), "imdb") && bgt_volume() == 0);
  ram = 900;
  assert(!strcmp(bgt_preference(), "off"));
  bgt_set_preference("bgPreview", "trailer");
  assert(!strcmp(bgt_preference(), "trailer") && bgt_volume() == 0);
  store_set("bgTrailerVol", "5");
  assert(bgt_volume() == 5);
  bgt_set_preference("bgTrailer", "false");
  assert(!strcmp(bgt_preference(), "off") && bgt_volume() == 0);
  bgt_set_preference("bgTrailer", "true");
  assert(!strcmp(bgt_preference(), "trailer") && bgt_volume() == 5);
  bgt_set_preference("bgPreview", "off");
  assert(!strcmp(master, "false") && bgt_volume() == 0);
  bgt_set_preference("bgTrailer", "true");
  assert(!strcmp(bgt_preference(), "imdb"));
  store_set("bgTrailerVol", "70");
  assert(bgt_volume() == 70);
  clip = 1;
  assert(bgt_volume() == 0);
  clip = 0;
  const char *bad[] = { "0", "-1", "bad", "100x", "101", "9999999999999999999999" };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    store_set("bgTrailerVol", bad[i]);
    assert(bgt_volume() == 0);
  }
  browsing_audio();
  title_steps();
  puts("Muted preview routing, opt-in volume and master switch passed");
}
