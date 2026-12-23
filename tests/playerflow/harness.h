/* The whole player (src/screens/player.c) on a simulated TV: a clock that is stepped, a video that does what the test
   says, add-ons and subtitle servers that answer when told. Everything else in the app answers 0 (stubs.py).
   The tests press keys and run frames, and look at what the player then does. */
#include "../../src/screens/player.c"
#undef NDEBUG
#include <assert.h>

/* ---- the app around it ---- */
float gfx_layout_w = 1920, gfx_layout_h = 1080;
uint32_t ACC = 0xff4080ff, ACC2 = 0xff60a0ff, ACC3 = 0xff80c0ff, ACC_D = 0xff2040a0, ACC_FG = 0xff000000;
Scr SCR;
Screen *app_overlay;
Screen detailScreen, simScreen;
int app_play_auto_pick;
unsigned touch_evt_ms;
void (*app_play_hook)(const Stream *, const char *, const char *, const char *, int);
static double T_now = 1000;
static unsigned T_scope = 1, T_serial = 1;
static int T_away;
double app_now(void) { return T_now; }
Uint32 SDL_GetTicks(void) { return (Uint32)(T_now * 1000); }
int app_away(void) { return T_away; }
unsigned store_scope_serial(void) { return T_scope; }
unsigned store_serial(void) { return T_serial; }
const char *T(const char *en) { return en; }
static const char *deviceName = "LG webOS 10";
const char *plat_device_name(void) { return deviceName; }
void best_fold_label(const char *s, char *out, size_t cap) {
  snprintf(out, cap, "%s", s);
  for (; *out; out++)
    *out = (char)tolower((unsigned char)*out);
}
const char *i18n_lang(void) { return "en"; }
unsigned i18n_gen(void) { return 1; }
const char *T1(const char *en, const char *k, const char *v) {
  static char out[8][512];
  static int turn;
  char *o = out[turn++ % 8], key[32];
  snprintf(key, sizeof key, "{%s}", k);
  const char *at = strstr(en, key);
  if (at)
    snprintf(o, 512, "%.*s%s%s", (int)(at - en), en, v, at + strlen(key));
  else
    snprintf(o, 512, "%s", en);
  return o;
}
static char T_toast[8][512];
static int T_toasts;
void toast(const char *text, int ms, const char *icon) {
  (void)ms;
  (void)icon;
  snprintf(T_toast[T_toasts++ % 8], 512, "%s", text);
}
static const char *last_toast(void) { return T_toasts ? T_toast[(T_toasts - 1) % 8] : ""; }

static struct { char k[48], v[96]; } T_store[32];
static int T_nstore;
static void setting(const char *key, const char *value) {
  int i = 0;
  while (i < T_nstore && strcmp(T_store[i].k, key))
    i++;
  if (i == T_nstore)
    T_nstore++;
  snprintf(T_store[i].k, sizeof T_store[i].k, "%s", key);
  snprintf(T_store[i].v, sizeof T_store[i].v, "%s", value);
  T_serial++;
}
const char *store_get(const char *key, const char *fallback) {
  for (int i = 0; i < T_nstore; i++)
    if (!strcmp(T_store[i].k, key))
      return T_store[i].v;
  return fallback;
}
void store_set(const char *key, const char *value) { setting(key, value); }

float text_width(const char *s, int px, int weight, float tracking) {
  (void)weight;
  return s ? strlen(s) * (px * .52f + tracking) : 0;
}
int text_line_height(int px) { return (int)(px * 1.25f); }
int text_wrap_count(const char *s, float maxW, int maxLines, int px, int weight, float tracking) {
  int n = 1 + (int)(text_width(s, px, weight, tracking) / maxW);
  return n < maxLines ? n : maxLines;
}

static float T_lineX, T_lineW; /* where a subtitle's line starting "Line " was last drawn (centred), and its width */
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t c, float tracking, float maxW, int align) {
  (void)y, (void)c, (void)maxW, (void)align;
  if (s && !strncmp(s, "Line ", 5)) {
    T_lineX = x;
    T_lineW = text_width(s, px, weight, tracking);
  }
  return 0;
}
static float T_nameX; /* where the title's name was last drawn (centred on it) */
int sx_text_wrapped(const char *key, const char *text, float x, float y, float maxW, int maxLines, int px, int weight,
                    uint32_t c, float tracking, int align, float lh) {
  (void)key, (void)y, (void)maxW, (void)maxLines, (void)px, (void)weight, (void)c, (void)tracking, (void)lh;
  (void)text;
  assert(align == ALIGN_CENTER);
  T_nameX = x;
  return 1;
}
const char *sb_bg_mid(const Item *it, char *out, size_t cap) {
  snprintf(out, cap, "%s", it->background);
  return out;
}

