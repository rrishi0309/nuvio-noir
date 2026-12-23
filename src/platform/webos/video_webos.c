/* webOS: the TV's own media pipeline (com.webos.media over luna-service2), the picture on the
   video plane under the app's transparent window. The libraries are opened at run time, so the
   binary has no hard dependency on them and the same build runs on every webOS version:
   webOS 3/4 bind the plane through libAcbAPI, webOS 5+ through SDL's exported window.

   What the pipeline needs, measured on the TVs (not in any public document):
   - load with windowId "window_id_dummy" on the ACB path (an empty id allocates a pipeline that never
     fetches), then notifyForeground, subscribe, and a plain play once the load answers;
   - the ACB told about each new media in steps from its own thread with pauses (every AcbAPI call is
     answered over the bus; sent back to back the video data arrives before the registration and the
     plane stays black with sound), with connectDass and setMediaVideoData (its JSON must carry the
     mediaId as "context" and the stream's real size/rate from videoInfo);
   - AcbAPI_initialize needs a real callback: the first ACB event jumps to it;
   - the plane's rectangle must stay inside the screen (a larger one blanks it): zoom is a source crop;
   - the exported window uses drawable pixels. Older ACB sets may use a separate 1280x720 video space
     even on a 1920x1080 surface. Background trailers still take the whole screen on ACB;
   - "com.webos.pipeline.<id> is not running" (seen about a minute after some seeks) means the
     pipeline died: the same source is loaded again at the same moment with the same tracks;
   - errorCode 200 is "Audio Codec Not Supported": the picture goes on;
   - the TV's screen saver does not count the GL-composed video as video: its request is answered
     "no" while a film plays. */
#include "core/video.h"
#include "starfish.h"
#if SB_STARFISH
#include "starfish/backend.h"
#endif
#include "core/soundpath.h"
#include "core/store.h"
#include "core/json.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifndef SB_APP_ID
#define SB_APP_ID "io.github.betterstremio.origin"
#endif

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef struct {
  void *pad0;
  int error_code;
  char *message;
  const char *file;
  int line;
  const char *func;
  char pad[64];
} LSErrorX;
typedef bool (*LSFilterFunc)(LSHandle *sh, LSMessage *reply, void *ctx);
static bool (*lsRegister)(const char *, LSHandle **, void *);
static bool (*lsAttach)(LSHandle *, void *, void *);
static bool (*lsCall)(LSHandle *, const char *, const char *, LSFilterFunc, void *, unsigned long *, void *);
static bool (*lsErrInit)(void *);
static void (*lsErrFree)(void *);
static const char *(*lsPayload)(LSMessage *);
static void *(*gLoopNew)(void *, int);
static void (*gLoopRun)(void *);
static long (*acbCreate)(void);
static bool (*acbInit)(long, int, const char *, void *);
static bool (*acbSink)(long, int);
static bool (*acbMedia)(long, const char *);
static int (*acbState)(long, int, int, long *);
static int (*acbWindow)(long, long, long, long, long, int, long *);
static int (*acbCustomWindow)(long, long, long, long, long, long, long, long, long, int, long *);
static int (*acbConnect)(long, int, long *);
static int (*acbVideoData)(long, const char *, long *);
static int (*acbAudioData)(long, const char *, long *);
static const char *(*sdlExpCreate)(int);
static SDL_bool (*sdlExpSet)(const char *, SDL_Rect *, SDL_Rect *);
static SDL_bool (*sdlExpCrop)(const char *, SDL_Rect *, SDL_Rect *, SDL_Rect *);

static LSHandle *bus;
static void *loop;
static long acb;
static char expWin[64];
static int ready;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic unsigned session; /* (read without the lock by the main thread and the callbacks) */
enum { DECL_AUTO, DECL_ALWAYS, DECL_NONE, DECL_OMIT };
enum { ATMOS_TV = VID_ATMOS_PACKET + 1, ATMOS_FORCED, ATMOS_DISABLED, ATMOS_OMITTED };
typedef struct {
  int idx, eac3, evidence;
} AudioHint;
typedef struct {
  int idx, channels;
  const char *codec; /* fixed label */
  SoundImmersive immersive;
} AudioLog;
typedef struct {
  int primariesX[3], primariesY[3], whiteX, whiteY;
  int maxLight, maxAverage, peak, minimum;
  int colour, matrix, transfer, fullRange;
} Hdr10Data;
/* shared with the glib thread (under mu) */
static struct {
  char mediaId[64];
  VidState st;
  int live, loaded, ended, error, playing, pausedByUs, audioUnsup;
  int errorCode;
  int loadErr; /* #81: the first failure's errorCode in this session, until video_take_load_error */
  int clockSeen; /* #81: a position report came for this session (kept when buffering clears lastCT) */
  char err[160];
  double pos, dur, bufEnd, fps;
  int timed;
  double offset; /* this session's time base, independent of the next load being prepared */
  int w, h;
  long bits;
  char hdr[24], scan[24], codec[32];
  Hdr10Data hdr10;
  VidTrack aud[64];
  int naud, audioListed, reportIndexed;
  int restoreAud; /* saved index for this load, or -1 once handled */
  int restorePosition;
  VidTrack txt[24];
  int ntxt;
  int curAud, curTxt;
  AudioHint atmosHint;
  uint64_t tvAtmos;
  int declarationMode, audioChanged, audioSelected;
  Uint32 loadedAt;
  VidDolbyReport dolby;
  int hasAudioReport, awaitingAudio;
  unsigned audioRoute;
  int starfish;
#if SB_STARFISH
  int framesReady, framesDropped;
#endif
  VidTrack audioReport;
  AudioLog audioLog;
  int audioLogChanges;
  int bindWanted, died;
  int muteGate, muteOk, silentInFlight, silentFailed, muteTries;
  Uint32 silentSince;
} S;
#if SB_STARFISH
static int starCandidate;
static char *deferredNative;
static Uint32 deferredAt;
static double pendingFallback = -1, fallbackAt = -1;
#endif
static int silentNext; /* the next load plays only once its volume 0 is confirmed (under mu) */
static char url[8192];
static int pauseWanted;
static struct {
  int on;
  char base[4096];
  double off, dur;
} timed; /* video_load_timed: seeks are loads, times offset */
/* the requested plane, in layout units; the crop pair (-1 = none) */
static int winX, winY, winW = 1920, winH = 1080;
static int cropSX = -1, cropSY, cropSW, cropSH, cropDX, cropDY, cropDW, cropDH;
static int fbX, fbY, fbW, fbH, fbOn; /* video_crop_fallback: for the next video_set_crop only */
static _Atomic int noCrop;
static int surfW = 1920, surfH = 1080;
/* Seek debounce and replies share mu with the position they describe. */
static double lastCT = -1; /* last reported clock, as in video_reported_time() */
static int seekWait;
static Uint32 seekWaitAt; /* a seek sent, its seekDone not yet seen */
static double seekTarget = -1;
static Uint32 seekAt;
static int seekRefusedTries;
static Uint32 seekRetryAt;
static struct {
  int on;
  double at;
  int aud, txt, audioSelected;
  AudioHint atmosHint;
  uint64_t tvAtmos;
} resume;
static double loadStart; /* video_load_at: where the next load is asked to begin */

/* A media event can wrap the error fields in an object. Keep code and
   message together and never copy firmware error text into diagnostics. */
static const cJSON *media_error_fields(const cJSON *json) {
  const cJSON *err = js_obj(json, "error");
  return err && cJSON_GetObjectItemCaseSensitive(err, "errorText") ? err : json;
}
static int media_error_code(const cJSON *err, int fallback) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(err, "errorCode");
  if (cJSON_IsNumber(v)) {
    double d = v->valuedouble;
    return d >= INT_MIN && d <= INT_MAX && (int)d == d ? (int)d : fallback;
  }
  const char *s = cJSON_GetStringValue(v);
  if (!s || !*s || strlen(s) > 11)
    return fallback;
  const char *digits = s + (*s == '-');
  if (!*digits || digits[strspn(digits, "0123456789")])
    return fallback;
  long long n = strtoll(s, NULL, 10);
  return n >= INT_MIN && n <= INT_MAX ? (int)n : fallback;
}
static void log_payload(const char *what, const char *p) {
  if (!p)
    return;
  cJSON *json = cJSON_Parse(p);
  double code = js_num(json, "errorCode", 0);
  if (code)
    fprintf(stderr, "[video] error action=%s code=%.0f\n", what, code);
  else if (strcmp(what, "event") && (strcmp(what, "reply") || !js_bool(json, "returnValue", 0)))
    fprintf(stderr, "[video] %s: return=%s\n", what, js_bool(json, "returnValue", 0) ? "true" : "unconfirmed");
  cJSON_Delete(json);
}
static bool log_reply(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  (void)u;
  log_payload("reply", lsPayload(m));
  return true;
}
static int call_uri(const char *uri, const char *payload, LSFilterFunc cb, void *ctx) {
  if (!bus)
    return 0;
  char err[256];
  memset(err, 0, sizeof err);
  if (lsErrInit)
    lsErrInit(err);
  unsigned long tok = 0;
  int ok = lsCall(bus, uri, payload, cb ? cb : log_reply, ctx, &tok, err);
  if (!ok)
    fprintf(stderr, "[video] service call failed (code %d)\n", ((LSErrorX *)err)->error_code);
  if (lsErrFree)
    lsErrFree(err);
  return ok;
}
static int call(const char *method, const char *payload, LSFilterFunc cb, void *ctx) {
  char uri[128];
  snprintf(uri, sizeof uri, "luna://com.webos.media/%s", method);
  return call_uri(uri, payload, cb, ctx);
}
/* the first value of key that is a number ({"currentTime":{"currentTime":8580}}: the outer one is an object) */
static double num_of(const char *p, const char *key) {
  size_t n = strlen(key);
  const char *q = p;
  while ((q = strstr(q, key))) {
    const char *v = q + n;
    while (*v == ' ')
      v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.')
      return atof(v);
    q += n;
  }
  return -1;
}
static double num_in(const char *p, const char *end, const char *key) { /* the same, only inside [p, end] */
  size_t n = strlen(key);
  const char *q = p;
  while ((q = strstr(q, key)) && q <= end) {
    const char *v = q + n;
    while (*v == ' ')
      v++;
    if ((*v >= '0' && *v <= '9') || *v == '-' || *v == '.')
      return atof(v);
    q += n;
  }
  return -1;
}
static void str_in(const char *p, const char *end, const char *key, char *out, size_t cap) {
  out[0] = 0;
  const char *q = strstr(p, key);
  if (!q || (end && q > end))
    return;
  q += strlen(key);
  size_t i = 0;
  while (*q && *q != '"' && i + 1 < cap)
    out[i++] = *q++;
  out[i] = 0;
}
static const char *obj_end(const char *o) {
  int d = 0, inStr = 0;
  for (; *o; o++) {
    if (inStr) {
      if (*o == '\\' && o[1])
        o++;
      else if (*o == '"')
        inStr = 0;
      continue;
    }
    if (*o == '"')
      inStr = 1;
    else if (*o == '{')
      d++;
    else if (*o == '}') {
      if (--d == 0)
        return o;
    }
  }
  return NULL;
}
static SDL_Rect to_surface(int x, int y, int w, int h) {
  SDL_Rect r = { x * surfW / 1920, y * surfH / 1080, w * surfW / 1920, h * surfH / 1080 };
  return r;
}
/* Origin's webOS 3/4 display rule. On some sets ACB reads a 720p rectangle even
   with a 1080p drawable. Later sets use the drawable and expect a source frame. */
typedef struct {
  int w, h, drawable;
} PlaneSpace;
static PlaneSpace plane_space(const char *override, SDL_DisplayMode mode, const char *device) {
  int w, h;
  if (override && sscanf(override, "%dx%d", &w, &h) == 2 && w > 0 && h > 0)
    return (PlaneSpace){ w, h, 0 };
  if (mode.w > 0 && mode.h > 0)
    return (PlaneSpace){ mode.w, mode.h, mode.w >= 1900 };
  int major = 0, minor = 0;
  const char *v = device ? strstr(device, "webOS ") : NULL;
  if (v)
    sscanf(v + 6, "%d.%d", &major, &minor);
  return (PlaneSpace){ 1280, 720, major > 4 || (major == 4 && minor >= 10) };
}
static PlaneSpace acb_space(void) {
  /* Only the UI thread queries SDL. Each worker job keeps its own size. */
  static PlaneSpace space;
  if (!space.w) {
    SDL_DisplayMode mode = { 0 };
    if (SDL_GetDesktopDisplayMode(0, &mode) != 0)
      mode.w = mode.h = 0;
    space = plane_space(getenv("SB_PLANE"), mode, plat_device_name());
    fprintf(stderr, "[video] ACB display %dx%d, using %s coordinates\n", mode.w, mode.h,
            space.drawable ? "drawable" : "video");
  }
  return space.drawable ? (PlaneSpace){ surfW, surfH, 1 } : space;
}
/* Round both edges, then expand to even pixels for ACB scalers. A one-pixel
   crop must still fit inside the screen when both edges round together. */
