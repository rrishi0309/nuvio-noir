/* Exercise the native backend with a fake Luna service and clock. No TV or SDK. */
#include "../../src/platform/webos/video_webos.c"
#include <assert.h>

static Uint32 ticks = 1000;
static cJSON *request;
static int seeks, position, plays, mutes;
static int selectedAudio = -1, rejectAudio, audioRequests;
int SDL_GetDesktopDisplayMode(int display, SDL_DisplayMode *mode) {
  (void)display;
  (void)mode;
  return -1;
}
const char *plat_device_name(void) {
  return "LG webOS 4.10";
}
Uint32 SDL_GetTicks(void) {
  return ticks;
}
const char *store_get(const char *key, const char *def) {
  (void)key;
  return def;
}
unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  (void)uri;
  (void)payload;
  (void)cb;
  (void)ud;
  return 0;
}
int plat_luna_send(const char *uri, const char *payload) {
  (void)uri;
  (void)payload;
  return 0;
}
static const char *message(LSMessage *m) {
  return (const char *)m;
}
static bool capture(LSHandle *h, const char *uri, const char *data, LSFilterFunc cb, void *ctx, unsigned long *tok,
                    void *err) {
  (void)h;
  (void)cb;
  (void)ctx;
  (void)tok;
  (void)err;
  cJSON *j = cJSON_ParseWithOpts(data, NULL, 1);
  assert(j);
  if (!strcmp(uri, "luna://com.webos.media/load")) {
    assert(!request);
    request = j;
    return true;
  }
  if (!strcmp(uri, "luna://com.webos.media/play"))
    plays++;
  if (!strcmp(uri, "luna://com.webos.media/selectTrack") && !strcmp(js_str(j, "type", ""), "audio")) {
    audioRequests++;
    if (rejectAudio) {
      cJSON_Delete(j);
      return false;
    }
    selectedAudio = (int)js_num(j, "index", -1);
  }
  if (!strcmp(uri, "luna://com.webos.media/setVolume") && !js_num(j, "volume", -1))
    mutes++;
  if (!strcmp(uri, "luna://com.webos.media/seek")) {
    seeks++;
    position = (int)js_num(j, "position", -1);
  }
  cJSON_Delete(j);
  return true;
}
static void check_load(const char *address, int hls, int startMs) {
  /* Drain the real worker queue synchronously on the ACB path. */
  if (acb) {
    assert(acbHead && acbHead == acbTail && acbHead->kind == ACB_LOAD);
    acb_run(acbHead);
    acb_job_free(acbHead);
    acbHead = acbTail = NULL;
  }
  assert(cJSON_GetArraySize(request) == 3);
  assert(!strcmp(js_str(request, "uri", ""), address));
  assert(!strcmp(js_str(request, "type", ""), "media"));
  const cJSON *payload = js_obj(request, "payload"), *opt = js_obj(payload, "option");
  assert(!strcmp(js_str(payload, "mediaTransportType", ""), hls ? "HLS" : ""));
  assert(!strcmp(js_str(opt, "windowId", ""), acb ? "window_id_dummy" : expWin));
  assert(!strcmp(js_str(opt, "appId", ""), SB_APP_ID));
  assert(js_bool(opt, "useSeekableRanges", 0));
  assert(!js_bool(js_obj(opt, "bufferControl"), "userBufferCtrl", 1));
  const cJSON *tx = js_obj(opt, "transmission");
  assert(startMs ? js_num(js_obj(tx, "playTime"), "start", -1) == startMs : !tx);
  cJSON_Delete(request);
  request = NULL;
}
static int plainCalls, customCalls, refuse;
static int plain_window(long handle, long x, long y, long w, long h, int full, long *task) {
  (void)handle;
  (void)task;
  assert(!full && x == 0 && y == 134 && w == 1920 && h == 812);
  plainCalls++;
  return 1;
}
static int custom_window(long handle, long sx, long sy, long sw, long sh, long x, long y, long w, long h,
                         int full, long *task) {
  (void)handle;
  (void)task;
  assert(sx == 0 && sy == 0 && sw == 3840 && sh == 2160);
  assert(!full && x == 0 && y == 134 && w == 1920 && h == 812);
  customCalls++;
  return !refuse;
}
static void display_modes(void) {
  SDL_DisplayMode hd = { .w = 1280, .h = 720 }, fhd = { .w = 1920, .h = 1080 }, missing = { 0 };
  PlaneSpace legacy = plane_space(NULL, hd, "LG webOS 4.10");
  SDL_Rect d = to_plane(legacy, 0, 135, 1920, 810);
  assert(!legacy.drawable && d.y == 90 && d.w == 1280 && d.h == 540);
  d = to_plane(legacy, 1919, 1079, 1, 1);
  assert(d.x == 1278 && d.y == 718 && d.w == 2 && d.h == 2);
  assert(plane_space(NULL, fhd, "LG webOS 4.4").drawable);
  assert(!plane_space(NULL, missing, "LG webOS 4.9").drawable);
  assert(!plane_space(NULL, missing, NULL).drawable);
  assert(plane_space(NULL, missing, "LG webOS 4.10.1").drawable);
  PlaneSpace forced = plane_space("960x540", fhd, "LG webOS 4.10");
  assert(!forced.drawable && forced.w == 960 && forced.h == 540);
  acbWindow = plain_window;
  acbCustomWindow = custom_window;
  S.w = 3840;
  S.h = 2160;
  unsetenv("SB_PLANE");
  PlaneRect p = plane_rect();
  p.wy = 135;
  p.wh = 810;
  acb_apply_window(session, &p);
  assert(customCalls == 1 && plainCalls == 0);
  refuse = 1;
  acb_apply_window(session, &p);
  assert(customCalls == 2 && plainCalls == 1);
  acbCustomWindow = NULL;
  acb_apply_window(session, &p);
  assert(plainCalls == 2);
  acbWindow = NULL;
  S.w = S.h = 0;
}
static void loads(void) {
  const char *master = "http://127.0.0.1:9000/h/abc/master.m3u8";
  const char *index = "http://127.0.0.1:9000/h/abc/index.m3u8";
  acb = acbStarted = 1;
  video_load_at(master, 65.125);
  check_load(master, 1, 65125);
  video_load(index);
  check_load(index, 0, 0);
  video_load("https://host/live.m3u8");
  check_load("https://host/live.m3u8", 0, 0);
  acb = acbStarted = 0;
  assert(!declare_hls(index) && !declare_hls("https://host/live.m3u8") && declare_hls(master));
  strcpy(expWin, "window-1");
  video_load_at(index, 7 * 86400 + 1);
  check_load(index, 1, 0);
  const char *injected = "https://host/h/master.m3u8?x=\",\"type\":\"other\",\"uri\":\"replaced";
  video_load(injected);
  check_load(injected, 1, 0);
  assert(declare_hls("https://host/live.M3U8#position"));
  assert(declare_hls("http://host/playlist.m3u?channel=1"));
  assert(!declare_hls("https://host/movie.mkv?ref=live.m3u8"));
  assert(!declare_hls("https://host/movie.m3u8.mp4"));
  assert(!declare_hls("file:///test.m3u8"));
  const char *special = "https://host/caf\xc3\xa9\\clip \"title\"\n\t\x01\x1f?x=%22&y=2";
  strcpy(expWin, "quoted\"window");
  video_load_at(special, 3.5);
  check_load(special, 0, 3500);
  char large[sizeof url + 1];
  memset(large, 1, sizeof large);
  large[sizeof url - 1] = 0;
  video_load(large);
  check_load(large, 0, 0);
  large[sizeof url - 1] = 'x';
  large[sizeof url] = 0;
  video_load(large);
  assert(!request && video_state() == VID_ERROR);
  video_load_timed(large, 100);
  assert(!request && video_state() == VID_ERROR);
}
static void event(const char *data) {
  on_event(NULL, (LSMessage *)data, (void *)(uintptr_t)session);
}
static void check_mastering(int peak, int colour) {
  char vd[2048];
  video_data_json(vd, sizeof vd, "test");
  cJSON *root = cJSON_Parse(vd);
  const cJSON *video = js_obj(root, "video"), *sei = js_obj(video, "mediaSei"), *vui = js_obj(video, "mediaVui");
  assert(js_num(sei, "maxDisplayMasteringLuminance", -1) == peak);
  assert(js_num(sei, "displayPrimariesY2", -1) == (peak ? 16000 : 0));
  assert(js_num(vui, "colorPrimaries", -1) == colour);
  assert(js_num(vui, "transferCharacteristics", -1) == (peak ? 16 : 2));
  cJSON_Delete(root);
}
static void mastering(void) {
  video_load("https://host/film.mkv");
  check_load("https://host/film.mkv", 0, 0);
  event("{\"videoInfo\":{\"mediaSei\":{\"maxDisplayMasteringLuminance\":1000}}}");
  check_mastering(0, 2);
  event("{\"videoInfo\":{\"mediaSei\":{\"displayPrimariesX0\":13250,\"displayPrimariesX1\":7500,"
        "\"displayPrimariesX2\":34000,\"displayPrimariesY0\":34500,\"displayPrimariesY1\":3000,"
        "\"displayPrimariesY2\":16000,\"whitePointX\":15635,\"whitePointY\":16450,"
        "\"maxContentLightLevel\":0,\"maxPicAverageLightLevel\":0,\"maxDisplayMasteringLuminance\":1000,"
        "\"minDisplayMasteringLuminance\":1},\"mediaVui\":{\"colorPrimaries\":12}}}");
  check_mastering(0, 2);
  event("{\"videoInfo\":{\"hdrType\":\"HDR10\"}}");
  event("{\"videoInfo\":{\"width\":3840}}");
  check_mastering(1000, 12);
  event("{\"videoInfo\":{\"hdrType\":\"DolbyVision\"}}");
  check_mastering(0, 2);
  event("{\"videoInfo\":{\"hdrType\":\"HDR10\"}}");
  check_mastering(0, 2);
  video_unload();
}
static void media_errors(void) {
  video_load("https://host/live.m3u8");
  check_load("https://host/live.m3u8", 1, 0);
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"live\"}", (void *)(uintptr_t)session);
  event("{\"error\":{\"errorCode\":200,\"errorText\":\"audio\"}}");
  assert(video_audio_unsupported() && video_state() != VID_ERROR);
  event("{\"error\":{\"errorCode\":\"301\",\"errorText\":\"network timeout https://host/private\"}}");
  assert(video_state() == VID_ERROR && video_error_code() == 301);
  assert(!strcmp(video_error(), "301 Network"));
  video_unload();
  video_load("https://host/live.m3u8");
  check_load("https://host/live.m3u8", 1, 0);
  event("{\"errorCode\":\"200bad\",\"errorText\":\"unexpected private detail\"}");
  assert(video_state() == VID_ERROR && video_error_code() == -1 && !strstr(video_error(), "private"));
  video_unload();
}
static void preview_gate(void) {
  int before = plays;
  video_silent_start();
  video_load("https://host/preview");
  check_load("https://host/preview", 0, 0);
  void *gen = (void *)(uintptr_t)session;
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"preview\"}", gen);
  assert(plays == before && !video_silent_ready());
  on_silent(NULL, (LSMessage *)"{}", gen);
  on_silent(NULL, (LSMessage *)"invalid", gen);
  on_silent(NULL, (LSMessage *)"{\"returnValue\":true,\"errorCode\":8}", gen);
  assert(plays == before && mutes == 4 && !video_silent_ready());
  on_silent(NULL, (LSMessage *)"{\"returnValue\":false}", gen);
  assert(plays == before && video_state() == VID_ERROR);
  video_unload();
  video_silent_start();
  video_load("https://host/second");
  check_load("https://host/second", 0, 0);
  void *second = (void *)(uintptr_t)session;
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"second\"}", second);
  on_silent(NULL, (LSMessage *)"{\"returnValue\":true}", gen);
  assert(plays == before && !video_silent_ready());
  on_silent(NULL, (LSMessage *)"{\"returnValue\":true}", second);
  assert(plays == before + 1 && video_silent_ready());
  video_unload();
  video_load("https://host/movie");
  check_load("https://host/movie", 0, 0);
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"movie\"}", (void *)(uintptr_t)session);
  on_silent(NULL, (LSMessage *)"{\"returnValue\":false}", second);
  assert(plays == before + 2 && mutes == 5 && video_silent_ready());
  video_unload();
}
static void switch_languages(void) {
  video_load("https://host/dual");
  check_load("https://host/dual", 0, 0);
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"dual\"}", (void *)(uintptr_t)session);
  event("{\"sourceInfo\":{\"audioTrackInfo\":[{\"language\":\"jpn\",\"codec\":\"EAC3\",\"channels\":6},"
        "{\"language\":\"eng\",\"codec\":\"EAC3\",\"channels\":6}]}}");
  VidTrack list[2], now;
  assert(video_audio_tracks(list, 2) == 2 && !strcmp(list[0].lang, "jpn") && !strcmp(list[1].lang, "eng"));
  assert(video_audio_current() == -1); /* track zero is not a confirmed selection */
  const char *english = "{\"audioInfo\":{\"track\":1,\"codec\":\"EAC3\",\"channels\":6}}";
  const char *japanese = "{\"audioInfo\":{\"track\":0,\"codec\":\"EAC3\",\"channels\":6}}";
  event(english);
  assert(video_audio_current() == 1);
  rejectAudio = 1;
  video_select_audio(list[0].idx);
  assert(video_audio_current() == 1 && video_audio_report(&now) && now.idx == 1);
  rejectAudio = 0;
  video_select_audio(list[0].idx);
  event(english);
  assert(selectedAudio == 0 && !video_audio_report(&now));
  event(japanese);
  assert(video_audio_report(&now) && now.idx == 0);
  video_select_audio(list[1].idx);
  assert(selectedAudio == 1 && !video_audio_report(&now));
  video_select_audio(list[0].idx);
  assert(selectedAudio == 0 && !video_audio_report(&now));
  event(japanese);
  assert(video_audio_report(&now) && now.idx == 0);
  video_select_audio(list[1].idx);
  event(english);
  assert(selectedAudio == 1 && video_audio_report(&now) && now.idx == 1);
  video_unload();
}
static const char *change_output_during_event(LSMessage *m) {
  video_audio_output_changed();
  return message(m);
}
static void audio_diagnostics(void) {
  video_load("https://host/surround");
  check_load("https://host/surround", 0, 0);
  void *gen = (void *)(uintptr_t)session;
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"PRIVATE_AUDIO\"}", gen);
  assert(video_select_audio(0));
  fprintf(stderr, "[test] audio reports\n");
  event("{\"audioInfo\":{\"track\":0,\"codec\":\"PRIVATE_AUDIO\\nurl\",\"immersive\":\"PRIVATE_AUDIO\"}}");
  const char *surround = "{\"audioInfo\":{\"track\":0,\"codec\":\"EAC3\",\"channels\":6,\"immersive\":\"none\"}}";
  event(surround);
  event(surround);
  event("{\"audioInfo\":{\"track\":0,\"codec\":\"E-AC-3\",\"immersive\":\"off\"}}");
  event("{\"audioInfo\":{\"track\":0,\"codec\":\"PRIVATE_AUDIO\",\"channels\":0,\"immersive\":\"PRIVATE_AUDIO\"}}");
  event("{\"audioInfo\":{\"track\":0,\"channels\":2.5}}");
  event("{\"audioInfo\":{\"track\":0,\"channels\":99999}}");
  event("{\"audioInfo\":{\"track\":0.5,\"channels\":2}}");
  event("{\"audioInfo\":{\"track\":0}}");
  VidTrack now;
  assert(video_audio_report(&now) && !now.channels && !now.codec[0] && !now.immersive[0]);
  event(surround); /* A partial report must not create a spurious loss and return. */

  event("{\"currentTime\":180000}");
  const char *stereo = "{\"audioInfo\":{\"track\":0,\"channels\":2}}";
  on_event(NULL, (LSMessage *)stereo, (void *)(uintptr_t)(session - 1));
  event("{\"mediaId\":\"old\",\"audioInfo\":{\"track\":0,\"channels\":2}}");
  event("{\"audioInfo\":{\"mediaId\":\"old\",\"track\":0,\"channels\":2}}");
  event("{\"audioInfo\":{\"track\":1,\"channels\":2}}");
  event("{\"audioInfo\":{\"channels\":2}}"); /* no confirmed index */
  event("{\"currentTime\":181000}");
  event(stereo);
  event("{\"audioInfo\":{\"track\":0,\"codec\":\"AAC\"}}");
  event(surround);
  event("{\"audioInfo\":{\"track\":0,\"immersive\":\"Dolby_Atmos_JOC\"}}");
  event("{\"audioInfo\":{\"track\":0,\"immersive\":\"ATMOS\"}}");
  event(surround);

  lsPayload = change_output_during_event;
  event(stereo); /* callback from the previous output */
  lsPayload = message;
  assert(!video_audio_report(&now));
  event("{\"audioInfo\":{\"codec\":\"EAC3\"}}"); /* unindexed after the route change */
  event("{\"audioInfo\":{\"track\":0}}");
  assert(video_select_audio(1));
  event("{\"audioInfo\":{\"track\":1,\"codec\":\"AC-3\"}}");
  fprintf(stderr, "[test] end audio reports\n");
  video_unload();

  /* A rapidly alternating TV report must leave room for other playback events. */
  video_load("https://host/noisy");
  check_load("https://host/noisy", 0, 0);
  fprintf(stderr, "[test] noisy reports\n");
  for (int i = 0; i < 80; i++)
    event(i % 2 ? "{\"audioInfo\":{\"track\":3,\"channels\":6}}" : "{\"audioInfo\":{\"track\":3,\"channels\":2}}");
  assert(video_audio_report(&now) && now.idx == 3 && now.channels == 6);
  event("{\"audioInfo\":{\"track\":4}}"); /* track confirmation still gets through */
  fprintf(stderr, "[test] end noisy reports\n");
  video_unload();
}
static void callbacks(void) {
  video_load("https://host/film");
  check_load("https://host/film", 0, 0);
  void *generation = (void *)(uintptr_t)session;
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"mock\"}", generation);
  event("{\"videoInfo\":{\"width\":3840,\"height\":2160}}");
  assert(video_width() == 3840 && video_height() == 2160);
  event("{\"audioInfo\":{\"track\":1,\"codec\":\"AC3\",\"immersive\":\"none\"}}");
  assert(video_audio_current() == 1);
  event("{\"errorCode\":200,\"errorText\":\"audio\"}");
  assert(video_audio_unsupported() && video_state() != VID_ERROR);
  video_select_audio(2);
  event("{\"audioInfo\":{\"track\":1,\"codec\":\"AC3\",\"immersive\":\"none\"}}");
  assert(!video_audio_unsupported() && video_audio_current() == 2);
  video_seek(5);
  video_seek(8);
  event("{\"currentTime\":1000}");
  video_pump();
  assert(!seeks && video_settling() && video_time() == 8);
  ticks += 350;
  video_pump();
  assert(seeks == 1 && position == 8000 && video_settling());
  event("{\"errorCode\":108,\"errorText\":\"seek Failure\"}");
  ticks += 800;
  video_pump();
  assert(seeks == 2 && position == 8000);
  event("{\"errorCode\":108,\"errorText\":\"seek Failure\"}");
  event("{\"seekDone\":true,\"currentTime\":8200}");
  ticks += 1600;
  video_pump();
  assert(!video_settling() && seeks == 2 && video_reported_time() == 8.2);
  event("{\"errorCode\":500,\"errorText\":\"pipeline is not running\"}");
  video_pump();
  check_load("https://host/film", 0, 0);
  assert(!video_has_media() && !video_settling());
  on_load(NULL, (LSMessage *)"{\"mediaId\":\"replacement\"}", (void *)(uintptr_t)session);
  event("{\"sourceInfo\":{\"audioTrackInfo\":[{},{},{}]}}");
  event("{\"loadCompleted\":true}");
  video_pump();
  assert(video_audio_current() == 2 && seeks == 3 && position == 8200 && video_settling());
  event("{\"errorCode\":500,\"errorText\":\"Network\"}");
  const char *first = video_error();
  event("{\"errorCode\":501,\"errorText\":\"Codec\"}");
  assert(!strcmp(first, "500 Network"));
  assert(!strcmp(video_error(), "500 Network; 501 Codec"));

  video_load_timed_at("http://host/local", 600, 31.5, 1);
  check_load("http://host/local?t=31.500", 0, 0);
  on_event(NULL, (LSMessage *)"{\"currentTime\":9000}", generation);
  assert(video_reported_time() == -1 && video_pause_intent());
  event("{\"currentTime\":500,\"duration\":2000,\"bufferRange\":{\"endTime\":10}}");
  assert(video_reported_time() == 32 && video_duration() == 600 && video_buffered_end() == 41.5);
  video_seek_now(44);
  video_pump();
  check_load("http://host/local?t=44.000", 0, 0);
  assert(video_time() == 44 && video_pause_intent() && !video_settling());
  event("{\"playing\":true,\"bufferingStart\":true}");
  event("{\"bufferingEnd\":true,\"currentTime\":1000}");
  event("{\"currentTime\":1500}");
  ticks += 500;
  assert(video_time() == 46); /* consecutive reports release the hold even with a nonzero time base */
  video_unload();
}
static void reload_audio(void) {
  const char *tracks = "{\"sourceInfo\":{\"audioTrackInfo\":[{},{}]}}";
  enum { EARLY, LATE, MISSING, MANUAL, ALREADY_PLAYING, NEW_SEEK, PROGRESS, EMPTY, REFUSED, CASES };
  for (int scenario = 0; scenario < CASES; scenario++) {
    video_load("https://host/film");
    check_load("https://host/film", 0, 0);
    on_load(NULL, (LSMessage *)"{\"mediaId\":\"original\"}", (void *)(uintptr_t)session);
    assert(video_select_audio(1));
    event("{\"currentTime\":180000,\"errorCode\":500,\"errorText\":\"pipeline is not running\"}");
    video_pump();
    check_load("https://host/film", 0, 0);
    on_load(NULL, (LSMessage *)"{\"mediaId\":\"new\"}", (void *)(uintptr_t)session);
    int before = audioRequests, initial = seeks;
    if (scenario == EARLY)
      event(tracks);
    event("{\"loadCompleted\":true}");
    video_pump();
    assert(seeks == initial + 1 && position == 180000);
    if (scenario == EARLY) {
      assert(audioRequests == before + 1 && selectedAudio == 1);
    } else {
      assert(audioRequests == before);
      event("{\"sourceInfo\":{\"subtitleTrackInfo\":[{}]}}");
      video_pump();
      assert(audioRequests == before);
      if (scenario == MISSING)
        event("{\"sourceInfo\":{\"audioTrackInfo\":[{}]}}"); /* saved track is gone */
      if (scenario == EMPTY)
        event("{\"sourceInfo\":{\"audioTrackInfo\":\"\",\"subtitleTrackInfo\":[{},{}]}}");
      if (scenario == MANUAL)
        assert(video_select_audio(0)); /* a newer choice wins */
      if (scenario == ALREADY_PLAYING)
        event("{\"audioInfo\":{\"track\":1}}"); /* already playing */
      if (scenario == NEW_SEEK)
        video_seek_now(225);
      if (scenario == PROGRESS)
        event("{\"seekDone\":true,\"currentTime\":183000}");
      video_pump();
    }
    rejectAudio = scenario == REFUSED;
    event(tracks);
    video_pump();
    rejectAudio = 0;
    event(tracks);
    video_pump();
    if (scenario == MISSING || scenario == EMPTY || scenario == ALREADY_PLAYING)
      assert(audioRequests == before && seeks == initial + 1);
    else if (scenario == REFUSED)
      assert(audioRequests == before + 1 && seeks == initial + 1);
    else if (scenario == MANUAL)
      assert(audioRequests == before + 1 && selectedAudio == 0 && seeks == initial + 1);
    else {
      assert(audioRequests == before + 1 && selectedAudio == 1);
      assert(seeks == initial + (scenario == EARLY ? 1 : scenario == NEW_SEEK ? 3 : 2));
      assert(position == (scenario == NEW_SEEK ? 225000 : scenario == PROGRESS ? 183000 : 180000));
    }
    video_unload();
  }
}
/* Exercise the UI reads against real callback writes, also suitable for ThreadSanitizer. */
static void *reports(void *unused) {
  (void)unused;
  for (int i = 0; i < 500; i++)
    event("{\"currentTime\":500,\"seekDone\":true,\"videoInfo\":{\"width\":720,\"height\":480},"
          "\"errorCode\":200,\"errorText\":\"audio\"}");
  event("{\"errorCode\":502,\"errorText\":\"Network\"}");
  return NULL;
}
static void concurrent_reads(void) {
  video_load("https://host/test");
  check_load("https://host/test", 0, 0);
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, reports, NULL));
  for (int i = 0; i < 500; i++) {
    video_seek(i);
    assert(video_settling());
    int w = video_width(), h = video_height();
    assert((!w || w == 720) && (!h || h == 480));
    apply_plane();
    if (video_audio_unsupported())
      video_select_audio(0);
    const char *err = video_error();
    assert(!*err || !strcmp(err, "502 Network"));
  }
  assert(!pthread_join(worker, NULL));
  assert(!strcmp(video_error(), "502 Network"));
  video_unload();
}
int main(void) {
  ready = 1;
  bus = (LSHandle *)&ready;
  lsCall = capture;
  lsPayload = message;
  display_modes();
  loads();
  preview_gate();
  callbacks();
  reload_audio();
  switch_languages();
  audio_diagnostics();
  mastering();
  media_errors();
  concurrent_reads();
  puts("webOS video loads and callbacks passed");
  return 0;
}