/* ---- the video ---- */
static struct {
  char url[SB_URL_MAX];
  int loads, unloads, pictures; /* counts */
  VidState st;
  int live, pauseWanted, dead; /* dead: every load fails at once; mute: nothing ever comes of it */
  int mute, endsAtOnce; /* endsAtOnce: a load past the end, or with no length, ends with nothing shown */
  unsigned gen;
  double loadedAt, wait, pos, dur, seek; /* wait: from the load to its picture */
  int seeks, frozen, text, textSelects;
} V = { .wait = 1, .seek = -1, .text = -1 };
static struct {
  int nTv, nFile, now, picks, refuse, copies; /* now: the TV's track playing; copies: streams made with a file's track */
  int ord, flags, mp4, extraTracks, reported, refused;
  int ready; /* of a stream being made: 0 never, 1 it plays, -1 it fails */
  VidTrack tv[8];
  MkvAudio file[8];
} A;
int video_init(const char *id) { (void)id; return 1; }
void video_load(const char *u) {
  snprintf(V.url, sizeof V.url, "%s", u);
  V.loads++;
  if (A.refused)
    V.dead = strstr(u, "copy.m3u8") != NULL;
  V.gen++;
  V.st = VID_LOADING;
  V.live = V.pauseWanted = V.frozen = 0;
  V.pos = 0;
  A.now = 0;
  V.loadedAt = T_now;
}
void video_load_timed(const char *u, double dur) {
  (void)dur;
  video_load(u);
}
void video_load_timed_at(const char *u, double dur, double at, int paused) {
  (void)dur;
  video_load(u);
  V.pos = at;
  if (paused)
    video_pause();
}
int video_load_at(const char *u, double at) {
  video_load(u);
  V.pos = at;
  return 1;
}
void video_unload(void) {
  if (V.st != VID_IDLE)
    V.unloads++;
  V.st = VID_IDLE;
  V.live = V.pauseWanted = 0;
  V.url[0] = 0;
  V.gen++;
}
void video_play(void) {
  V.pauseWanted = 0;
  if (V.st == VID_PAUSED)
    V.st = V.live ? VID_PLAYING : VID_LOADING;
}
void video_pause(void) { /* (as on webOS: whatever the pipeline's state) */
  V.pauseWanted = 1;
  V.st = VID_PAUSED;
}
void video_seek(double at) {
  V.seeks++;
  V.pos = V.seek = at;
  if (V.st == VID_ENDED && V.live)
    V.st = VID_PLAYING;
}
void video_seek_now(double at) { video_seek(at); }
double video_time(void) { return V.pos; }
double video_reported_time(void) { return V.live ? V.pos : -1; }
double video_duration(void) { return V.live ? V.dur : 0; }
double video_buffered_end(void) { return V.pos; }
VidState video_state(void) { return V.st; }
const char *video_error(void) { return ""; }
int video_live(void) { return V.live; }
int video_has_media(void) { return V.live; }
int video_pause_intent(void) { return V.pauseWanted; }
int video_clock_seen(void) { return V.live; }
unsigned video_load_generation(void) { return V.gen; }
int video_width(void) { return V.live ? 1920 : 0; }
int video_height(void) { return V.live ? 1080 : 0; }
double video_fps(void) { return 25; }
static int T_tvText; /* how many subtitle tracks the TV lists */
int video_text_tracks(VidTrack *out, int max) {
  assert(max >= T_tvText);
  memset(out, 0, (size_t)T_tvText * sizeof *out);
  for (int i = 0; i < T_tvText; i++) {
    out[i].idx = i;
    strcpy(out[i].lang, i ? "fra" : "eng");
  }
  return T_tvText;
}
void video_select_text(int idx) {
  V.text = idx;
  V.textSelects++;
}
static void tv_audio(int i, const char *codec, const char *lang) {
  A.tv[i] = (VidTrack){ .idx = i, .channels = 6 };
  strcpy(A.tv[i].codec, codec);
  strcpy(A.tv[i].lang, lang);
  A.nTv = i + 1;
}
static void file_audio(int i, const char *codec, const char *lang) {
  A.file[i] = (MkvAudio){ .n = i, .num = i + 2, .channels = 6, .def = !i };
  strcpy(A.file[i].codec, codec);
  strcpy(A.file[i].lang, lang);
  A.nFile = i + 1;
}
int video_audio_tracks(VidTrack *out, int max) {
  assert(max >= A.nTv);
  if (!V.live)
    return 0;
  memcpy(out, A.tv, (size_t)A.nTv * sizeof *out);
  return A.nTv;
}
int video_audio_report(VidTrack *out) {
  if (!A.reported || !A.nTv || A.now < 0 || A.now >= A.nTv)
    return 0;
  *out = (VidTrack){ .idx = A.now }; /* channels and codec only in the TV track list */
  snprintf(out->immersive, sizeof out->immersive, "%s", A.reported == 1 ? "none" : "Atmos");
  return 1;
}
int video_audio_current(void) { return A.nTv ? A.now : -1; }
int video_select_audio(int idx) {
  if (A.refuse)
    return 0;
  A.now = idx;
  A.picks++;
  return 1;
}
int mkv_audio_tracks(MkvSession *s, MkvAudio *out, int max) {
  assert(max >= A.nFile);
  memcpy(out, A.file, (size_t)A.nFile * sizeof *out);
  return s ? A.nFile : 0;
}
int mkv_video_codec(MkvSession *s, char *out, int cap) {
  snprintf(out, (size_t)cap, "V_MPEGH/ISO/HEVC");
  return s != NULL;
}
int hls_conv_available(void) { return 1; }
void hls_conv_start(const char *url, int ord, int flags) {
  (void)url;
  A.ord = ord;
  A.flags = flags;
  A.copies++;
}
int hls_conv_poll(char *url, size_t cap, char *why, size_t whyCap, HlsConvInfo *info) {
  memset(info, 0, sizeof *info);
  info->indexed = 1;
  info->dur = V.dur;
  info->audioTracks = (A.mp4 ? A.nTv : A.nFile) + A.extraTracks;
  if (A.mp4) {
    info->inCh = info->outCh = 6;
    strcpy(info->acodec, "eac3");
  }
  info->copiedAudio = !!(A.flags & HC_COPYAUDIO);
  if (A.ord >= 0 && A.ord < A.nFile) {
    info->inCh = info->outCh = A.file[A.ord].channels;
    snprintf(info->acodec, sizeof info->acodec, "%s", A.file[A.ord].codec);
  }
  snprintf(why, whyCap, "%s", A.ready < 0 ? "made to fail" : "");
  if (A.ready > 0)
    snprintf(url, cap, "http://127.0.0.1/copy.m3u8");
  return A.ready;
}
static int T_savedAudio;
void seriesprefs_audio(SeriesPrefs *p, const char *lang, int role) {
  (void)p, (void)lang, (void)role;
  T_savedAudio++;
}
void video_pump(void) {
  if (V.st != VID_LOADING && V.st != VID_PLAYING)
    return;
  if (V.st == VID_LOADING && V.dead) {
    V.st = VID_ERROR;
    return;
  }
  if (V.st == VID_LOADING && V.endsAtOnce && V.pos >= V.dur && T_now - V.loadedAt >= V.wait) {
    V.st = VID_ENDED;
    return;
  }
  if (V.st == VID_LOADING && !V.mute && T_now - V.loadedAt >= V.wait) {
    V.st = VID_PLAYING;
    V.live = 1;
    V.pictures++;
  }
}
void video_dolby_report(VidDolbyReport *out) {
  *out = (VidDolbyReport){ .declared = "unavailable", .evidence = "none", .sourceAt = -1, .audioAt = -1 };
}
void video_codec(char *out, int cap) { snprintf(out, (size_t)cap, "HEVC"); }
int video_hdr(char *out, int cap) {
  snprintf(out, (size_t)cap, "none");
  return 1;
}
int video_take_load_error(unsigned *gen, char *txt, int cap) {
  *gen = V.gen;
  if (cap > 0)
    txt[0] = 0;
  return V.st == VID_ERROR ? -1 : 0;
}