static void plane_axis(int start, int length, int layout, int limit, int *pos, int *size) {
  int lo = (int)(((int64_t)start * limit + layout / 2) / layout) & ~1;
  int hi = (int)(((int64_t)(start + length) * limit + layout / 2) / layout);
  if ((hi & 1) && hi < limit)
    hi++;
  if (hi <= lo) {
    if (limit - lo >= 2)
      hi = lo + 2;
    else {
      hi = limit;
      lo = limit >= 2 ? limit - 2 : 0;
    }
  }
  *pos = lo;
  *size = hi - lo;
}
static SDL_Rect to_plane(PlaneSpace space, int x, int y, int w, int h) {
  SDL_Rect d;
  plane_axis(x, w, 1920, space.w, &d.x, &d.w);
  plane_axis(y, h, 1080, space.h, &d.y, &d.h);
  return d;
}
static int screensaverHeld(void) {
  return (S.mediaId[0] || S.starfish) && S.playing && !S.pausedByUs && !S.ended && !S.error;
}

/* ---- the video plane on webOS 3/4 ---- */
static void acb_callback(long h, long task, long event, long appState, long playState, int reply) {
  (void)h;
  (void)task;
  fprintf(stderr, "[video] acb event=%ld app=%ld play=%ld reply=%d\n", event, appState, playState, reply);
}
static void video_data_json(char *vd, size_t n, const char *mid) {
  int w, h;
  double rate;
  long bits;
  char hdr[24], scan[24];
  pthread_mutex_lock(&mu);
  w = S.w ? S.w : 1920;
  h = S.h ? S.h : 1080;
  rate = S.fps > 0 ? S.fps : 24;
  bits = S.bits;
  Hdr10Data data = S.hdr10;
  snprintf(hdr, sizeof hdr, "%s", S.hdr[0] ? S.hdr : "none");
  snprintf(scan, sizeof scan, "%s", S.scan);
  pthread_mutex_unlock(&mu);
  if (strcasecmp(hdr, "HDR10") && strcasecmp(hdr, "DolbyVision"))
    snprintf(hdr, sizeof hdr, "none"); /* SDR keeps the values that always played */
  if (strcasecmp(hdr, "HDR10") || !data.peak)
    data = (Hdr10Data){ .colour = 2, .matrix = 2, .transfer = 2 };
  snprintf(
      vd, n,
      "{\"content\":\"movie\",\"context\":\"%s\",\"video\":{\"adaptive\":false,\"bitRate\":%ld,\"data3D\":{\"currentPattern\":\"2d\",\"originalPattern\":\"2d\",\"typeLR\":\"LR\"},"
      "\"frameRate\":%.3f,\"hdrType\":\"%s\",\"height\":%d,\"width\":%d,"
      "\"mediaSei\":{\"displayPrimariesX0\":%d,\"displayPrimariesX1\":%d,\"displayPrimariesX2\":%d,"
      "\"displayPrimariesY0\":%d,\"displayPrimariesY1\":%d,\"displayPrimariesY2\":%d,"
      "\"maxContentLightLevel\":%d,\"maxDisplayMasteringLuminance\":%d,\"maxPicAverageLightLevel\":%d,"
      "\"minDisplayMasteringLuminance\":%d,\"whitePointX\":%d,\"whitePointY\":%d},"
      "\"mediaVui\":{\"colorPrimaries\":%d,\"matrixCoeffs\":%d,\"transferCharacteristics\":%d,\"videoFullRangeFlag\":%s},"
      "\"hfr\":false,\"path\":\"network\",\"pixelAspectRatio\":{\"height\":1,\"width\":1},\"rotation\":\"0\",\"scanType\":\"%s\",\"specificRendering\":\"none\"}}",
      mid, bits > 0 ? bits : 8000000L, rate, hdr, h, w,
      data.primariesX[0], data.primariesX[1], data.primariesX[2],
      data.primariesY[0], data.primariesY[1], data.primariesY[2],
      data.maxLight, data.peak, data.maxAverage, data.minimum, data.whiteX, data.whiteY,
      data.colour, data.matrix, data.transfer, data.fullRange ? "true" : "false",
      strstr(scan, "inter") ? "VIDEO_INTERLACED" : "VIDEO_PROGRESSIVE");
}
static void sleep_ms(int ms) {
  struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
  nanosleep(&t, NULL);
}
/* One worker thread does everything the TV's ACB (webOS 3/4) is asked, in the order it was asked: the play state
   (AcbAPI_setState: 2 playing, 3 paused), the bind of the plane, the window or crop, the unload of the film and
   the load of the next. The calls are answered over the bus and can take a while, so the UI thread only queues
   a job (never waits for the TV), and a state, window, bind or unload can never overlap another.
   The play state matters to the TV's screen saver (com.webos.app.screensaver, checkPIGState): over an app whose
   video "plays" in a window it only masks what lies round the window and leaves it open, so a paused frame stood
   still on an OLED. Told "paused", it covers the whole screen. What is sent is the state as it is when the job
   runs (S.pausedByUs), so a burst of presses is told once. The state is only sent for a bound film: the bind
   ends with this same call and reads the flag then, so a pause or play asked while it runs is not lost.
   Every job carries the session it was asked in and is dropped if that session has ended, and the unload of a
   film is queued behind whatever was asked for it, so the TV is never told about a film already unloaded */
typedef struct {
  int wx, wy, ww, wh, crop, sx, sy, sw, sh, dx, dy, dw, dh;
  PlaneSpace space;
} PlaneRect;
typedef enum { ACB_BIND, ACB_WINDOW, ACB_STATE, ACB_AUDIO, ACB_UNLOAD, ACB_LOAD } AcbKind;
typedef struct AcbJob {
  struct AcbJob *next;
  AcbKind kind;
  unsigned sess;
  PlaneRect plane;
  char mid[64];
  char *payload;
} AcbJob;
static bool on_load(LSHandle *h, LSMessage *m, void *ctx);
static PlaneRect plane_rect(void) { /* the UI thread's rectangle, copied when the job is queued */
  PlaneRect p = { winX,   winY,   winW,   winH,   cropSX >= 0 && acbCustomWindow && !noCrop,
                  cropSX, cropSY, cropSW, cropSH, cropDX,
                  cropDY, cropDW, cropDH, acb_space() };
  return p;
}
static unsigned acbBound; /* the session whose film is bound; the worker's own: a bind starting makes it stale */
/* Returns what acbState returned, or -1 when nothing was sent */
static int acb_tell_state(unsigned sess, int binding) {
  long task = 0;
  int paused, ok, r = -1;
  pthread_mutex_lock(&mu);
  ok = acb && acbState && session == sess && S.mediaId[0] && (binding || acbBound == sess);
  paused = S.pausedByUs;
  pthread_mutex_unlock(&mu);
  if (ok) {
    r = acbState(acb, 1, paused ? 3 : 2, &task);
    if (binding)
      acbBound = sess;
    else
      fprintf(stderr, "[video] the TV told: the film %s (%d)\n", paused ? "is paused" : "plays", r);
  }
  return r;
}
static void acb_wait(unsigned sess, int ms) { /* the bind's pauses, cut short when its session ends */
  while (ms > 0 && session == sess) {
    int s = ms < 25 ? ms : 25;
    sleep_ms(s);
    ms -= s;
  }
}
static void crop_refused(unsigned sess) {
  pthread_mutex_lock(&mu);
  if (session == sess)
    noCrop = 1;
  pthread_mutex_unlock(&mu);
}
static const VidTrack *audio_source_track_locked(int idx) {
  if (!idx && S.naud == 1)
    return &S.aud[0]; /* the pipeline's only audio track is also its default */
  for (int i = 0; i < S.naud; i++)
    if (S.aud[i].idx == idx)
      return &S.aud[i];
  return NULL;
}
static uint64_t audio_track_bit(int idx) {
  /* 0 also represents the pipeline's default track, before a native index is known. */
  return idx >= 0 && idx < 64 ? UINT64_C(1) << idx : 0;
}
static int audio_evidence_locked(void) {
  if (S.declarationMode == DECL_OMIT)
    return ATMOS_OMITTED;
  if (S.declarationMode == DECL_NONE)
    return ATMOS_DISABLED;
  int haveHint = S.atmosHint.idx == S.curAud;
  int haveReport = S.hasAudioReport && ((!S.audioSelected && !haveHint) || S.audioReport.idx == S.curAud);
  int idx = haveReport ? S.audioReport.idx : S.curAud;
  const VidTrack *track = haveReport || S.audioSelected || S.naud == 1 ? audio_source_track_locked(idx) : NULL;
  const char *codec = haveReport && S.audioReport.codec[0] ? S.audioReport.codec : track ? track->codec : "";
  if (!(haveHint ? S.atmosHint.eac3 : sound_codec(codec) == SOUND_EAC3))
    return VID_ATMOS_UNPROVEN;
  if (S.declarationMode == DECL_ALWAYS)
    return ATMOS_FORCED;
  if (haveHint && S.atmosHint.evidence)
    return S.atmosHint.evidence;
  return S.tvAtmos & audio_track_bit(idx) ? ATMOS_TV : VID_ATMOS_UNPROVEN;
}
static void acb_tell_audio(unsigned sess) {
  static const char *const reasons[] = {
    "no DD+ Atmos evidence", "track name",     "source label", "JOC packet",
    "TV audioInfo",          "Always for DD+", "None setting", "Don't send setting"
  };
  char mid[64];
  pthread_mutex_lock(&mu);
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  unsigned route = S.audioRoute;
  int waiting = S.awaitingAudio;
  int evidence = audio_evidence_locked();
  pthread_mutex_unlock(&mu);
  if (session != sess || !mid[0] || waiting)
    return;
  int available = acb && acbAudioData;
  int sent = available && evidence != ATMOS_OMITTED, result = 0;
  const char *value = evidence != VID_ATMOS_UNPROVEN && evidence < ATMOS_DISABLED ? "ATMOS" : "none";
  const char *declared = sent ? value : evidence == ATMOS_OMITTED ? "omitted" : "unavailable";
  if (sent) {
    char ad[160];
    long task = 0;
    snprintf(ad, sizeof ad, "{\"context\":\"%s\",\"audio\":{\"immersive\":\"%s\"}}", mid, value);
    result = acbAudioData(acb, ad, &task);
    fprintf(stderr, "[video] setMediaAudioData %s (%s) rc=%d\n", declared, reasons[evidence], result);
  } else
    fprintf(stderr, "[video] setMediaAudioData %s (%s)\n", declared, reasons[evidence]);
  pthread_mutex_lock(&mu);
  if (session == sess && route == S.audioRoute && !strcmp(mid, S.mediaId)) {
    S.dolby.declared = declared;
    S.dolby.evidence = reasons[evidence];
    S.dolby.hasResult = sent;
    S.dolby.result = result;
  }
  pthread_mutex_unlock(&mu);
}
static void acb_apply_window(unsigned sess, const PlaneRect *p);
static void bind_plane(unsigned mine, const PlaneRect *p) {
  char mid[64];
  pthread_mutex_lock(&mu);
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  pthread_mutex_unlock(&mu);
  long task = 0;
#define ALIVE() (session == mine && acb)
  fprintf(stderr, "[video] bind %s\n", mid);
  if (!ALIVE())
    return;
  fprintf(stderr, "[video] bind mediaId=%d\n", acbMedia(acb, mid));
  acb_wait(mine, 200);
  if (!ALIVE())
    return;
  fprintf(stderr, "[video] bind loaded=%d\n", acbState(acb, 1, 1, &task));
  acb_wait(mine, 200);
  if (!ALIVE())
    return;
  fprintf(stderr, "[video] bind connect=%d\n", acbConnect(acb, 0, &task));
  acb_wait(mine, 200);
  if (!ALIVE())
    return;
  {
    char vd[2048];
    video_data_json(vd, sizeof vd, mid);
    fprintf(stderr, "[video] bind videoData=%d\n", acbVideoData(acb, vd, &task));
    acb_tell_audio(mine);
  }
  acb_wait(mine, 300);
  if (!ALIVE())
    return;
  acb_apply_window(mine, p);
  if (!ALIVE())
    return;
  fprintf(stderr, "[video] bind playing=%d\n", acb_tell_state(mine, 1));
#undef ALIVE
}
static void acb_apply_window(unsigned sess, const PlaneRect *p) {
  long task = 0;
  if (p->crop && !noCrop) {
    SDL_Rect d = to_plane(p->space, p->dx, p->dy, p->dw, p->dh);
    int r = acbCustomWindow(acb, p->sx, p->sy, p->sw, p->sh, d.x, d.y, d.w, d.h,
                            p->dx == 0 && p->dy == 0 && p->dw == 1920 && p->dh == 1080, &task);
    fprintf(stderr, "[video] plane crop %d,%d %dx%d -> %d,%d %dx%d: %d\n", p->sx, p->sy, p->sw, p->sh, d.x, d.y, d.w,
            d.h, r);
    if (r)
      return;
    crop_refused(sess);
  }
  SDL_Rect d = to_plane(p->space, p->wx, p->wy, p->ww, p->wh);
  int full = p->wx == 0 && p->wy == 0 && p->ww == 1920 && p->wh == 1080;
  if (p->space.drawable && acbCustomWindow && !noCrop) {
    pthread_mutex_lock(&mu);
    int w = S.w, h = S.h;
    pthread_mutex_unlock(&mu);
    if (w > 0 && h > 0 && acbCustomWindow(acb, 0, 0, w, h, d.x, d.y, d.w, d.h, full, &task))
      return;
  }
  int r = acbWindow(acb, d.x, d.y, d.w, d.h, full, &task);
  fprintf(stderr, "[video] plane window %d,%d %dx%d: %d\n", d.x, d.y, d.w, d.h, r);
}
static void unload_media(const char *mid) {
  if (!mid[0])
    return;
  char b[128];
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", mid);
  call("unload", b, NULL, NULL);
}
static void load_failed(unsigned sess, const char *why) {
  pthread_mutex_lock(&mu);
  if (session == sess) {
    S.st = VID_ERROR;
    S.error = 1;
    snprintf(S.err, sizeof S.err, "%s", why);
  }
  pthread_mutex_unlock(&mu);
}
static void acb_run(const AcbJob *j) {
  switch (j->kind) {
  case ACB_BIND:
    acbBound = 0;
    if (session == j->sess)
      bind_plane(j->sess, &j->plane);
    break;
  case ACB_WINDOW:
    if (session == j->sess && acb)
      acb_apply_window(j->sess, &j->plane);
    break;
  case ACB_STATE:
    acb_tell_state(j->sess, 0);
    break;
  case ACB_AUDIO:
    if (acbBound == j->sess)
      acb_tell_audio(j->sess);
    break;
  case ACB_UNLOAD:
    unload_media(j->mid);
    break;
  case ACB_LOAD:
    if (session == j->sess && !call("load", j->payload, on_load, (void *)(uintptr_t)j->sess))
      load_failed(j->sess, "no media service");
    break;
  }
}
static pthread_mutex_t acbQMu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t acbQCv = PTHREAD_COND_INITIALIZER;
static AcbJob *acbHead, *acbTail;
static int acbStarted;
static void acb_job_free(AcbJob *j) {
  if (j) {
    free(j->payload);
    free(j);
  }
}
static void *acb_worker(void *u) {
  (void)u;
  for (;;) {
    pthread_mutex_lock(&acbQMu);
    while (!acbHead)
      pthread_cond_wait(&acbQCv, &acbQMu);
    AcbJob *j = acbHead;
    acbHead = j->next;
    if (!acbHead)
      acbTail = NULL;
    pthread_mutex_unlock(&acbQMu);
    acb_run(j);
    acb_job_free(j);
  }
  return NULL;
}
/* 1: queued (the job is the queue's now), 0: not, and the caller still owns it. A state not yet sent covers a new one
   (it reads the flag when it runs); a window not yet sent takes the new rectangle, and so does a bind not yet started,
   which also covers a new bind of its session */
