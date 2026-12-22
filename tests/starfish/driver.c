/* Use the actual video glue, dlopen ABI, packet handshake and worker threads.
   A test clock advances independently while the movie runs. */
#include "platform/webos/video_webos.c"
#include "platform/webos/starfish.c"
#include "lg.h"
#include <assert.h>

static Counts *counts;
static const char *address = "https://test/film.mkv?token=PRIVATE";
static int disabled, nativeLoads, nativeStart, nativeAudio, nativeText;
static char nativeUrl[256];
static atomic_int busyNetwork, holdNetwork, networkReads, badRange;
static atomic_uint advance;
static int routeDuringEvent;
int SDL_GetDesktopDisplayMode(int display, SDL_DisplayMode *mode) {
  (void)display;
  (void)mode;
  return -1;
}
const char *plat_device_name(void) {
  return "LG webOS 4.10";
}
Uint32 SDL_GetTicks(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (Uint32)(t.tv_sec * 1000 + t.tv_nsec / 1000000) + advance;
}
char *SDL_GetBasePath(void) {
  return strdup("./");
}
void SDL_free(void *p) {
  free(p);
}
const char *store_get(const char *k, const char *def) {
  return disabled && !strcmp(k, "starfishPlayback") ? "false" : def;
}
unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  return 0;
}
int plat_luna_send(const char *uri, const char *payload) {
  return 0;
}
static SDL_bool place(const char *w, SDL_Rect *src, SDL_Rect *dst) {
  return SDL_TRUE;
}
static const char *message(LSMessage *m) {
  if (routeDuringEvent)
    video_audio_output_changed();
  return (const char *)m;
}
static bool capture(LSHandle *h, const char *uri, const char *data, LSFilterFunc cb, void *ctx, unsigned long *tok,
                    void *err) {
  cJSON *j = cJSON_ParseWithOpts(data, NULL, 1);
  assert(j);
  if (!strcmp(uri, "luna://com.webos.media/load")) {
    nativeLoads++;
    snprintf(nativeUrl, sizeof nativeUrl, "%s", js_str(j, "uri", ""));
    const cJSON *opt = js_obj(js_obj(j, "payload"), "option");
    nativeStart = (int)js_num(js_obj(js_obj(opt, "transmission"), "playTime"), "start", 0);
  }
  if (strstr(uri, "selectTrack")) {
    int index = (int)js_num(j, "index", -1);
    if (!strcmp(js_str(j, "type", ""), "audio"))
      nativeAudio = index;
    else
      nativeText = index;
  }
  cJSON_Delete(j);
  return true;
}

struct NetRange {
  int strict, follow;
};
NetRange *net_range_new(void) {
  NetRange *r = calloc(1, sizeof *r);
  r->follow = 1;
  return r;
}
void net_range_strict(NetRange *r, int on) {
  r->strict = on;
}
void net_range_follow(NetRange *r, int on) {
  r->follow = on;
}
void net_range_free(NetRange *r) {
  free(r);
}
int net_range_get(NetRange *r, const char *url, long long pos, long len, unsigned char **out, long *got,
                  long long *total, int *status, int timeout) {
  assert(r->strict && !r->follow && !strcmp(url, address) && pos >= 0 && len > 0 && len <= 2 << 20);
  assert(timeout > 0 && timeout <= 2500);
  networkReads++;
  busyNetwork = 1;
  while (holdNetwork)
    usleep(500);
  busyNetwork = 0;
  FILE *fp = fopen("clip", "rb");
  assert(fp);
  fseek(fp, 0, SEEK_END);
  *total = ftell(fp);
  fseek(fp, pos, SEEK_SET);
  *out = malloc(len);
  *got = (long)fread(*out, 1, len, fp);
  fclose(fp);
  *status = badRange ? 200 : 206;
  return NR_OK;
}
static int idle(void) {
  pthread_mutex_lock(&lock);
  int done = !run.busy;
  pthread_mutex_unlock(&lock);
  return done;
}
#define UNTIL(expr)                             \
  do {                                          \
    for (int t = 0; !(expr) && t < 4000; t++) { \
      video_pump();                             \
      usleep(1000);                             \
    }                                           \
    assert(expr);                               \
  } while (0)