HlsConvStats hls_conv_stats(void) { return (HlsConvStats){ 0 }; }

/* ---- the add-ons' streams (core/best.h) ---- */
static struct {
  BestDoneCb done;
  void *ud;
  unsigned tok;
  int asked, cancelled;
  char vid[80], skipped[24][64];
  int nskipped;
} B;
static const TvCaps T_caps = { .maxRes = 2160 };
const TvCaps *best_caps(void) { return &T_caps; }
int best_learned(const char *key) { return (void)key, -1; } /* the TV has shown nothing either way */
void best_stream_format(const Stream *s, StreamFormat *out) {
  (void)s;
  memset(out, 0, sizeof *out);
  out->res = "1080p";
  out->source = "WEB";
  out->codec = "HEVC";
}
static const SoundPath T_path;
const SoundPath *best_sound_path(void) { return &T_path; }
static char T_pri[4], T_fb[4]; /* the languages wanted; none set: English */
void audiolang_for(const char *type, const char *id, char pri[4], char fb[4]) {
  (void)type;
  (void)id;
  snprintf(pri, 4, "%s", T_pri[0] ? T_pri : "eng");
  snprintf(fb, 4, "%s", T_fb);
}
unsigned best_choose_preferred(const char *type, const char *vid, int durMin, BestStatusCb status, BestDoneCb done,
                               void *ud, int (*prefer)(const Stream *s)) {
  (void)type;
  (void)durMin;
  (void)status;
  (void)prefer;
  snprintf(B.vid, sizeof B.vid, "%s", vid);
  B.done = done;
  B.ud = ud;
  B.asked++;
  return ++B.tok;
}
unsigned best_choose(const char *type, const char *vid, int durMin, BestStatusCb status, BestDoneCb done, void *ud) {
  return best_choose_preferred(type, vid, durMin, status, done, ud, NULL);
}
void best_choose_cancel(unsigned tok) {
  if (tok == B.tok && B.done) {
    B.done = NULL;
    B.cancelled++;
  }
}
void best_skip(const char *url) { snprintf(B.skipped[B.nskipped++ % 24], 64, "%s", url); }
void best_unskip(const char *url) {
  for (int i = 0; i < 24; i++)
    if (!strcmp(B.skipped[i], url))
      B.skipped[i][0] = 0;
}
int best_was_skipped(const Stream *s) {
  for (int i = 0; i < 24; i++)
    if (!strcmp(B.skipped[i], s->url))
      return 1;
  return 0;
}
static Stream link_of(const char *url) {
  static Stream s;
  memset(&s, 0, sizeof s);
  snprintf(s.url, sizeof s.url, "%s", url);
  snprintf(s.name, sizeof s.name, "Link");
  return s;
}
static void answer(const char *url) { /* the add-ons' answer to the last question; NULL: nothing */
  BestDoneCb done = B.done;
  B.done = NULL;
  assert(done);
  if (!url) {
    done(NULL, NULL, B.ud);
    return;
  }
  Stream s = link_of(url);
  BestRate r = { .s = &s };
  done(&s, &r, B.ud);
}
static char T_recent[128]; /* the other link in the list just loaded */
int streams_live_alternative(const char *id, const char *vid, const char *failed, Stream *out) {
  (void)id;
  (void)vid;
  (void)failed;
  if (!T_recent[0])
    return 0;
  *out = link_of(T_recent);
  return !best_was_skipped(out);
}
static int T_overlay;
int streams_over_video(void) { return T_overlay; }
void streams_close(int instant) {
  (void)instant;
  T_overlay = 0;
}
static char T_zap[64];
int board_channel_step(const char *id, int dir, Item *out) {
  (void)id;
  (void)dir;
  memset(out, 0, sizeof *out);
  snprintf(out->id, sizeof out->id, "%s", T_zap);
  return T_zap[0] != 0;
}