static int acb_enqueue(AcbJob *j) {
  pthread_mutex_lock(&acbQMu);
  if (!acbStarted) {
    pthread_t th;
    if (pthread_create(&th, NULL, acb_worker, NULL)) {
      pthread_mutex_unlock(&acbQMu);
      return 0;
    }
    pthread_detach(th);
    acbStarted = 1;
  }
  int merged = 0;
  for (AcbJob *q = acbHead; q && (j->kind == ACB_STATE || j->kind == ACB_WINDOW || j->kind == ACB_BIND); q = q->next) {
    if (q->sess != j->sess)
      continue;
    if (j->kind == ACB_STATE && q->kind == ACB_STATE)
      merged = 1;
    if (j->kind == ACB_BIND && q->kind == ACB_BIND) {
      q->plane = j->plane;
      merged = 1;
    }
    if (j->kind == ACB_WINDOW && (q->kind == ACB_WINDOW || q->kind == ACB_BIND)) {
      q->plane = j->plane;
      merged |= q->kind == ACB_WINDOW;
    }
  }
  if (merged)
    acb_job_free(j);
  else {
    j->next = NULL;
    if (acbTail)
      acbTail->next = j;
    else
      acbHead = j;
    acbTail = j;
    pthread_cond_signal(&acbQCv);
  }
  pthread_mutex_unlock(&acbQMu);
  return 1;
}
static void acb_queue(AcbKind kind, unsigned sess) {
  AcbJob *j = calloc(1, sizeof *j);
  if (!j)
    return;
  j->kind = kind;
  j->sess = sess;
  if (kind == ACB_BIND || kind == ACB_WINDOW)
    j->plane = plane_rect();
  if (!acb_enqueue(j))
    acb_job_free(j);
}
static void acb_queue_state(unsigned sess) {
  if (acb && acbState)
    acb_queue(ACB_STATE, sess);
}
/* the film goes out behind the calls already asked for it, and the next load behind it (the TV's decoder is free
   by then); with no ACB there is nothing to wait for */
static void media_unload(const char *mid) {
  AcbJob *j = acb ? calloc(1, sizeof *j) : NULL;
  if (j) {
    j->kind = ACB_UNLOAD;
    snprintf(j->mid, sizeof j->mid, "%s", mid);
    if (acb_enqueue(j))
      return;
    acb_job_free(j);
  }
  unload_media(mid);
}
static void media_load(const char *payload, unsigned sess) {
  AcbJob *j = acb ? calloc(1, sizeof *j) : NULL;
  if (j) {
    j->kind = ACB_LOAD;
    j->sess = sess;
    j->payload = strdup(payload);
    if (j->payload && acb_enqueue(j))
      return;
    acb_job_free(j);
  }
  if (!call("load", payload, on_load, (void *)(uintptr_t)sess))
    load_failed(sess, "no media service");
}
static void apply_plane(void) { /* the window or the crop, now (after the bind, or on the "playing" event) */
  if (expWin[0]) {
    pthread_mutex_lock(&mu);
    SDL_Rect org = { 0, 0, S.w > 0 ? S.w : 1920, S.h > 0 ? S.h : 1080 };
    pthread_mutex_unlock(&mu);
    if (cropSX >= 0 && sdlExpCrop) {
      SDL_Rect src = { cropSX, cropSY, cropSW, cropSH }, dst = to_surface(cropDX, cropDY, cropDW, cropDH);
      if (sdlExpCrop(expWin, &org, &src, &dst))
        return;
      noCrop = 1;
      cropSX = -1;
    }
    SDL_Rect dst = to_surface(winX, winY, winW, winH);
    if (sdlExpSet)
      sdlExpSet(expWin, &org,
                &dst); /* the whole frame as the source, never NULL (some TVs drop the Wayland connection) */
    return;
  }
  if (!acb)
    return;
  pthread_mutex_lock(&mu);
  int have = S.mediaId[0] != 0;
  unsigned sess = session;
  pthread_mutex_unlock(&mu);
  if (have)
    acb_queue(ACB_WINDOW, sess);
}

/* ---- the pipeline's events ---- */
static double since_load_locked(void) {
  return (SDL_GetTicks() - S.loadedAt) / 1000.0;
}
static const char *immersive_label(SoundImmersive v) {
  return v == SOUND_IMMERSIVE_ATMOS ? "Atmos" : v == SOUND_IMMERSIVE_NONE ? "none" : "unknown";
}
static const char *hdr_label(const char *raw) {
  static const char *const known[] = { "none", "SDR", "HDR10", "HDR10+", "HLG", "DolbyVision", "Dolby Vision", "DV" };
  for (size_t i = 0; i < sizeof known / sizeof known[0]; i++)
    if (!strcasecmp(raw, known[i]))
      return known[i];
  return "unknown";
}
static void source_immersive_locked(void) {
  int idx = !S.audioSelected && S.atmosHint.idx < 0 && S.hasAudioReport ? S.audioReport.idx : S.curAud;
  const VidTrack *t = audio_source_track_locked(idx);
  const char *raw = t ? t->immersive : "";
  if (strcmp(S.dolby.sourceImmersive, raw)) {
    snprintf(S.dolby.sourceImmersive, sizeof S.dolby.sourceImmersive, "%s", raw);
    S.dolby.sourceAt = since_load_locked();
    fprintf(stderr, "[video] sourceInfo immersive=\"%s\" at %.1f s\n", immersive_label(sound_immersive(raw)),
            S.dolby.sourceAt);
  }
}
static void parse_tracks(const char *p) {
  const char *a = strstr(p, "\"audioTrackInfo\"");
  if (a) {
    int wasAtmos = audio_evidence_locked();
    S.audioListed = 1;
    S.naud = 0;
    const char *o = strchr(a, ':');
    if (o) {
      o++;
      o += strspn(o, " \t\r\n");
      if (*o != '[')
        o = NULL; /* an empty string must not consume the subtitle array */
    }
    while (o && *o && S.naud < (int)(sizeof S.aud / sizeof S.aud[0])) {
      o++;
      while (*o == ' ' || *o == ',' || *o == '\n' || *o == '\t' || *o == '\r')
        o++;
      if (*o != '{')
        break;
      const char *e = obj_end(o);
      if (!e)
        break;
      VidTrack *t = &S.aud[S.naud];
      memset(t, 0, sizeof *t);
      str_in(o, e, "\"language\":\"", t->lang, sizeof t->lang);
      if (!strcmp(t->lang, "(null)"))
        t->lang[0] = 0;
      char codec[16];
      str_in(o, e, "\"codec\":\"", codec, sizeof codec);
      str_in(o, e, "\"immersive\":\"", t->immersive, sizeof t->immersive);
      t->atmos = sound_immersive(t->immersive) == SOUND_IMMERSIVE_ATMOS;
      double ch = num_in(o, e, "\"channels\":");
      snprintf(t->name, sizeof t->name, "%s%s%s", codec,
               ch == 6   ? " 5.1"
               : ch == 8 ? " 7.1"
               : ch == 2 ? " 2.0"
                         : "",
               t->atmos ? " Atmos" : "");
      snprintf(t->codec, sizeof t->codec, "%s", codec);
      t->channels = ch > 0 ? (int)ch : 0;
      t->idx = S.naud;
      S.naud++;
      o = e;
    }
    source_immersive_locked();
    S.audioChanged |= wasAtmos != audio_evidence_locked();
  }
  const char *s = strstr(p, "\"subtitleTrackInfo\"");
  if (s) {
    S.ntxt = 0;
    const char *o = strchr(s, '[');
    while (o && *o && S.ntxt < 24) {
      o++;
      while (*o == ' ' || *o == ',' || *o == '\n')
        o++;
      if (*o != '{')
        break;
      const char *e = obj_end(o);
      if (!e)
        break;
      VidTrack *t = &S.txt[S.ntxt];
      memset(t, 0, sizeof *t);
      str_in(o, e, "\"language\":\"", t->lang, sizeof t->lang);
      if (!strcmp(t->lang, "(null)"))
        t->lang[0] = 0; /* this pipeline never names them: the file's own tracks do (mkvsubs) */
      double tn = num_in(o, e, "\"trackNum\":");
      t->idx = tn >= 0 ? (int)tn : S.ntxt;
      S.ntxt++;
      o = e;
    }
  }
  fprintf(stderr, "[video] tracks: audio %d, subtitles %d\n", S.naud, S.ntxt);
}
/* Some ACB sets stay in SDR without the film's mastering values. As in Origin,
   only use a complete set from videoInfo. Never infer HDR from sourceInfo. */