static void loaded(void) {
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"now\"}", (void *)(uintptr_t)session);
  on_event(NULL, (LSMessage *)"{\"loadCompleted\":true}", (void *)(uintptr_t)session);
  video_pump();
}
static void native(void) {
  disabled = 1;
  video_starfish_candidate();
  video_load(address);
  assert(nativeLoads == 1 && !video_starfish_active());
  disabled = 0;
  video_load(address); /* one-shot eligibility */
  video_starfish_candidate();
  video_load("https://user:pass@test/file.mkv");
  video_starfish_candidate();
  video_load("http://127.0.0.1:12/h/test/index.m3u8");
  video_silent_start();
  video_starfish_candidate();
  video_load(address);
  video_load(address);
  assert(nativeLoads == 6 && !networkReads && !strcmp(nativeUrl, address));
  loaded();
  void *ctx = (void *)(uintptr_t)session;
  const char *report = "{\"audioInfo\":{\"track\":2,\"codec\":\"eac3\",\"immersive\":\"ATMOS\"}}";
  on_event(NULL, (LSMessage *)"{\"videoInfo\":{\"hdrType\":\"PRIVATE\"},\"audioInfo\":{\"immersive\":\"PRIVATE\"}}",
           ctx);
  on_event(NULL, (LSMessage *)report, ctx);
  VidTrack t;
  assert(video_audio_report(&t) && t.atmos);
  video_audio_atmos_hint(2, 1, VID_ATMOS_NAME);
  S.dolby.declared = "ATMOS";
  resume.tvAtmos = S.tvAtmos;
  routeDuringEvent = 1;
  on_event(NULL, (LSMessage *)report, ctx);
  routeDuringEvent = 0;
  assert(!video_audio_report(&t) && !resume.tvAtmos && !S.tvAtmos && !S.dolby.declared);
  assert(!*S.dolby.audioImmersive && S.atmosHint.evidence == VID_ATMOS_NAME);
  on_event(NULL, (LSMessage *)"{\"mediaId\":\"old\",\"audioInfo\":{\"track\":1}}", ctx);
  assert(!video_audio_report(&t));
  on_event(NULL, (LSMessage *)report, ctx);
  video_select_text(4);
  video_pause();
  assert(!video_restart_here(NAN) && video_restart_here(31.25));
  assert(nativeStart == 31250 && video_pause_intent() && !S.tvAtmos && !video_audio_report(&t));
  on_event(NULL, (LSMessage *)report, ctx);
  assert(!video_audio_report(&t));
  nativeAudio = nativeText = -1;
  loaded();
  assert(nativeAudio == -1 && nativeText == 4 && video_pause_intent());
  on_event(NULL, (LSMessage *)"{\"sourceInfo\":{\"audioTrackInfo\":[{},{},{}]}}", ctx);
  video_pump();
  assert(nativeAudio == -1); /* the previous session can't supply the list */
  on_event(NULL, (LSMessage *)"{\"sourceInfo\":{\"audioTrackInfo\":[{},{},{}]}}", (void *)(uintptr_t)session);
  video_pump();
  assert(nativeAudio == 2 && nativeText == 4 && video_pause_intent());
  assert(video_time() == 31.25 && video_settling());
  video_load_timed_at("http://127.0.0.1:55/local", 100, 4, 1);
  loaded();
  assert(video_restart_here(45.5) && !strcmp(nativeUrl, "http://127.0.0.1:55/local?t=45.500"));
  assert(video_time() == 45.5 && video_pause_intent());
  video_unload();
  assert(!video_restart_here(13));
}
static void start(double at) {
  video_starfish_candidate();
  video_load_at(address, at);
}
static void controls(void) {
  int old = nativeLoads;
  start(2.2);
  unsigned id = session;
  UNTIL(video_live() && counts->audio);
  assert(video_starfish_active() && video_has_media() && video_time() >= 1.9 && video_time() < 2.6);
  assert(video_width() >= 320 && video_height() >= 180 && video_fps() == 25 && video_duration() >= 5);
  int readyCount, drops;
  video_starfish_frames(&readyCount, &drops);
  assert(readyCount >= 1 && drops == 3 && counts->plays >= 2);
  video_pause();
  UNTIL(counts->pauses > 0);
  assert(video_pause_intent());
  video_seek_now(3.2);
  UNTIL(counts->seeks && !video_settling());
  assert(video_time() >= 2.9 && video_time() < 3.5 && video_state() == VID_PAUSED);
  video_play();
  UNTIL(video_state() == VID_ENDED);
  assert(nativeLoads == old && counts->eos == 1 && counts->audio > 20);
  video_unload();
  UNTIL(idle());
  assert(counts->feeds == counts->freed && counts->destroys == 1);
  start(0);
  UNTIL(video_live());
  player_event(0x12, 0, "PRIVATE", (void *)(uintptr_t)id); /* old player */
  assert(video_starfish_active());
  counts->reject = 1;
  video_pause();
  video_seek_now(3.2);
  UNTIL(nativeLoads == old + 1);
  assert(!video_starfish_active() && video_pause_intent() && nativeStart == 3200 && !strcmp(nativeUrl, address));
  double at = -1;
  assert(video_starfish_take_fallback(&at) && at == 3.2 && !video_starfish_take_fallback(&at));
  video_unload();
  UNTIL(idle());
  counts->reject = 0;
}
static void recovery(void) {
  int old = nativeLoads;
  badRange = 1;
  start(1.25);
  unsigned generation = session;
  UNTIL(nativeLoads == old + 1 && idle());
  assert(session == generation && nativeStart == 1250 && counts->loads == 2);
  badRange = 0;
  holdNetwork = 1;
  start(0);
  UNTIL(busyNetwork);
  video_unload();
  assert(video_state() == VID_IDLE && busyNetwork);
  holdNetwork = 0;
  UNTIL(idle());
  assert(nativeLoads == old + 1 && counts->loads == 2);
  counts->stall = 1;
  start(1.25);
  UNTIL(video_starfish_active());
  advance += 9000;
  UNTIL(nativeLoads == old + 2 && idle());
  assert(!video_starfish_active() && nativeStart == 1250);
  counts->stall = 0;
  start(0);
  UNTIL(video_live());
  video_pause();
  assert(video_restart_here(2.25));
  UNTIL(nativeLoads == old + 3 && idle());
  assert(!video_starfish_active() && nativeStart == 2250 && video_pause_intent());
  video_unload();
}
static void late_release(void) {
  int old = nativeLoads, seeks = counts->seeks, destroys = counts->destroys;
  double at = -1;
  start(0);
  UNTIL(video_live());
  assert(!video_starfish_take_fallback(&at));
  unsigned id = session;
  video_pause();
  counts->deferRelease = counts->stall = 1;
  video_seek_now(3.2);
  UNTIL(counts->seeks > seeks);
  advance += 8100;
  UNTIL(deferredNative && counts->unloads > destroys);
  advance += 2500;
  video_pump();
  assert(nativeLoads == old && sf_releasing() && !video_starfish_take_fallback(&at));
  player_event(0x17, 0, NULL, (void *)(uintptr_t)id);
  UNTIL(nativeLoads == old + 1);
  assert(counts->destroys == destroys + 1 && video_pause_intent() && nativeStart == 3200);
  assert(video_starfish_take_fallback(&at) && at == 3.2 && !video_starfish_take_fallback(&at));
  counts->stall = 0;
  start(0);
  UNTIL(video_live());
  id = session;
  video_load(address);
  UNTIL(deferredNative && counts->unloads > destroys + 1);
  advance += 5000;
  video_pump();
  assert(video_state() == VID_ERROR && sf_releasing() && nativeLoads == old + 1);
  player_event(0x17, 0, NULL, (void *)(uintptr_t)id);
  UNTIL(idle());
  assert(nativeLoads == old + 1 && counts->destroys == destroys + 2);
  counts->deferRelease = 0;
  video_load(address);
  assert(nativeLoads == old + 2 && !video_starfish_take_fallback(&at));
  video_unload();
}
int main(void) {
  void *lib = dlopen("libplayerAPIs.so.1", RTLD_NOW);
  assert(lib);
  counts = dlsym(lib, "counts");
  assert(counts);
  ready = 1;
  strcpy(expWin, "window");
  sdlExpSet = place;
  bus = (LSHandle *)&ready;
  lsCall = capture;
  lsPayload = message;
  native();
  if (getenv("TEST_MISSING_READER")) {
    int old = nativeLoads;
    start(2.2);
    UNTIL(idle() && nativeLoads == old + 1);
    double at = -1;
    assert(!counts->loads && !networkReads && video_starfish_take_fallback(&at) && at == 2.2);
    video_unload();
    puts("Starfish missing library returns to native playback");
    return 0;
  }
  controls();
  recovery();
  late_release();
  puts("Starfish loader, playback, controls, cancellation, restart and fallback passed");
}