/* ---- subtitle files (core/subs.h) ---- */
static struct {
  char url[256];
  void (*cb)(int, Cue *, int, void *);
  void *ud;
} subReqs[16];
static int nSubReqs;
void subs_load_as(const char *url, int legacy, void (*cb)(int, Cue *, int, void *), void *ud) {
  (void)legacy;
  assert(nSubReqs < 16);
  snprintf(subReqs[nSubReqs].url, sizeof subReqs->url, "%s", url);
  subReqs[nSubReqs].cb = cb;
  subReqs[nSubReqs++].ud = ud;
}
void subs_load(const char *url, void (*cb)(int, Cue *, int, void *), void *ud) { subs_load_as(url, 0, cb, ud); }
void subs_free(Cue *c, int n) {
  for (int i = 0; i < n; i++)
    free(c[i].t);
  free(c);
}
static int T_prefs; /* what a series remembers was changed this many times */
void seriesprefs_sub(SeriesPrefs *p, int kind, const char *lang, int flags, const char *provider) {
  (void)p, (void)kind, (void)lang, (void)flags, (void)provider;
  T_prefs++;
}
/* the library: one title's saved place */
static cJSON *T_lib;
static int T_watched;
cJSON *lib_get(const char *id) { return T_lib && !strcmp(js_str(T_lib, "_id", ""), id) ? T_lib : NULL; }
cJSON *lib_new_item(const Item *it) {
  (void)it;
  return NULL;
}
void lib_set_movie_watched(cJSON *l, int on) {
  (void)l;
  T_watched += on;
}
static void saved_at(const char *id, double at, double length) {
  char b[256];
  snprintf(b, sizeof b, "{\"_id\":\"%s\",\"state\":{\"video_id\":\"%s\",\"timeOffset\":%.0f,\"duration\":%.0f}}", id, id,
           at * 1000, length * 1000);
  cJSON_Delete(T_lib);
  T_lib = cJSON_Parse(b);
}
/* request i is answered: n lines, each saying text */
static void sub_answer(int i, int status, int n, const char *text) {
  Cue *c = n ? calloc((size_t)n, sizeof *c) : NULL;
  for (int k = 0; k < n; k++)
    c[k] = (Cue){ k * 10, k * 10 + 9, strdup(text) };
  subReqs[i].cb(status, c, n, subReqs[i].ud);
}