static int colour_code(const cJSON *vui, const char *key, int fallback) {
  double n = js_num(vui, key, 0);
  return n >= 1 && n <= 255 && n == (int)n ? (int)n : fallback;
}
static void read_hdr10(const cJSON *info) {
  const cJSON *sei = js_obj(info, "mediaSei"), *vui = js_obj(info, "mediaVui");
  if (!sei)
    sei = info;
  if (!vui)
    vui = info;
  Hdr10Data data = { 0 };
  const struct { const char *name; int *out; } fields[] = {
    { "displayPrimariesX0", &data.primariesX[0] }, { "displayPrimariesX1", &data.primariesX[1] },
    { "displayPrimariesX2", &data.primariesX[2] }, { "displayPrimariesY0", &data.primariesY[0] },
    { "displayPrimariesY1", &data.primariesY[1] }, { "displayPrimariesY2", &data.primariesY[2] },
    { "whitePointX", &data.whiteX }, { "whitePointY", &data.whiteY },
    { "maxContentLightLevel", &data.maxLight }, { "maxPicAverageLightLevel", &data.maxAverage },
    { "maxDisplayMasteringLuminance", &data.peak }, { "minDisplayMasteringLuminance", &data.minimum }
  };
  for (size_t i = 0; i < sizeof fields / sizeof *fields; i++) {
    double n = js_num(sei, fields[i].name, -1);
    if (!(n >= 0 && n <= INT_MAX && n == (int)n))
      return;
    *fields[i].out = (int)n;
  }
  if (data.peak > 0) {
    data.colour = colour_code(vui, "colorPrimaries", 9);
    data.matrix = colour_code(vui, "matrixCoeffs", 9);
    data.transfer = colour_code(vui, "transferCharacteristics", 16);
    data.fullRange = js_bool(vui, "videoFullRangeFlag", 0);
    S.hdr10 = data;
  }
}
/* Only videoInfo describes the playing picture. Updates can omit unchanged fields. */
static void parse_video_info(const char *payload) {
  cJSON *j = cJSON_Parse(payload);
  const cJSON *info = cJSON_GetObjectItemCaseSensitive(j, "videoInfo");
  if (cJSON_IsObject(info)) {
    const char *codec = js_str(info, "codec", js_str(info, "codecName", js_str(info, "videoCodec", "")));
    if (*codec)
      snprintf(S.codec, sizeof S.codec, "%s", codec);
    double w = js_num(info, "width", 0), h = js_num(info, "height", 0);
    double fps = js_num(info, "frameRate", 0), bits = js_num(info, "bitRate", 0);
    if (w >= 1 && w <= INT_MAX)
      S.w = (int)w;
    if (h >= 1 && h <= INT_MAX)
      S.h = (int)h;
    if (fps > 0 && fps <= 1000)
      S.fps = fps;
    if (bits >= 1 && bits < (double)LONG_MAX)
      S.bits = (long)bits;
    const char *scan = js_str(info, "scanType", NULL);
    if (scan)
      snprintf(S.scan, sizeof S.scan, "%s", scan);
    const char *hdr = js_str(info, "hdrType", NULL);
    if (hdr && strcmp(S.hdr, hdr)) {
      snprintf(S.hdr, sizeof S.hdr, "%s", hdr);
      fprintf(stderr, "[video] hdrType=\"%s\" at %.1f s\n", hdr_label(S.hdr), since_load_locked());
    }
    if (!S.hdr[0] || !strcasecmp(S.hdr, "HDR10"))
      read_hdr10(info);
    else if (hdr)
      S.hdr10 = (Hdr10Data){ 0 };
    if (S.dolby.firstDolbyAt < 0 && (strcasestr(S.hdr, "dolby") || !strcasecmp(S.hdr, "DV")))
      S.dolby.firstDolbyAt = since_load_locked();
  }
  cJSON_Delete(j);
}
/* LG can send partial updates. Keep the last known fields for diagnostics only:
   a missing field or zero channel count doesn't establish that audio stopped. */
static void log_audio_info_locked(int track, const cJSON *channels, const char *codec, const char *immersive) {
  int first = S.audioLog.idx != track;
  /* Bound extra lines per load without suppressing track confirmations. */
  if (!first && S.audioLogChanges >= 12)
    return;
  AudioLog next = first ? (AudioLog){ .idx = track, .codec = "unknown" } : S.audioLog;
  const char *label = sound_codec_label(codec);
  if (label)
    next.codec = label;
  if (cJSON_IsNumber(channels) && channels->valuedouble == channels->valueint &&
      channels->valueint > 0 && channels->valueint <= 32)
    next.channels = channels->valueint;
  SoundImmersive kind = sound_immersive(immersive);
  if (kind != SOUND_IMMERSIVE_UNKNOWN)
    next.immersive = kind;
  if (!first) {
    if (next.channels == S.audioLog.channels && next.immersive == S.audioLog.immersive &&
        !strcmp(next.codec, S.audioLog.codec))
      return;
    S.audioLogChanges++;
  }
  S.audioLog = next;
  fprintf(stderr, "[sound] LG %s index=%d channels=%d codec=%s immersive=%s position=%.1f\n",
          first ? "report" : "change", next.idx, next.channels, next.codec, immersive_label(next.immersive), lastCT);
}
static void parse_audio_info(const char *payload) {
  cJSON *j = cJSON_Parse(payload);
  const cJSON *a = cJSON_GetObjectItemCaseSensitive(j, "audioInfo");
  if (cJSON_IsObject(a)) {
    int wasAtmos = audio_evidence_locked();
    const cJSON *idx = cJSON_GetObjectItemCaseSensitive(a, "track");
    const cJSON *channels = cJSON_GetObjectItemCaseSensitive(a, "channels");
    const char *codec = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "codec"));
    const char *immersive = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(a, "immersive"));
    int track = cJSON_IsNumber(idx) && idx->valueint >= 0 ? idx->valueint : S.curAud;
    if ((S.audioSelected && track != S.curAud) || strcmp(js_str(a, "mediaId", S.mediaId), S.mediaId)) {
      cJSON_Delete(j);
      return;
    }
    S.audioChanged |= S.awaitingAudio;
    S.awaitingAudio = 0;
    S.reportIndexed = cJSON_IsNumber(idx) && idx->valueint >= 0;
    if (!S.hasAudioReport)
      S.audioLog.idx = -1; /* new load, output or selection, even if the first event has no index */
    if (S.reportIndexed && idx->valuedouble == track)
      log_audio_info_locked(track, channels, codec, immersive);
    S.audioReport = (VidTrack){ .idx = track, .channels = cJSON_IsNumber(channels) ? channels->valueint : 0 };
    snprintf(S.audioReport.codec, sizeof S.audioReport.codec, "%s", codec ? codec : "");
    snprintf(S.audioReport.immersive, sizeof S.audioReport.immersive, "%s", immersive ? immersive : "");
    S.audioReport.atmos = sound_immersive(S.audioReport.immersive) == SOUND_IMMERSIVE_ATMOS;
    S.hasAudioReport = 1;
    if (S.declarationMode == DECL_AUTO && S.audioReport.atmos &&
        (!codec || !*codec || sound_codec(codec) == SOUND_EAC3)) {
      S.tvAtmos |= audio_track_bit(S.audioReport.idx);
    }
    if (strcmp(S.dolby.audioImmersive, S.audioReport.immersive)) {
      snprintf(S.dolby.audioImmersive, sizeof S.dolby.audioImmersive, "%s", S.audioReport.immersive);
      S.dolby.audioAt = since_load_locked();
      fprintf(stderr, "[video] audioInfo immersive=\"%s\" at %.1f s\n",
              immersive_label(sound_immersive(S.dolby.audioImmersive)), S.dolby.audioAt);
    }
    source_immersive_locked();
    S.audioChanged |= wasAtmos != audio_evidence_locked();
  }
  cJSON_Delete(j);
}
static double posAt; /* (s, SDL clock) when S.pos was last set; under mu */
/* the position stands still from a seek or a buffering start until the picture runs again: the TV's own time has moved
   on since (reported twice, differently), with nothing pending and no buffering; under mu */
static int hold;
static double holdAt;
static void hold_on(void) {
  hold = 1;
  lastCT = -1;
  holdAt = SDL_GetTicks() / 1000.0;
}
static double pos_now(void);
static bool on_event(LSHandle *h, LSMessage *m, void *ctx) {
  (void)h;
  pthread_mutex_lock(&mu);
  unsigned route = S.audioRoute;
  pthread_mutex_unlock(&mu);
  const char *p = lsPayload(m);
  if (!p)
    return true;
  if ((unsigned)(uintptr_t)ctx != session)
    return true;
  /* Avoid reparsing the clock and repeating empty acknowledgements.
     Only fixed labels and numeric statuses belong in the shared log. */
  if (strstr(p, "\"errorCode\"") && !strstr(p, "\"errorText\""))
    log_payload("event", p);
  pthread_mutex_lock(&mu);
  if ((unsigned)(uintptr_t)ctx != session) { /* (a new load began since the check above: S is that one's now) */
    pthread_mutex_unlock(&mu);
    return true;
  }
  if (strstr(p, "\"mediaId\"")) {
    cJSON *j = cJSON_Parse(p);
    int stale = !j || strcmp(js_str(j, "mediaId", S.mediaId), S.mediaId) ||
                strcmp(js_str(js_obj(j, "sourceInfo"), "mediaId", S.mediaId), S.mediaId);
    cJSON_Delete(j);
    if (stale) {
      pthread_mutex_unlock(&mu);
      return true;
    }
  }
  if (route == S.audioRoute && strstr(p, "sourceInfo"))
    parse_tracks(p);
  if (route == S.audioRoute && strstr(p, "\"audioInfo\""))
    parse_audio_info(p);
  if (strstr(p, "videoInfo"))
    parse_video_info(p);
  if (strstr(p, "loadCompleted")) {
    fprintf(stderr, "[video] loadCompleted generation=%u\n", (unsigned)(uintptr_t)ctx);
    S.loaded = 1;
    if (acb)
      S.bindWanted = 1;
  }
  if (strstr(p, "bufferRange")) {
    double e = num_of(p, "\"endTime\":");
    if (e >= 0)
      S.bufEnd = e + S.offset;
  }
  if (strstr(p, "bufferingStart")) {
    fprintf(stderr, "[video] bufferingStart generation=%u\n", (unsigned)(uintptr_t)ctx);
    if (S.st == VID_PLAYING || S.st == VID_LOADING)
      S.st = VID_BUFFERING;
    if (!hold) {
      S.pos = pos_now();
      posAt = SDL_GetTicks() / 1000.0;
      hold_on();
    }
  }
  if (strstr(p, "bufferingEnd")) {
    fprintf(stderr, "[video] bufferingEnd generation=%u\n", (unsigned)(uintptr_t)ctx);
    if (S.st == VID_BUFFERING)
      S.st = S.pausedByUs ? VID_PAUSED : VID_PLAYING;
  }
  if (strstr(p, "\"playing\"")) {
    fprintf(stderr, "[video] playing generation=%u\n", (unsigned)(uintptr_t)ctx);
    S.pos = pos_now();
    posAt = SDL_GetTicks() / 1000.0;
    S.playing = 1;
    S.live = 1;
    S.st = VID_PLAYING;
    if (acb || expWin[0])
      S.bindWanted |= 2;
  } /* the plane's rectangle again with the stream running */
  if (strstr(p, "\"paused\"")) {
    fprintf(stderr, "[video] paused generation=%u\n", (unsigned)(uintptr_t)ctx);
    S.pos = pos_now();
    posAt = SDL_GetTicks() / 1000.0;
    S.playing = 0;
    if (S.pausedByUs)
      S.st = VID_PAUSED;
  }
  if (strstr(p, "endOfStream")) {
    fprintf(stderr, "[video] endOfStream generation=%u\n", (unsigned)(uintptr_t)ctx);
    S.playing = 0;
    S.ended = 1;
    S.st = VID_ENDED;
  }
  if (strstr(p, "seekDone")) {
    fprintf(stderr, "[video] seekDone generation=%u\n", (unsigned)(uintptr_t)ctx);
    seekRefusedTries = 0;
    seekRetryAt = 0;
    seekWait = 0;
  }
  if (strstr(p, "\"errorText\"") && !strstr(p, "\"No Error\"")) {
    cJSON *json = cJSON_Parse(p);
    const cJSON *err = media_error_fields(json);
    int code = media_error_code(err, -1);
    const char *txt = js_str(err, "errorText", "");
    if (code)
      fprintf(stderr, "[video] error action=event code=%d fields=%s category=%s\n", code,
              !err ? "invalid" : err == json ? "root" : "nested",
              code == 200 ? "audio" : strcasestr(txt, "is not running") ? "pipeline" :
              strcasestr(txt, "seek") ? "seek" : strcasestr(txt, "codec") ? "codec" :
              strcasestr(txt, "timeout") || strcasestr(txt, "timed out") ? "timeout" :
              strcasestr(txt, "network") ? "network" : strcasestr(txt, "manifest") ? "manifest" :
              strcasestr(txt, "format") ? "format" : "unknown");
    if (code == 200)
      S.audioUnsup = 1; /* the picture goes on without this audio */
    else if (strstr(txt, "is not running"))
      S.died = 1; /* the pipeline died: loaded again by video_pump */
    else if (strstr(txt, "seek Failure") || code == 108 || code == 107) {
      if (seekRefusedTries < 3) {
        seekRefusedTries++;
        seekRetryAt = SDL_GetTicks() + 800u * seekRefusedTries;
      }
    } else if (code != 0) {
      size_t l = S.error ? strlen(S.err) : 0;
      const char *kind = strcasestr(txt, "video codec or format not supported") ||
                                 strcasestr(txt, "unsupported video codec") ||
                                 strcasestr(txt, "video codec not supported")
                             ? "unsupported video codec"
                         : strcasestr(txt, "Network") ? "Network"
                         : strcasestr(txt, "codec") ? "Codec"
                                                    : "";
      if (l < sizeof S.err - 8)
        snprintf(S.err + l, sizeof S.err - l, "%s%d %s", l ? "; " : "", code, kind);
      if (!S.error)
        S.errorCode = S.loadErr = code;
      S.error = 1;
      S.playing = 0;
      S.st = VID_ERROR;
    }
    cJSON_Delete(json);
  }
  {
    double v = num_of(p, "\"currentTime\":");
    int wait =
        seekWait && SDL_GetTicks() - seekWaitAt < 8000; /* (a seek on its way: the old place may still be reported) */
    if (v >= 0 && seekTarget < 0 && !wait) {
      v = v / 1000.0 + S.offset;
      if (hold && S.st != VID_BUFFERING && lastCT >= 0 && v - lastCT > 0.05 && v - lastCT < 2)
        hold = 0; /* the picture runs again (moving on as playback does, not a jump) */
      lastCT = v;
      S.clockSeen = 1;
      S.pos = v;
      posAt = SDL_GetTicks() / 1000.0;
    }
  }
  {
    double v = num_of(p, "\"duration\":");
    if (!S.timed && v > 0)
      S.dur = v / 1000.0;
  }
  pthread_mutex_unlock(&mu);
  return true;
}
static void start_load(int requireMute);
static void media_command_locked(const char *method);
static void silent_ask(unsigned ses, const char *mid);
static void silent_begin_locked(void) {
  if (S.silentInFlight++ == 0)
    S.silentSince = SDL_GetTicks();
}
static int txtPending = -2; /* a subtitle choice made before the pipeline had loaded: sent once it has (-2 none) */
static bool on_load(LSHandle *h, LSMessage *m, void *ctx) {
  (void)h;
  const char *p = lsPayload(m);
  log_payload("load", p);
  char mid[64] = "";
  if (p)
    str_in(p, NULL, "\"mediaId\":\"", mid, sizeof mid);
  unsigned ses = (unsigned)(uintptr_t)ctx;
  if (ses != session) {
    unload_media(mid);
    return true;
  } /* a cancelled load still made a pipeline: free the decoder */
  if (!mid[0]) {
    pthread_mutex_lock(&mu);
    if (ses == session) {
      S.error = 1;
      S.st = VID_ERROR;
      snprintf(S.err, sizeof S.err, "load failed");
    }
    pthread_mutex_unlock(&mu);
    return true;
  }
  pthread_mutex_lock(&mu);
  if (ses != session) {
    pthread_mutex_unlock(&mu);
    unload_media(mid);
    return true;
  }
  snprintf(S.mediaId, sizeof S.mediaId, "%s", mid);
  pthread_mutex_unlock(&mu);
  char b[128];
  snprintf(b, sizeof b, "{\"connectionId\":\"%s\"}", mid);
  call("notifyForeground", b, NULL, NULL);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", mid);
  call("subscribe", b, on_event, ctx);
  pthread_mutex_lock(&mu);
  if (ses != session) {
    pthread_mutex_unlock(&mu);
    return true;
  }
  if (S.muteGate) {
    silent_begin_locked();
    pthread_mutex_unlock(&mu);
    silent_ask(ses, mid); /* play waits for the TV to answer that the volume is 0 (silent_settled) */
    return true;
  }
  media_command_locked(S.pausedByUs ? "pause" : "play");
  pthread_mutex_unlock(&mu); /* serialize the first play/pause with a pause arriving during load */
  return true;
}
/* the value after "key" in a flat JSON message, past the spaces the TV puts around the colon (tvpower sends
   { "returnValue": true, "timestamp": "3164314197", "state": "Active", ... }), or NULL */
static const char *json_val(const char *p, const char *key) {
  size_t n = strlen(key);
  for (const char *k = p ? strstr(p, key) : NULL; k; k = strstr(k + 1, key)) {
    if (k == p || k[-1] != '"' || k[n] != '"')
      continue;
    const char *v = k + n + 1;
    while (*v == ' ' || *v == '\t')
      v++;
    if (*v != ':')
      continue;
    v++;
    while (*v == ' ' || *v == '\t')
      v++;
    return v;
  }
  return NULL;
}
/* the TV asks before its screen saver starts; the answer goes back with the request's own timestamp.
   Until 3.0.1 this matched "state":"Active" with no space and so never answered: the TV went ahead after 3 s */
static int ss_answer(const char *p, char *out, size_t cap) {
  const char *t = json_val(p, "timestamp");
  if (!t)
    return 0; /* the subscription's own replies ("processing": "Request Screen Saver") carry none */
  const char *s = json_val(p, "state"); /* a request with no state is still answered */
  if (s && strncmp(s, "\"Active\"", 8)) {
    log_payload("screen saver request not answered:", p);
    return 0;
  }
  char ts[64];
  int k = 0;
  while (*t && *t != ',' && *t != '}' && k < 63)
    ts[k++] = *t++;
  ts[k] = 0; /* sent back exactly as it came */
  pthread_mutex_lock(&mu);
  int hold = screensaverHeld();
  pthread_mutex_unlock(&mu);
  int n =
      snprintf(out, cap, "{\"clientName\":\"%s\",\"ack\":%s,\"timestamp\":%s}", SB_APP_ID, hold ? "false" : "true", ts);
  if (n < 0 || (size_t)n >= cap)
    return 0; /* a cut answer would be bad JSON */
  fprintf(stderr, "[video] screen saver asked: %s\n", hold ? "held (a film plays)" : "let through");
  return 1;
}
static int failed(const char *p) {
  const char *v = p ? strstr(p, "\"returnValue\"") : NULL;
  if (!v)
    return 0;
  v += 13;
  while (*v == ' ' || *v == ':')
    v++;
  return !strncmp(v, "false", 5);
}
static void silent_settled(unsigned ses, int ok) {
  pthread_mutex_lock(&mu);
  if (ses == session) {
    if (S.silentInFlight > 0)
      S.silentInFlight--;
    if (!ok) {
      S.silentFailed = 1;
      S.error = 1;
      S.st = VID_ERROR;
      snprintf(S.err, sizeof S.err, "volume 0 refused");
    }
    if (ok && !S.error && S.muteGate && !S.muteOk && S.silentInFlight == 0) {
      S.muteOk = 1;
      media_command_locked(S.pausedByUs ? "pause" : "play");
    }
  }
  pthread_mutex_unlock(&mu);
}
static bool on_silent(LSHandle *h, LSMessage *m, void *ctx) {
  (void)h;
  unsigned ses = (unsigned)(uintptr_t)ctx;
  if (ses != session)
    return true;
  const char *p = lsPayload(m);
  log_payload("volume 0", p);
  cJSON *reply = p ? cJSON_Parse(p) : NULL;
  int ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(reply, "returnValue")) && !js_num(reply, "errorCode", 0);
  cJSON_Delete(reply);
  char mid[64] = "";
  int again = 0;
  pthread_mutex_lock(&mu);
  if (ses != session) {
    pthread_mutex_unlock(&mu);
    return true;
  }
  if (!ok) {
    again = ++S.muteTries < 4;
    snprintf(mid, sizeof mid, "%s", S.mediaId);
  } else
    S.muteTries = 0;
  pthread_mutex_unlock(&mu);
  if (again && mid[0]) {
    silent_ask(ses, mid);
    return true;
  }
  silent_settled(ses, ok);
  return true;
}
static void silent_ask(unsigned ses, const char *mid) {
  char b[160];
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":0}", mid);
  if (!call("setVolume", b, on_silent, (void *)(uintptr_t)ses))
    silent_settled(ses, 0);
}
#define SS_RESPONSE "luna://com.webos.service.tvpower/power/responseScreenSaverRequest"
#define SS_REGISTER "luna://com.webos.service.tvpower/power/registerScreenSaverRequest"
/* 1: the media handle may not reach the power service (a developer-mode role lets com.webos.media.client.*
   names talk to com.webos.media only): video_pump asks again through the app's own luna handle */
static _Atomic int ssRefused;
static bool on_screensaver(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  (void)u;
  const char *p = lsPayload(m);
  if (failed(p)) {
    if (!ssRefused) {
      log_payload("screen saver request refused on the media handle:", p);
      ssRefused = 1;
    }
    return true;
  }
  char b[256];
  if (ss_answer(p, b, sizeof b))
    call_uri(SS_RESPONSE, b, NULL, NULL);
  return true;
}
static void on_screensaver_app(const char *p, void *ud) { /* main thread, from plat_luna_pump */
  (void)ud;
  if (failed(p)) {
    log_payload("screen saver request refused:", p);
    return;
  }
  char b[256];
  if (ss_answer(p, b, sizeof b))
    plat_luna_send(SS_RESPONSE, b);
}

static void *loop_thread(void *u) {
  (void)u;
  gLoopRun(loop);
  return NULL;
}
#define SYM(lib, var, name)                     \
  do {                                          \
    *(void **)(&var) = dlsym(lib, name);        \
    if (!var) {                                 \
      fprintf(stderr, "[video] no %s\n", name); \
      return 0;                                 \
    }                                           \
  } while (0)
int video_init(const char *ignored) {
  (void)ignored;
  if (ready)
    return 1;
  void *L = dlopen("libluna-service2.so.3", RTLD_NOW);
  if (!L)
    L = dlopen("libluna-service2.so", RTLD_NOW);
  void *G = dlopen("libglib-2.0.so.0", RTLD_NOW);
  if (!L || !G) {
    fprintf(stderr, "[video] luna/glib not found\n");
    return 0;
  }
  SYM(L, lsRegister, "LSRegister");
  SYM(L, lsAttach, "LSGmainAttach");
  SYM(L, lsCall, "LSCall");
  SYM(L, lsPayload, "LSMessageGetPayload");
  *(void **)(&lsErrInit) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErrFree) = dlsym(L, "LSErrorFree");
  SYM(G, gLoopNew, "g_main_loop_new");
  SYM(G, gLoopRun, "g_main_loop_run");
  void *A = dlopen("libAcbAPI.so.1", RTLD_NOW);
  if (A) {
    SYM(A, acbCreate, "AcbAPI_create");
    SYM(A, acbInit, "AcbAPI_initialize");
    SYM(A, acbSink, "AcbAPI_setSinkType");
    SYM(A, acbMedia, "AcbAPI_setMediaId");
    SYM(A, acbState, "AcbAPI_setState");
    SYM(A, acbWindow, "AcbAPI_setDisplayWindow");
    SYM(A, acbConnect, "AcbAPI_connectDass");
    SYM(A, acbVideoData, "AcbAPI_setMediaVideoData");
    *(void **)(&acbCustomWindow) =
        dlsym(A, "AcbAPI_setCustomDisplayWindow"); /* not on every firmware: then no zoom, never no picture */
    *(void **)(&acbAudioData) = dlsym(A, "AcbAPI_setMediaAudioData"); /* missing on webOS 3.4 */
    acb = acbCreate();
    if (!acb || !acbInit(acb, 0, SB_APP_ID, (void *)acb_callback)) {
      fprintf(stderr, "[video] ACB initialise failed\n");
      acb = 0;
    } /* player type 0 and sink 0: 10/1 sent the picture to the PIP plane */
    else
      acbSink(acb, 0);
  } else { /* webOS 5+: the exported window (dlopen(NULL): the SDL already loaded, not a second copy of it) */
    void *me = dlopen(NULL, RTLD_NOW);
    *(void **)(&sdlExpCreate) = dlsym(me, "SDL_webOSCreateExportedWindow");
    *(void **)(&sdlExpSet) = dlsym(me, "SDL_webOSSetExportedWindow");
    *(void **)(&sdlExpCrop) = dlsym(me, "SDL_webOSExportedSetCropRegion");
    if (sdlExpCreate) {
      const char *id = sdlExpCreate(0);
      if (id && *id)
        snprintf(expWin, sizeof expWin, "%s", id);
    }
    fprintf(stderr, "[video] no libAcbAPI: exported window %s\n", expWin[0] ? expWin : "(none)");
    if (!expWin[0])
      return 0;
  }
  /* the name must match the app's LS2 role (com.webos.media.client.*); after a crash the hub can hold the
     plain name a while: the pid variant */
  char name[192];
  snprintf(name, sizeof name, "com.webos.media.client.%s", SB_APP_ID);
  char err[256];
  memset(err, 0, sizeof err);
  if (lsErrInit)
    lsErrInit(err);
  if (!lsRegister(name, &bus, err)) {
    if (lsErrFree)
      lsErrFree(err);
    memset(err, 0, sizeof err);
    if (lsErrInit)
      lsErrInit(err);
    snprintf(name, sizeof name, "com.webos.media.client.%s.%d", SB_APP_ID, (int)getpid());
    if (!lsRegister(name, &bus, err)) {
      fprintf(stderr, "[video] LSRegister refused (code %d)\n", ((LSErrorX *)err)->error_code);
      if (lsErrFree)
        lsErrFree(err);
      bus = NULL;
      return 0;
    }
  }
  if (lsErrFree)
    lsErrFree(err);
  loop = gLoopNew(NULL, 0);
  memset(err, 0, sizeof err);
  if (lsErrInit)
    lsErrInit(err);
  if (!lsAttach(bus, loop, err)) {
    fprintf(stderr, "[video] attach failed\n");
    if (lsErrFree)
      lsErrFree(err);
    return 0;
  }
  if (lsErrFree)
    lsErrFree(err);
  pthread_t th;
  if (pthread_create(&th, NULL, loop_thread, NULL))
    return 0;
  pthread_detach(th);
  ready = 1;
  {
    char b[160];
    snprintf(b, sizeof b, "{\"subscribe\":true,\"clientName\":\"%s\"}", SB_APP_ID);
    if (!call_uri(SS_REGISTER, b, on_screensaver, NULL))
      ssRefused = 1;
  }
  fprintf(stderr, "[video] ready as %s (%s)\n", name, acb ? "ACB plane" : "exported window");
  return 1;
}
static void stop_session(void) {
#if SB_STARFISH
  sf_stop(session);
  fallbackAt = pendingFallback = -1;
  if (deferredNative)
    cJSON_free(deferredNative);
  deferredNative = NULL;
#endif
  pthread_mutex_lock(&mu);
  char mid[64];
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  session++;
  memset(&S, 0, sizeof S);
  S.st = VID_IDLE;
  S.restoreAud = -1;
  S.curTxt = -1;
  S.atmosHint.idx = -1;
  S.dolby.sourceAt = S.dolby.audioAt = S.dolby.firstDolbyAt = -1;
  lastCT = -1;
  seekTarget = -1;
  seekRefusedTries = 0;
  seekRetryAt = 0;
  seekWait = 0;
  hold = 0;
  pthread_mutex_unlock(&mu);
  if (mid[0])
    media_unload(mid);
}
void video_unload(void) {
#if SB_STARFISH
  starCandidate = 0;
#endif
  pauseWanted = 0;
  resume.on = 0;
  timed.on = 0;
  url[0] = 0;
  stop_session();
}
static int take_silent_next(void) {
  pthread_mutex_lock(&mu);
  int r = silentNext;
  silentNext = 0;
  pthread_mutex_unlock(&mu);
  return r;
}
/* Origin found that exported-window TVs can wait indefinitely for an unlabelled
   live playlist. Older ACB players can reject that hint with 601. Keep Noir's
   converter master playlist exception on both paths. */