static void (*T_trCb)(Cue *, int, void *);
static void *T_trUd;
unsigned trailer_sub_load(const TrailerSub *t, void (*cb)(Cue *, int, void *), void *ud) {
  assert(t->url[0]);
  T_trCb = cb;
  T_trUd = ud;
  return 1;
}

/* ---- the reader of the file's own tracks (core/mkvsubs.h) ---- */
static struct {
  int on, state, status[8], a, b; /* a, b: the tracks it was told to read */
} M;
MkvSession *mkv_open_index(const char *url, double at, int p2p, int index) {
  (void)url, (void)at, (void)p2p, (void)index;
  return M.on ? (MkvSession *)&M : NULL;
}
int mkv_state(MkvSession *s) { return s ? M.state : MKV_FALLBACK; }
int mkv_listed(MkvSession *s) { return s != NULL && !A.mp4; }
int mkv_file_kind(MkvSession *s) { return A.mp4 ? MKV_FILE_MP4 : s ? MKV_FILE_MATROSKA : MKV_FILE_UNKNOWN; }
int mkv_tracks(MkvSession *s, MkvTrack *out, int max) {
  static const char *const lang[] = { "eng", "fra", "deu" };
  assert(s && max >= 3);
  memset(out, 0, 3 * sizeof *out);
  for (int i = 0; i < 3; i++) {
    out[i].n = i;
    out[i].text = 1;
    strcpy(out[i].lang, lang[i]);
    strcpy(out[i].codec, "S_TEXT/UTF8");
  }
  return 3;
}
int mkv_track_status(MkvSession *s, int n, double t) {
  (void)t;
  return s && n >= 0 ? M.status[n] : -1;
}
void mkv_select_pair(MkvSession *s, int n, int second) {
  assert(s);
  M.a = n;
  M.b = second;
}
void mkv_select(MkvSession *s, int n) { mkv_select_pair(s, n, -1); }
int mkv_dovi(MkvSession *s, int *el) {
  (void)s;
  if (el)
    *el = 0;
  return 0;
}
const char *mkv_error(MkvSession *s) { return s ? "" : "none"; }

/* ---- running it ---- */
static void frames(double sec) {
  for (double end = T_now + sec; T_now < end;) {
    T_now += 1 / 30.;
    if (V.st == VID_PLAYING && V.live && !V.frozen)
      V.pos += 1 / 30.;
    if (V.st == VID_PLAYING && V.live && V.dur > 0 && V.pos >= V.dur) {
      V.pos = V.dur;
      V.st = VID_ENDED;
    }
    player_tick(1 / 30.f);
    player_draw();
  }
}
static void press(int key) {
  T_now += 1; /* (never a double press) */
  player_key(key, 1);
  player_key(key, 0);
}
static void fresh(void) {
  player_profile_locked();
  memset(&B, 0, sizeof B);
  memset(&V, 0, sizeof V);
  memset(&M, 0, sizeof M);
  memset(&A, 0, sizeof A);
  deviceName = "LG webOS 10";
  T_pri[0] = T_fb[0] = T_savedAudio = 0;
  M.state = MKV_HARVESTING;
  M.a = M.b = -1;
  V.wait = 1;
  V.seek = V.text = -1;
  T_overlay = T_away = nSubReqs = T_toasts = T_nstore = T_tvText = T_prefs = 0;
  T_recent[0] = T_zap[0] = 0;
  T_watched = 0;
  cJSON_Delete(T_lib);
  T_lib = NULL;
  T_scope = 1;
  T_now += 100;
}