static int declare_hls(const char *address) {
  size_t scheme = !strncasecmp(address, "https://", 8) ? 8 : !strncasecmp(address, "http://", 7) ? 7 : 0;
  if (!scheme)
    return 0;
  const char *path = strpbrk(address + scheme, "/?#");
  if (!path || *path != '/')
    return 0;
  size_t n = strcspn(path, "?#");
  int exported = expWin[0] && !acb;
  if (!strncmp(address, "http://127.0.0.1:", 17) && !strncmp(path, "/h/", 3))
    return (n >= 12 && !strncmp(path + n - 12, "/master.m3u8", 12)) ||
           (exported && n >= 11 && !strncmp(path + n - 11, "/index.m3u8", 11));
  return exported && ((n >= 5 && !strncasecmp(path + n - 5, ".m3u8", 5)) ||
                  (n >= 4 && !strncasecmp(path + n - 4, ".m3u", 4)));
}
/* The stream address can contain arbitrary playlist or add-on text. Encode every string and only send a
   complete request, including when JSON escaping expands an address past the size of the URL buffer. */
static char *load_json(void) {
  char *out = NULL;
  cJSON *root = cJSON_CreateObject();
  cJSON *payload = cJSON_AddObjectToObject(root, "payload");
  if (!payload)
    goto done;
  if (declare_hls(url) && !cJSON_AddStringToObject(payload, "mediaTransportType", "HLS"))
    goto done;
  cJSON *opt = cJSON_AddObjectToObject(payload, "option");
  if (!opt)
    goto done;
  if (loadStart > 0 && loadStart <= 7 * 86400.0) {
    cJSON *tx = cJSON_AddObjectToObject(opt, "transmission");
    cJSON *time = cJSON_AddObjectToObject(tx, "playTime");
    if (!time || !cJSON_AddNumberToObject(time, "start", (long)(loadStart * 1000)))
      goto done;
    fprintf(stderr, "[video] load asks to start at %.0f s\n", loadStart);
  }
  if (!cJSON_AddTrueToObject(opt, "useSeekableRanges") || !cJSON_AddStringToObject(opt, "appId", SB_APP_ID))
    goto done;
  cJSON *buffer = cJSON_AddObjectToObject(opt, "bufferControl");
  if (!buffer || !cJSON_AddFalseToObject(buffer, "userBufferCtrl") ||
      !cJSON_AddStringToObject(opt, "windowId", expWin[0] ? expWin : "window_id_dummy") ||
      !cJSON_AddStringToObject(root, "uri", url) || !cJSON_AddStringToObject(root, "type", "media"))
    goto done;
  out = cJSON_PrintUnformatted(root);
done:
  cJSON_Delete(root);
  return out;
}
static void native_load(unsigned mine) {
  char *payload = load_json();
  if (!payload) {
    load_failed(mine, "out of memory");
    return;
  }
#if SB_STARFISH
  /* The previous Starfish decoder can still be returning its resources.
     Keep processing input while it unloads. stop_session cancels this too. */
  if (sf_releasing()) {
    deferredNative = payload;
    deferredAt = SDL_GetTicks();
    return;
  }
#endif
  media_load(payload, mine);
  cJSON_free(payload);
}
static void start_load(int requireMute) {
#if SB_STARFISH
  int candidate = starCandidate;
  starCandidate = 0;
#endif
  if (!ready && !video_init(NULL)) {
    pthread_mutex_lock(&mu);
    S.st = VID_ERROR;
    S.error = 1;
    snprintf(S.err, sizeof S.err, "no media service");
    pthread_mutex_unlock(&mu);
    return;
  }
  stop_session();
  txtPending = -2;
  const char *declaration = store_get("atmosDeclaration", "auto");
  pthread_mutex_lock(&mu);
  S.loadedAt = SDL_GetTicks();
  S.declarationMode = !strcmp(declaration, "omit")     ? DECL_OMIT
                      : !strcmp(declaration, "none")   ? DECL_NONE
                      : !strcmp(declaration, "always") ? DECL_ALWAYS
                                                       : DECL_AUTO;
  if (resume.on) {
    S.atmosHint = resume.atmosHint;
    S.tvAtmos = resume.tvAtmos;
    if (resume.audioSelected)
      S.restoreAud = resume.aud;
    /* An explicit restart sends its position in the load request. A dead
       pipeline instead needs a seek once the replacement has loaded. */
    S.restorePosition = !timed.on && (loadStart > 1 || resume.at > 1);
    if (!timed.on && loadStart > 0)
      S.pos = loadStart;
  }
  S.muteGate = requireMute;
  S.pausedByUs = pauseWanted;
  S.st = pauseWanted ? VID_PAUSED : VID_LOADING;
  S.curTxt = -1;
  if (timed.on) {
    S.timed = 1;
    S.pos = S.offset = timed.off;
    S.dur = timed.dur;
  }
  pthread_mutex_unlock(&mu);
  unsigned mine = session;
  cropSX = -1;
  noCrop = 0;
  if (expWin[0])
    apply_plane(); /* the exported window gets its frame and place before the load */
#if SB_STARFISH
  if (candidate && !timed.on && !requireMute && !resume.on && !acb && expWin[0] && sdlExpSet &&
      !strcmp(store_get("starfishPlayback", STARFISH_PLAYBACK_DEFAULT), "true") &&
      sf_start(mine, url, SB_APP_ID, expWin, loadStart)) {
    pthread_mutex_lock(&mu);
    S.starfish = 1;
    S.pos = loadStart;
    S.framesReady = S.framesDropped = -1;
    pthread_mutex_unlock(&mu);
    return;
  }
#endif
  native_load(mine);
}
#if SB_STARFISH
void video_starfish_candidate(void) {
  starCandidate = 1;
}
int video_starfish_take_fallback(double *at) {
  if (fallbackAt < 0)
    return 0;
  *at = fallbackAt;
  fallbackAt = -1;
  return 1;
}
int video_starfish_active(void) {
  pthread_mutex_lock(&mu);
  int active = S.starfish && S.loaded;
  pthread_mutex_unlock(&mu);
  return active;
}
void video_starfish_frames(int *presented, int *dropped) {
  pthread_mutex_lock(&mu);
  *presented = S.starfish ? S.framesReady : -1;
  *dropped = S.starfish ? S.framesDropped : -1;
  pthread_mutex_unlock(&mu);
}
#endif
void video_buffer_ahead(int secs) { /* (this player buffers on its own) */
  (void)secs;
}
static void address_too_long(void) {
  take_silent_next();
  video_unload();
  load_failed(session, "address too long");
}
void video_load(const char *u) {
  pauseWanted = 0;
  resume.on = 0;
  timed.on = 0;
  if ((size_t)snprintf(url, sizeof url, "%s", u ? u : "") >= sizeof url) {
    address_too_long();
    return;
  }
  start_load(take_silent_next());
}
int video_load_at(const char *u, double sec) {
  loadStart = sec;
  video_load(u);
  loadStart = 0;
  return 1;
}
int video_start_dropped(void) {
  return 0;
}
double video_reported_time(void) {
  pthread_mutex_lock(&mu);
  double t = lastCT;
  pthread_mutex_unlock(&mu);
  return t;
}
void video_load_timed(const char *base, double durSec) {
  video_load_timed_at(base, durSec, 0, 0);
}
void video_load_timed_at(const char *base, double durSec, double start, int paused) {
  if (start < 0)
    start = 0;
  pauseWanted = paused != 0; /* (start_load turns it into the load's state: no play is sent while it holds) */
  resume.on = 0;
  timed.on = 1;
  timed.off = start;
  timed.dur = durSec;
  if ((size_t)snprintf(timed.base, sizeof timed.base, "%s", base) >= sizeof timed.base ||
      (size_t)snprintf(url, sizeof url, "%s?t=%.3f", base, start) >= sizeof url) {
    address_too_long();
    return;
  }
  start_load(take_silent_next());
}
static void remember_audio_locked(int idx, int selected) {
  /* Another reload can interrupt the first one before its track list arrives. */
  resume.aud = S.restoreAud >= 0 ? S.restoreAud : idx;
  resume.audioSelected = S.restoreAud >= 0 || selected;
}
static void remember_restart_locked(void) {
  resume.on = 1;
  resume.at = 0;
  int aud = !S.audioSelected && S.hasAudioReport ? S.audioReport.idx : S.curAud;
  remember_audio_locked(aud, S.audioSelected || aud > 0);
  resume.txt = S.curTxt;
  resume.atmosHint = S.atmosHint;
  resume.tvAtmos = 0;
}
int video_restart_here(double at) {
  if (!url[0] || !isfinite(at) || at < 0 || at > 7 * 86400.0)
    return 0;
  pthread_mutex_lock(&mu);
  if ((!S.mediaId[0] && !(S.starfish && S.loaded)) || S.error || S.ended || (S.dur > 0 && at >= S.dur)) {
    pthread_mutex_unlock(&mu);
    return 0;
  }
  remember_restart_locked();
  int mute = S.muteGate;
  pthread_mutex_unlock(&mu);
  if (timed.on) {
    timed.off = at;
    snprintf(url, sizeof url, "%s?t=%.3f", timed.base, at);
  } else
    loadStart = at;
  start_load(mute);
  loadStart = 0;
  return 1;
}
int video_take_load_error(unsigned *gen, char *txt, int cap) {
  pthread_mutex_lock(&mu);
  int e = S.loadErr ? S.loadErr : S.error ? -1 : 0; /* (-1: failed with no code, a refused load; kept while it lasts) */
  S.loadErr = 0;
  *gen = session;
  if (cap > 0)
    snprintf(txt, (size_t)cap, "%s", S.error ? S.err : "");
  pthread_mutex_unlock(&mu);
  return e;
}
int video_clock_seen(void) {
  pthread_mutex_lock(&mu);
  int c = S.clockSeen;
  pthread_mutex_unlock(&mu);
  return c;
}
int video_pause_intent(void) {
  pthread_mutex_lock(&mu);
  int p = pauseWanted;
  pthread_mutex_unlock(&mu);
  return p;
}
static void media_command_locked(const char *method) {
#if SB_STARFISH
  if (S.starfish) {
    sf_pause(session, S.pausedByUs);
    return;
  }
#endif
  if (S.muteGate && !S.muteOk && !strcmp(method, "play"))
    return;
  char mid[64];
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  if (!mid[0])
    return;
  char b[160];
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\"}", mid);
  call(method, b, NULL, NULL);
}
void video_play(void) {
  pthread_mutex_lock(&mu);
  pauseWanted = 0;
  S.pausedByUs = 0;
  if (S.st == VID_PAUSED)
    S.st = VID_PLAYING;
  media_command_locked("play");
  unsigned sess = session;
  pthread_mutex_unlock(&mu);
  acb_queue_state(sess);
}
/* the stream's own volume (0-100), reached over easeMs (the media service's own ease: no steps of ours) */
int video_has_media(void) {
  pthread_mutex_lock(&mu);
  int h = S.mediaId[0] || (S.starfish && S.loaded);
  pthread_mutex_unlock(&mu);
  return h;
}
void video_silent_start(void) {
  pthread_mutex_lock(&mu);
  silentNext = 1;
  pthread_mutex_unlock(&mu);
}
unsigned video_load_generation(void) {
  return session;
}
int video_silent_ready(void) {
  pthread_mutex_lock(&mu);
  int r = S.silentInFlight == 0 && !S.silentFailed && (!S.muteGate || S.muteOk);
  pthread_mutex_unlock(&mu);
  return r;
}
void video_set_volume(int pct, int easeMs) {
  char mid[64];
  pthread_mutex_lock(&mu);
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  unsigned ses = session;
  pthread_mutex_unlock(&mu);
  if (!mid[0])
    return;
  if (pct < 0)
    pct = 0;
  if (pct > 100)
    pct = 100;
  if (pct == 0 && easeMs <= 0) {
    pthread_mutex_lock(&mu);
    if (ses != session) {
      pthread_mutex_unlock(&mu);
      return;
    }
    silent_begin_locked();
    pthread_mutex_unlock(&mu);
    silent_ask(ses, mid);
    return;
  }
  char b[200];
  if (easeMs > 0)
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d,\"ease\":{\"duration\":%d,\"type\":\"Linear\"}}", mid, pct,
             easeMs);
  else
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"volume\":%d}", mid, pct);
  call("setVolume", b, NULL, NULL);
}
void video_pause(void) {
  pthread_mutex_lock(&mu);
  pauseWanted = 1;
  S.pausedByUs = 1;
  S.st = VID_PAUSED;
  media_command_locked("pause");
  unsigned sess = session;
  pthread_mutex_unlock(&mu);
  acb_queue_state(sess);
}
/* presses add up: the shown position moves at once, the pipeline gets one seek 350 ms after the last (four
   seeks in under a second were followed by a dead pipeline) */
static void schedule_seek(double sec, Uint32 delay) {
  if (sec < 0)
    sec = 0;
  pthread_mutex_lock(&mu);
  S.pos = sec;
  posAt = SDL_GetTicks() / 1000.0;
  hold_on();
  seekTarget = sec;
  seekAt = SDL_GetTicks() + delay;
  seekRetryAt = 0;
  seekRefusedTries = 0;
  pthread_mutex_unlock(&mu);
}
void video_seek(double sec) {
  schedule_seek(sec, 350);
}
void video_seek_now(double sec) {
  schedule_seek(sec, 0);
}
/* Claim the pending seek and arm its wait in one critical section. A clock event between those
   steps would otherwise replace the requested position with the old one. */
static void pump_seek(double sec) {
  pthread_mutex_lock(&mu);
  Uint32 now = SDL_GetTicks();
  if (seekTarget >= 0) {
    if (!SDL_TICKS_PASSED(now, seekAt)) {
      pthread_mutex_unlock(&mu);
      return;
    }
    sec = seekTarget;
    seekTarget = -1;
  } else if (sec < 0) {
    if (!seekRetryAt || !SDL_TICKS_PASSED(now, seekRetryAt)) {
      pthread_mutex_unlock(&mu);
      return;
    }
    sec = pos_now();
    fprintf(stderr, "[video] seek refused: again (%d)\n", seekRefusedTries);
  }
  seekRetryAt = 0;
  if (timed.on) { /* the stream starts again from there, with the tracks it had */
    int txt = S.curTxt, requireMute = S.muteGate;
    remember_audio_locked(S.curAud, S.audioSelected);
    resume.atmosHint = S.atmosHint;
    resume.tvAtmos = S.tvAtmos;
    pthread_mutex_unlock(&mu);
    timed.off = sec;
    snprintf(url, sizeof url, "%s?t=%.3f", timed.base, sec);
    fprintf(stderr, "[video] the stream again from %.0f s\n", sec);
    resume.on = 1;
    resume.at = 0;
    resume.txt = txt;
    start_load(requireMute);
    return;
  }
  if (S.restoreAud >= 0) {
    /* A delayed audio switch can restart decoding before seekDone arrives. */
    S.pos = sec;
    hold_on();
  }
  seekWait = 1;
  seekWaitAt = now;
#if SB_STARFISH
  if (S.starfish) {
    sf_seek(session, sec);
    lastCT = -1;
    pthread_mutex_unlock(&mu);
    return;
  }
#endif
  char mid[64];
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  pthread_mutex_unlock(&mu);
  if (!mid[0])
    return;
  char b[160];
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"position\":%d}", mid, (int)(sec * 1000));
  call("seek", b, NULL, NULL);
}
/* the TV reports the time only now and then (on some sets every few seconds): between reports it runs on with the
   clock while playing, and stands where it was when paused (a paused frame asked again lands on the right second),
   while buffering and from a seek until the picture moves again (a set that reports rarely: let go after 10 s of play)
 */
static double pos_now(void) {
  if (S.starfish)
    return S.pos; /* FRAMEREADY supplies the actual presentation clock. */
  if (hold && S.st == VID_PLAYING && seekTarget < 0 && !seekWait && SDL_GetTicks() / 1000.0 - holdAt > 10) {
    hold = 0;
    posAt = SDL_GetTicks() / 1000.0;
  }
  double p = S.pos;
  if (S.playing && !hold && posAt > 0) {
    p += SDL_GetTicks() / 1000.0 - posAt;
    if (S.dur > 0 && p > S.dur)
      p = S.dur;
  }
  return p;
}
double video_time(void) {
  pthread_mutex_lock(&mu);
  double p = pos_now();
  pthread_mutex_unlock(&mu);
  return p;
}
double video_duration(void) {
  pthread_mutex_lock(&mu);
  double d = S.dur;
  pthread_mutex_unlock(&mu);
  return d;
}
double video_buffered_end(void) {
  pthread_mutex_lock(&mu);
  double b = S.bufEnd;
  pthread_mutex_unlock(&mu);
  return b;
}
VidState video_state(void) {
  pthread_mutex_lock(&mu);
  VidState s = S.silentFailed ? VID_ERROR : S.st;
  pthread_mutex_unlock(&mu);
  return s;
}
const char *video_error(void) {
  static _Thread_local char copy[sizeof S.err];
  pthread_mutex_lock(&mu);
  snprintf(copy, sizeof copy, "%s", S.err);
  pthread_mutex_unlock(&mu);
  return copy;
}
int video_error_code(void) {
  pthread_mutex_lock(&mu);
  int code = S.errorCode;
  pthread_mutex_unlock(&mu);
  return code;
}
int video_live(void) {
  pthread_mutex_lock(&mu);
  int l = S.live;
  pthread_mutex_unlock(&mu);
  return l;
}
int video_set_rate(float rate) {
  (void)rate;
  return 0;
}
int video_rate_supported(void) {
  return 0;
}
int video_settling(void) {
  pthread_mutex_lock(&mu);
  int settling = seekTarget >= 0 || (seekWait && SDL_GetTicks() - seekWaitAt < 8000);
  pthread_mutex_unlock(&mu);
  return settling;
}
int video_width(void) {
  pthread_mutex_lock(&mu);
  int w = S.w;
  pthread_mutex_unlock(&mu);
  return w;
}
int video_height(void) {
  pthread_mutex_lock(&mu);
  int h = S.h;
  pthread_mutex_unlock(&mu);
  return h;
}
float video_frame_rate(void) {
  pthread_mutex_lock(&mu);
  float f = (float)S.fps;
  pthread_mutex_unlock(&mu);
  return f;
} /* (S is cleared on every unload and new load) */
double video_fps(void) {
  pthread_mutex_lock(&mu);
  double f = S.fps;
  pthread_mutex_unlock(&mu);
  return f;
}
int video_hdr(char *out, int cap) {
  pthread_mutex_lock(&mu);
  snprintf(out, (size_t)cap, "%s", S.hdr);
  pthread_mutex_unlock(&mu);
  return out[0] != 0;
}
void video_codec(char *out, int cap) {
  pthread_mutex_lock(&mu);
  snprintf(out, (size_t)cap, "%s", S.codec);
  pthread_mutex_unlock(&mu);
}
int video_audio_unsupported(void) {
  pthread_mutex_lock(&mu);
  int unsupported = S.audioUnsup;
  pthread_mutex_unlock(&mu);
  return unsupported;
}
int video_audio_tracks(VidTrack *out, int max) {
  pthread_mutex_lock(&mu);
  int n = S.naud < max ? S.naud : max;
  memcpy(out, S.aud, n * sizeof *out);
  if (S.hasAudioReport && S.audioReport.immersive[0])
    for (int i = 0; i < n; i++)
      if (out[i].idx == S.audioReport.idx) {
        if (sound_immersive(S.audioReport.immersive) != SOUND_IMMERSIVE_UNKNOWN)
          out[i].atmos = S.audioReport.atmos;
        snprintf(out[i].immersive, sizeof out[i].immersive, "%s", S.audioReport.immersive);
        break;
      }
  pthread_mutex_unlock(&mu);
  return n;
}
int video_audio_report(VidTrack *out) {
  pthread_mutex_lock(&mu);
  /* An audioInfo event for the previous language can still be in flight.
     Never apply its immersive flag to the newly selected track. */
  int has = S.hasAudioReport && (!S.audioSelected || S.audioReport.idx == S.curAud);
  *out = has ? S.audioReport : (VidTrack){ 0 };
  pthread_mutex_unlock(&mu);
  return has;
}
int video_audio_current(void) {
  pthread_mutex_lock(&mu);
  /* A container can start on any track. Until we explicitly select one,
     use LG's actual index when deciding whether a track change is needed. */
  int idx = S.audioSelected ? S.curAud : S.hasAudioReport ? S.audioReport.idx :
            S.naud > 1 && !S.awaitingAudio ? -1 : S.curAud;
  pthread_mutex_unlock(&mu);
  return idx;
}
void video_audio_output_changed(void) {
  pthread_mutex_lock(&mu);
  /* Track choice and the file's own hint survive. The TV must report again
     on the new route before an ACB declaration can be trusted or reissued. */
  if (!S.audioSelected && S.hasAudioReport)
    S.curAud = S.audioReport.idx;
  S.hasAudioReport = S.audioChanged = 0;
  S.audioReport = (VidTrack){ 0 };
  S.tvAtmos = resume.tvAtmos = 0;
  S.audioRoute++;
  S.awaitingAudio = 1;
  for (int i = 0; i < S.naud; i++) {
    VidTrack *t = &S.aud[i];
    t->immersive[0] = 0;
    if (t->atmos) {
      char *suffix = strstr(t->name, " Atmos");
      if (suffix)
        *suffix = 0;
    }
    t->atmos = 0;
  }
  S.dolby = (VidDolbyReport){ .sourceAt = -1, .audioAt = -1, .firstDolbyAt = S.dolby.firstDolbyAt };
  pthread_mutex_unlock(&mu);
}
void video_audio_atmos_hint(int idx, int eac3, int evidence) {
  pthread_mutex_lock(&mu);
  int wasAtmos = audio_evidence_locked();
  S.atmosHint = (AudioHint){ idx, eac3, evidence };
  if (idx >= 0 && idx == S.curAud)
    source_immersive_locked();
  S.audioChanged |= wasAtmos != audio_evidence_locked();
  pthread_mutex_unlock(&mu);
}
void video_dolby_report(VidDolbyReport *out) {
  pthread_mutex_lock(&mu);
  *out = S.dolby;
  snprintf(out->hdr, sizeof out->hdr, "%s", S.hdr);
  if (!out->declared) {
    out->declared = !acb || !acbAudioData ? "unavailable" : "pending";
    out->evidence = !acb || !acbAudioData ? "ACB unavailable" : "waiting for bind";
  }
  pthread_mutex_unlock(&mu);
}
int video_select_audio(int idx) {
  char mid[64];
  pthread_mutex_lock(&mu);
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  if (!mid[0]) {
    int same = S.starfish && S.naud == 1 && idx == 0;
    pthread_mutex_unlock(&mu);
    return same;
  }
  unsigned mine = session;
  unsigned route = S.audioRoute;
  VidTrack report = S.audioReport;
  int previous = S.curAud, wasSelected = S.audioSelected;
  int pending = S.restoreAud;
  S.restoreAud = -1;
  int hadReport = S.hasAudioReport, refused = S.audioUnsup;
  S.audioUnsup = 0;
  S.audioSelected = 1;
  S.audioChanged |= S.curAud != idx;
  if (S.hasAudioReport && S.audioReport.idx != idx)
    S.hasAudioReport = 0; /* A rapid A → B → A switch needs a fresh report for A. */
  S.curAud = idx; /* a pick clears the refusal, even of the same index: the TV reports a track it hides (TrueHD) as the
                     first listed one */
  source_immersive_locked();
  pthread_mutex_unlock(&mu);
  char b[192];
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"audio\",\"index\":%d}", mid, idx);
  int sent = call("selectTrack", b, NULL, NULL);
  fprintf(stderr, "[sound] LG request index=%d sent=%d\n", idx, sent);
  if (!sent) {
    pthread_mutex_lock(&mu);
    if (mine == session && S.curAud == idx) {
      S.curAud = previous;
      S.restoreAud = pending;
      S.audioSelected = wasSelected;
      if (S.audioRoute == route) {
        S.audioReport = report;
        S.hasAudioReport = hadReport;
        S.audioUnsup = refused;
      }
      source_immersive_locked();
    }
    pthread_mutex_unlock(&mu);
  }
  return sent;
}
int video_text_tracks(VidTrack *out, int max) {
  pthread_mutex_lock(&mu);
  int n = S.ntxt < max ? S.ntxt : max;
  memcpy(out, S.txt, n * sizeof *out);
  pthread_mutex_unlock(&mu);
  return n;
}
void video_select_text(int idx) {
  char mid[64];
  pthread_mutex_lock(&mu);
  snprintf(mid, sizeof mid, "%s", S.mediaId);
  S.curTxt = idx;
  int loaded = S.loaded;
  pthread_mutex_unlock(&mu);
  if (!mid[0] || !loaded) {
    txtPending = idx;
    return;
  }
  txtPending = -2;
  char b[192];
  fprintf(stderr, "[video] subtitles: %s%d\n", idx < 0 ? "off" : "track ", idx < 0 ? 0 : idx);
  if (idx < 0) {
    snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":false}", mid);
    call("setSubtitleEnable", b, NULL, NULL);
    return;
  }
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"enable\":true}", mid);
  call("setSubtitleEnable", b, NULL, NULL);
  snprintf(b, sizeof b, "{\"mediaId\":\"%s\",\"type\":\"text\",\"index\":%d}", mid, idx);
  call("selectTrack", b, NULL, NULL);
}
void video_set_surface(int w, int h) {
  if (w > 0 && h > 0) {
    int changed = w != surfW || h != surfH;
    surfW = w;
    surfH = h;
    fprintf(stderr, "[video] plane rectangles in a %dx%d surface\n", w, h);
    if (changed && (expWin[0] || acb))
      apply_plane();
  }
}
static int clamp_to_screen(float x, float y, float w, float h, int *ox, int *oy, int *ow, int *oh) {
  int ix = (int)x, iy = (int)y, iw = (int)w, ih = (int)h;
  if (ix < 0) {
    iw += ix;
    ix = 0;
  }
  if (iy < 0) {
    ih += iy;
    iy = 0;
  }
  if (ix + iw > 1920)
    iw = 1920 - ix;
  if (iy + ih > 1080)
    ih = 1080 - iy; /* inside the screen, always */
  *ox = ix;
  *oy = iy;
  *ow = iw;
  *oh = ih;
  return iw >= 1 && ih >= 1;
}
void video_set_window(float x, float y, float w, float h) {
  int ix, iy, iw, ih;
  if (!clamp_to_screen(x, y, w, h, &ix, &iy, &iw, &ih))
    return;
  if (ix == winX && iy == winY && iw == winW && ih == winH && cropSX < 0)
    return;
  winX = ix;
  winY = iy;
  winW = iw;
  winH = ih;
  cropSX = -1;
  pthread_mutex_lock(&mu);
  int have = S.mediaId[0] != 0;
  pthread_mutex_unlock(&mu);
  if (have || expWin[0])
    apply_plane();
}
int video_partial_plane(void) {
  return expWin[0] != 0;
} /* the ACB path: whole screen only */
void video_crop_fallback(float x, float y, float w, float h) {
  fbOn = clamp_to_screen(x, y, w, h, &fbX, &fbY, &fbW, &fbH);
}
int video_set_crop(int sx, int sy, int sw, int sh, float dx, float dy, float dw, float dh) {
  int useFb = fbOn;
  fbOn = 0;
  if (noCrop || (!acbCustomWindow && !sdlExpCrop)) {
    video_set_window(dx, dy, dw, dh);
    return 0;
  }
  int ix, iy, iw, ih;
  if (!clamp_to_screen(dx, dy, dw, dh, &ix, &iy, &iw, &ih) || sw < 2 || sh < 2)
    return 0;
  if (sx == cropSX && sy == cropSY && sw == cropSW && sh == cropSH && ix == cropDX && iy == cropDY && iw == cropDW &&
      ih == cropDH)
    return 1;
  cropSX = sx;
  cropSY = sy;
  cropSW = sw;
  cropSH = sh;
  cropDX = ix;
  cropDY = iy;
  cropDW = iw;
  cropDH = ih;
  winX = useFb ? fbX : ix;
  winY = useFb ? fbY : iy;
  winW = useFb ? fbW : iw;
  winH = useFb ? fbH : ih;
  pthread_mutex_lock(&mu);
  int have = S.mediaId[0] || S.starfish;
  pthread_mutex_unlock(&mu);
  if (have)
    apply_plane();
  return !noCrop;
}
#if SB_STARFISH
static int pump_starfish(void) {
  if (deferredNative) {
    if (!sf_releasing()) {
      media_load(deferredNative, session);
      if (video_state() != VID_ERROR)
        fallbackAt = pendingFallback;
    } else if (SDL_GetTicks() - deferredAt >= 4500)
      load_failed(session, "Starfish decoder release timeout");
    else
      return 1;
    cJSON_free(deferredNative);
    deferredNative = NULL;
    pendingFallback = -1;
  }
  pthread_mutex_lock(&mu);
  if (!S.starfish) {
    pthread_mutex_unlock(&mu);
    return 0;
  }
  SfStatus r;
  sf_poll(session, &r);
  if (S.atmosHint.evidence > VID_ATMOS_UNPROVEN)
    r.failure = "immersive track hint";
  if (r.failure) {
    double at = seekTarget >= 0 ? seekTarget : S.pos;
    int wasLive = S.live;
    if (wasLive)
      remember_restart_locked();
    S.starfish = S.loaded = 0;
    S.naud = S.w = S.h = S.playing = 0;
    S.dur = S.bufEnd = S.fps = 0;
    S.codec[0] = 0;
    S.st = pauseWanted ? VID_PAUSED : VID_LOADING;
    S.live = S.clockSeen = seekWait = hold = 0;
    seekTarget = lastCT = -1;
    posAt = 0;
    pthread_mutex_unlock(&mu);
    fprintf(stderr, "[starfish] native playback at %.2f s (%s)\n", at, r.failure);
    sf_stop(session);
    loadStart = at;
    if (wasLive)
      start_load(0);
    else
      native_load(session); /* retain the resume-error watch for a declined first load */
    loadStart = 0;
    if (deferredNative)
      pendingFallback = at;
    else if (video_state() != VID_ERROR)
      fallbackAt = at;
    return 1;
  }
  int plane = 0;
  if (!S.loaded && r.loaded) {
    const SfFormat *f = &r.format;
    const char *audio = f->audio == SF_AAC ? "AAC" : f->audio == SF_AC3 ? "AC3" : "EAC3";
    S.loaded = 1;
    S.w = f->width;
    S.h = f->height;
    S.fps = (double)f->fpsNum / f->fpsDen;
    S.dur = f->duration;
    snprintf(S.codec, sizeof S.codec, "%s", f->hevc ? "HEVC" : "H264");
    S.naud = 1;
    S.aud[0] = (VidTrack){ .channels = f->channels };
    snprintf(S.aud[0].name, sizeof S.aud[0].name, "%s", audio);
    snprintf(S.aud[0].codec, sizeof S.aud[0].codec, "%s", audio);
    snprintf(S.aud[0].lang, sizeof S.aud[0].lang, "%s", f->language);
    plane = 1;
  }
  S.framesReady = r.presented;
  S.framesDropped = r.dropped;
  S.bufEnd = r.buffered;
  if (r.time >= 0 && seekTarget < 0) {
    plane |= !S.live;
    S.live = S.clockSeen = 1;
    S.pos = lastCT = r.time;
    hold = seekWait = 0;
  }
  S.ended = r.ended;
  S.playing = S.live && !S.ended && !pauseWanted;
  S.st = S.ended                   ? VID_ENDED
         : pauseWanted             ? VID_PAUSED
         : !S.live                 ? VID_LOADING
         : r.buffering || seekWait ? VID_BUFFERING
                                   : VID_PLAYING;
  pthread_mutex_unlock(&mu);
  if (plane)
    apply_plane();
  pump_seek(-1);
  return 1;
}
#endif
void video_pump(void) {
  if (ssRefused == 1) {
    ssRefused = 2;
    char b[160];
    snprintf(b, sizeof b, "{\"subscribe\":true,\"clientName\":\"%s\"}", SB_APP_ID);
    fprintf(stderr, "[video] screen saver requests through the app's luna handle: %s\n",
            plat_luna_subscribe(SS_REGISTER, b, on_screensaver_app, NULL) ? "asked" : "not possible");
  }
#if SB_STARFISH
  if (pump_starfish())
    return;
#endif
  int bind = 0, again = 0, died = 0, audioChanged;
  unsigned sess = 0;
  double pos = 0;
  int txt = -1, loaded = 0, requireMute = 0;
  int restoreAud = -1;
  double afterAudio = -1;
  pthread_mutex_lock(&mu);
  sess = session;
  if (S.silentInFlight && !S.error && SDL_TICKS_PASSED(SDL_GetTicks(), S.silentSince + 2000)) {
    S.silentFailed = 1;
    S.error = 1;
    S.st = VID_ERROR;
    snprintf(S.err, sizeof S.err, "volume 0 not confirmed");
  }
  if (S.bindWanted & 1)
    bind = acb != 0;
  if (S.bindWanted & 2)
    again = 1;
  S.bindWanted = 0;
  if (S.died) {
    S.died = 0;
    died = 1;
    pos = S.pos;
    int aud = !S.audioSelected && S.atmosHint.idx < 0 && S.hasAudioReport ? S.audioReport.idx : S.curAud;
    txt = S.curTxt;
    remember_audio_locked(aud, S.audioSelected || aud > 0);
    resume.atmosHint = S.atmosHint;
    resume.tvAtmos = S.tvAtmos;
    requireMute = S.muteGate;
  }
  loaded = S.loaded;
  /* loadCompleted and sourceInfo can arrive in either order. Seek and
     restore subtitles independently, even if the TV never lists audio. */
  if (loaded && !died && !S.error && !S.ended && S.restoreAud >= 0 && S.audioListed) {
    int idx = S.restoreAud;
    S.restoreAud = -1;
    if (audio_source_track_locked(idx)) {
      if (S.hasAudioReport && S.reportIndexed && S.audioReport.idx == idx && !S.audioUnsup) {
        S.curAud = idx;
        S.audioSelected = 1;
      } else {
        restoreAud = idx;
        if (!resume.on && S.restorePosition)
          afterAudio = pos_now(); /* honour progress and newer seeks */
      }
    }
  }
  audioChanged = loaded && S.audioChanged;
  S.audioChanged = 0;
  pthread_mutex_unlock(&mu);
  if (bind)
    acb_queue(ACB_BIND, sess); /* every loadCompleted binds the plane again */
  else if (again)
    apply_plane();
  if (!bind && audioChanged && acb)
    acb_queue(ACB_AUDIO, sess);
  if (died && url[0]) {
    fprintf(stderr, "[video] the pipeline died: loading the same source again at %.0f s\n", pos);
    resume.on = 1;
    resume.at = pos;
    resume.txt = txt;
    start_load(requireMute);
    return;
  }
  if (txtPending != -2 && loaded && !resume.on)
    video_select_text(txtPending);
  double resumeAt = -1;
  if (restoreAud >= 0 && video_select_audio(restoreAud))
    resumeAt = afterAudio;
  if (resume.on && loaded) { /* tracks first, then the position: a track change restarts the decode */
    resume.on = 0;
    if (resume.txt >= 0)
      video_select_text(resume.txt);
    if (resume.at > 1)
      resumeAt = resume.at;
  }
  pump_seek(resumeAt);
}
