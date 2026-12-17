/* LG's BUFFERSTREAM API on the exported-window generations of webOS.
   References for the ABI, payload, Play/preroll ordering and PTS units:
   https://www.webosbrew.org/webos-userland/d3/dda/StarfishMediaAPIs_8h_source.html
   https://github.com/webosbrew/samples/tree/main/media/smp/common
   https://github.com/Native-Webos/webos-native-app-kit/blob/main/media/src/starfish_backend.cpp
   https://github.com/xbmc/xbmc/blob/master/xbmc/cores/VideoPlayer/MediaPipelineWebOS.cpp

   One worker owns all calls into libplayerAPIs, another owns all I/O and FFmpeg.
   They share one packet until Feed accepts it. No network wait on pause/stop,
   no player call on the UI thread or inside an LG callback. */
#include "starfish/backend.h"
#include "core/net.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/time.h>

typedef void (*Event)(int, int64_t, const char *, void *);
typedef struct {
  void (*init)(void *, const char *);
  void (*destroy)(void *);
  bool (*foreground)(void *);
  bool (*load)(void *, const char *, Event, void *);
  bool (*play)(void *);
  bool (*pause)(void *);
  bool (*seek)(void *, const char *);
  bool (*eos)(void *);
  bool (*unload)(void *);
  /* ARMv7 AAPCS: non-trivial std::string returned via hidden first argument.
     Require the cxx11 export AND the firmware's matching string destructor.
     The app's own C++ runtime is libc++, not LG's libstdc++. */
  void (*feed)(void *result, void *self, const char *);
  void (*releaseString)(void *);
} Player;
static Player api;
static int resolve_player(void) {
  static int tried, ready;
  if (tried)
    return ready;
  tried = 1;
  /* Keep the firmware loaded for process lifetime. A late callback may arrive
     even after Unload, so it receives only a generation, never a pointer. */
  void *lib = dlopen("libplayerAPIs.so.1", RTLD_NOW | RTLD_GLOBAL);
  if (!lib)
    return 0;
#define METHOD(field, symbol)                                       \
  do {                                                              \
    if (!(api.field = dlsym(lib, "_ZN17StarfishMediaAPIs" symbol))) \
      return 0;                                                     \
  } while (0)
  METHOD(init, "C1EPKc");
  METHOD(destroy, "D1Ev");
  METHOD(foreground, "16notifyForegroundEv");
  METHOD(load, "4LoadEPKcPFvixS1_PvES2_");
  METHOD(play, "4PlayEv");
  METHOD(pause, "5PauseEv");
  METHOD(seek, "4SeekEPKc");
  METHOD(eos, "7pushEOSEv");
  METHOD(unload, "6UnloadEv");
  METHOD(feed, "4FeedB5cxx11EPKc");
#undef METHOD
  api.releaseString = dlsym(lib, "_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEED1Ev");
  ready = api.releaseString != NULL;
  return ready;
}

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t changed = PTHREAD_COND_INITIALIZER;
static struct {
  int busy, claimed, stop, paused, prerollDone, released;
  unsigned id, seek, packetSeek;
  double target;
  char address[8192], path[1200], app[192], window[64];
  SfStatus status;
  SfPacket packet;
  int pending, eof, draining;
  int64_t base, first, last;
  Uint32 progress;
} run;

static void wait_ms(int ms) { /* lock held */
  struct timeval now;
  gettimeofday(&now, NULL);
  long us = now.tv_usec + ms * 1000L;
  struct timespec until = { now.tv_sec + us / 1000000, (us % 1000000) * 1000 };
  pthread_cond_timedwait(&changed, &lock, &until);
}
static void fail(const char *why) {
  if (!run.stop && !run.status.failure)
    run.status.failure = why;
  run.stop = 1;
  pthread_cond_broadcast(&changed);
}
static void player_event(int type, int64_t num, const char *value, void *context) {
  pthread_mutex_lock(&lock);
  if (!run.claimed || (unsigned)(uintptr_t)context != run.id)
    goto end;
  if (type == 0x17)
    run.released = 1;
  if (run.stop)
    goto end;
  SfStatus *r = &run.status;
  switch (type) {
  case 0: /* FRAMEREADY is the presented PTS, in nanoseconds, not the amount fed. */
    if (run.first >= 0 && num >= 0 && num <= INT64_C(604801000000000) && num + run.base >= run.first - 100000000 &&
        num + run.base <= run.last + 100000000) {
      double t = (num + run.base) / 1e9;
      if (t != r->time)
        run.progress = SDL_GetTicks();
      r->time = t;
      if (r->presented < INT_MAX)
        r->presented = r->presented < 0 ? 1 : r->presented + 1;
    }
    break;
  case 0x30: /* Per-interval DROPPED_FRAME. Missing events stay unknown. */
    if (num >= 0 && num <= INT_MAX) {
      int prior = r->dropped < 0 ? 0 : r->dropped;
      r->dropped = num > INT_MAX - prior ? INT_MAX : prior + (int)num;
    }
    break;
  case 0x12:
  case 0x13:
    fail("pipeline error");
    break;
  case 0x16: /* SDK LOADCOMPLETED */
  case 0x25: /* later firmware */
    run.prerollDone = 1;
    break;
  case 0x1c:
    if (run.draining && r->time >= 0)
      r->ended = 1;
    break;
  default:
    if (value && strstr(value, "loadCompleted"))
      run.prerollDone = 1;
    break;
  }
end:
  pthread_cond_broadcast(&changed);
  pthread_mutex_unlock(&lock);
}

typedef struct {
  NetRange *net;
  uint8_t *cache;
  int64_t offset;
  long length;
  int bytes, requests, failed;
  Uint32 start;
} Source;
static int cancelled(void *opaque) {
  Source *s = opaque;
  pthread_mutex_lock(&lock);
  int stop = run.stop;
  pthread_mutex_unlock(&lock);
  return stop || s->failed || SDL_GetTicks() - s->start >= 5000;
}
static int read_at(void *opaque, int64_t at, uint8_t *dst, int n, int64_t *size) {
  Source *s = opaque;
  if (at < 0 || n <= 0 || cancelled(s))
    return -1;
  if (at < s->offset || at >= s->offset + s->length) {
    /* Small discovery request, then amortise the round trip on big remuxes.
       No redirect following, protocol guessing, 200 responses or short reads. */
    int len = *size < 0 ? 256 << 10 : 2 << 20;
    if (*size >= 0 && *size - at < len)
      len = (int)(*size - at);
    int left = 5000 - (int)(SDL_GetTicks() - s->start);
    if (len <= 0 || left <= 0 || ++s->requests > 16 || (s->bytes += len) > (12 << 20)) {
      s->failed = 1;
      return -1;
    }
    free(s->cache);
    s->cache = NULL;
    s->offset = at;
    long long total;
    int code;
    int rc =
        net_range_get(s->net, run.address, at, len, &s->cache, &s->length, &total, &code, left > 2500 ? 2500 : left);
    if (rc != NR_OK || code != 206 || !s->cache || s->length <= 0 || s->length > len || total > (INT64_C(2) << 40) ||
        total < s->length || at > total - s->length || (s->length < len && at != total - s->length) ||
        (*size >= 0 && total != *size) || cancelled(s)) {
      s->failed = 1;
      return -1;
    }
    *size = total;
  }
  long offset = (long)(at - s->offset);
  if (n > s->length - offset)
    n = (int)(s->length - offset);
  memcpy(dst, s->cache + offset, n);
  return n;
}
static void *producer(void *opaque) {
  const SfDemux *demux = opaque;
  Source s = { .start = SDL_GetTicks(), .net = net_range_new() };
  net_range_strict(s.net, 1);
  net_range_follow(s.net, 0);
  SfFormat format;
  SfInput *input = s.net ? demux->open(read_at, cancelled, &s, &format) : NULL;
  pthread_mutex_lock(&lock);
  if (!input)
    fail(s.failed ? "range unavailable" : "unsupported stream");
  else
    run.status.format = format;
  unsigned seen = 0;
  while (!run.stop) {
    if (run.pending || (run.eof && seen == run.seek)) {
      pthread_cond_wait(&changed, &lock);
      continue;
    }
    unsigned request = run.seek;
    double at = run.target;
    pthread_mutex_unlock(&lock);
    s.start = SDL_GetTicks();
    s.bytes = s.requests = 0;
    SfPacket packet;
    int ok = request == seen || (request == 1 && !at) || demux->seek(input, at);
    int result = ok ? demux->next(input, &packet) : -1;
    pthread_mutex_lock(&lock);
    if (run.stop)
      break;
    if (result < 0 || s.failed) {
      fail(s.failed ? "range read failed" : "packet or seek unsupported");
      break;
    }
    if (request != run.seek)
      continue;
    if (request != seen && (!result || !packet.video || fabs(packet.ns / 1e9 - at) > 12)) {
      fail("keyframe unavailable");
      break;
    }
    seen = request;
    run.packetSeek = request;
    run.eof = !result;
    if (result) {
      run.packet = packet;
      run.pending = 1;
    }
    pthread_cond_broadcast(&changed);
  }
  /* Don't invalidate a pointer while the other thread is inside Feed. */
  while (run.pending)
    pthread_cond_wait(&changed, &lock);
  pthread_mutex_unlock(&lock);
  if (input)
    demux->close(input);
  net_range_free(s.net);
  free(s.cache);
  return NULL;
}

/* Both identifiers are from the app and SDL, validated before interpolation.
   No URL, title or server-derived string goes into the load payload. */
static int payload(char *out, size_t cap, const SfFormat *f) {
  const char *audio = f->audio == SF_AAC ? "AAC" : f->audio == SF_AC3 ? "AC3" : "AC3 PLUS";
  char extra[152] = "";
  const char *rate = f->sampleRate == 44100 ? "44.1" : f->sampleRate == 48000 ? "48" : "32";
  if (f->audio == SF_AAC)
    snprintf(extra, sizeof extra, ",\"aacInfo\":{\"channels\":%d,\"frequency\":%s,\"format\":\"adts\",\"profile\":2}",
             f->channels, rate);
  else if (f->audio == SF_EAC3)
    snprintf(extra, sizeof extra, ",\"ac3PlusInfo\":{\"channels\":%d,\"frequency\":%s}", f->channels, rate);
  double fps = (double)f->fpsNum / f->fpsDen;
  int ceiling = f->hevc ? 60 : fps <= 24.01 ? 24 : fps <= 25.01 ? 25 : fps <= 30.01 ? 30 : fps <= 50.01 ? 50 : 60;
  int n = snprintf(
      out, cap,
      "{\"args\":[{\"mediaTransportType\":\"BUFFERSTREAM\",\"option\":{"
      "\"appId\":\"%s\",\"windowId\":\"%s\",\"queryPosition\":false,\"needAudio\":true,"
      "\"seekMode\":\"keep-rate\",\"useDroppedFrameEvent\":true,"
      "\"transmission\":{\"contentsType\":\"LIVE\",\"trickType\":\"client-side\"},"
      "\"adaptiveStreaming\":{\"audioOnly\":false,\"maxWidth\":%d,\"maxHeight\":%d,\"maxFrameRate\":%d},"
      "\"externalStreamingInfo\":{\"contents\":{\"codec\":{\"video\":\"%s\",\"audio\":\"%s\"},"
      "\"esInfo\":{\"pauseAtDecodeTime\":false,\"ptsToDecode\":0,\"seperatedPTS\":true,"
      "\"videoFpsValue\":%d,\"videoFpsScale\":%d},\"format\":\"RAW\",\"provider\":\"Chrome\"%s},"
      "\"restartStreaming\":false,\"audioSync\":true,\"streamQualityInfo\":true,\"streamQualityInfoNonFlushable\":true,"
      "\"bufferingCtrInfo\":{\"preBufferByte\":0,\"bufferMinLevel\":0,\"bufferMaxLevel\":0,"
      "\"qBufferLevelAudio\":0,\"qBufferLevelVideo\":0,"
      "\"srcBufferLevelAudio\":{\"minimum\":1,\"maximum\":1048576},"
      "\"srcBufferLevelVideo\":{\"minimum\":1,\"maximum\":8388608}}}}}]}",
      run.app, run.window, f->hevc ? 3840 : 1920, f->hevc ? 2160 : 1080, ceiling, f->hevc ? "H265" : "H264", audio,
      f->fpsNum, f->fpsDen, extra);
  return n > 0 && (size_t)n < cap;
}
static int feed(void *player, SfPacket packet, int64_t base) {
  char json[160];
  if (packet.ns < base)
    return packet.video ? -1 : 1; /* a preceding audio preroll packet */
  snprintf(json, sizeof json, "{\"bufferAddr\":\"%p\",\"bufferSize\":%d,\"pts\":%lld,\"esData\":%d}",
           (const void *)packet.data, packet.bytes, (long long)(packet.ns - base), packet.video ? 1 : 2);
  _Alignas(16) unsigned char reply[64] = { 0 };
  api.feed(reply, player, json);
  const char *text;
  memcpy(&text, reply, sizeof text);
  int result = !text ? -1 : strstr(text, "BufferFull") || strstr(text, "Pending") ? 0 : strstr(text, "Ok") ? 1 : -1;
  api.releaseString(reply);
  return result;
}

/* Enter and leave with lock held. Callbacks can run synchronously, including
   inside Load, Feed and Unload. Never call the firmware under the lock. */
static void drive(void *player) {
  unsigned segment = 0;
  int playing = 0, replayed = 0;
  Uint32 retryAt = 0;
  while (!run.stop) {
    if (run.pending && run.packetSeek != run.seek) {
      run.pending = 0;
      pthread_cond_broadcast(&changed);
      continue;
    }
    if (playing && run.paused) {
      pthread_mutex_unlock(&lock);
      int ok = api.pause(player);
      pthread_mutex_lock(&lock);
      if (!ok)
        fail("pause refused");
      playing = 0;
      continue;
    }
    /* A pre-preroll Play may only be queued. Repeat it on LOADCOMPLETED,
       but never wait for that notification before feeding the first packets. */
    Uint32 now = SDL_GetTicks();
    if (!run.paused && (!playing || (run.prerollDone && !replayed)) && (!retryAt || SDL_TICKS_PASSED(now, retryAt))) {
      replayed = run.prerollDone;
      pthread_mutex_unlock(&lock);
      int ok = api.play(player);
      pthread_mutex_lock(&lock);
      if (!ok && replayed)
        fail("play refused");
      playing = ok;
      retryAt = ok ? 0 : now + 75;
    }
    if (run.stop)
      break;
    if (run.packetSeek != run.seek || (!run.pending && !run.eof) || run.draining) {
      wait_ms(30);
      continue;
    }
    if (run.eof) {
      if (run.status.buffered < run.status.format.duration - 2) {
        fail("short stream");
        break;
      }
      run.draining = 1;
      pthread_mutex_unlock(&lock);
      int ok = api.eos(player);
      pthread_mutex_lock(&lock);
      if (!ok)
        fail("end refused");
      continue;
    }
    SfPacket p = run.packet;
    if (segment != run.seek) {
      unsigned next = run.seek;
      if (segment) {
        /* Seek flushes LG's queues. Match its millisecond clock to the actual
           keyframe returned by the demuxer, then feed absolute PTS again. */
        char ms[32];
        snprintf(ms, sizeof ms, "%lld", (long long)(p.ns / 1000000));
        pthread_mutex_unlock(&lock);
        int ok = api.seek(player, ms);
        pthread_mutex_lock(&lock);
        if (!ok)
          fail("seek refused");
        if (run.stop || next != run.seek)
          continue;
        run.base = 0;
      } else
        run.base = p.ns; /* boot the live decoder at zero, even on a saved resume */
      run.first = run.last = p.ns;
      segment = next;
    }
    double clock = run.status.time >= 0 ? run.status.time : run.first / 1e9;
    if ((run.paused && run.status.time >= 0) || p.ns / 1e9 - clock > 1.6) {
      wait_ms(20);
      continue;
    }
    if (p.video && p.ns > run.last)
      run.last = p.ns;
    int64_t base = run.base;
    pthread_mutex_unlock(&lock);
    int rc = feed(player, p, base);
    pthread_mutex_lock(&lock);
    if (rc < 0)
      fail("feed refused");
    else if (!rc)
      wait_ms(8);
    else {
      if (p.video && segment == run.seek)
        run.status.buffered = run.last / 1e9;
      run.pending = 0;
      pthread_cond_broadcast(&changed);
    }
  }
}
static void *worker(void *unused) {
  (void)unused;
  void *plugin = dlopen(run.path, RTLD_NOW | RTLD_LOCAL);
  SfGetDemux get = plugin ? (SfGetDemux)dlsym(plugin, "sf_demux_v1") : NULL;
  const SfDemux *demux = get ? get() : NULL;
  pthread_t reader;
  int started = demux && resolve_player() && !pthread_create(&reader, NULL, producer, (void *)demux);
  pthread_mutex_lock(&lock);
  if (!started)
    fail("runtime unavailable");
  while (!run.stop && !run.pending)
    pthread_cond_wait(&changed, &lock);
  int attemptedLoad = 0;
  void *player = NULL;
  char request[2048];
  if (!run.stop && (!payload(request, sizeof request, &run.status.format) || !(player = calloc(1, 8192))))
    fail("player allocation failed");
  if (player) {
    run.claimed = 1;
    pthread_mutex_unlock(&lock);
    api.init(player, NULL);
    api.foreground(player);
    pthread_mutex_lock(&lock);
    int accepted = 0;
    if (!run.stop) {
      pthread_mutex_unlock(&lock);
      attemptedLoad = 1;
      accepted = api.load(player, request, player_event, (void *)(uintptr_t)run.id);
      pthread_mutex_lock(&lock);
      if (!accepted)
        fail("load refused");
    }
    if (accepted && !run.stop) {
      run.status.loaded = 1;
      run.progress = SDL_GetTicks();
      const SfFormat *f = &run.status.format;
      fprintf(stderr, "[starfish] BUFFERSTREAM %dx%d %s %.3f fps, %s %d ch\n", f->width, f->height,
              f->hevc ? "HEVC" : "H264", (double)f->fpsNum / f->fpsDen,
              f->audio == SF_AAC   ? "AAC"
              : f->audio == SF_AC3 ? "AC3"
                                   : "EAC3",
              f->channels);
      drive(player);
    }
  }
  run.pending = 0;
  pthread_cond_broadcast(&changed);
  pthread_mutex_unlock(&lock);
  if (attemptedLoad)
    api.unload(player);
  if (started)
    pthread_join(reader, NULL);
  if (plugin)
    dlclose(plugin);
  pthread_mutex_lock(&lock);
  memset(run.address, 0, sizeof run.address);
  if (player) {
    /* A late UNLOADCOMPLETED must still be honoured. The UI fails a waiting
       load after 4.5 s, never assumes that a timeout freed the decoder. At
       most one release can be outstanding. The worker owns no media or URL
       while waiting, and no further player can start until destruction. */
    while (attemptedLoad && !run.released)
      pthread_cond_wait(&changed, &lock);
    pthread_mutex_unlock(&lock);
    api.destroy(player);
    free(player);
    pthread_mutex_lock(&lock);
    run.claimed = 0;
  }
  run.busy = 0;
  pthread_mutex_unlock(&lock);
  return NULL;
}

static int eligible(const char *url) {
  const char *host = !strncmp(url, "https://", 8) ? url + 8 : !strncmp(url, "http://", 7) ? url + 7 : NULL;
  if (!host || !*host || strlen(url) >= sizeof run.address || strpbrk(url, " \r\n\t\\#"))
    return 0;
  size_t n = strcspn(host, "/?");
  if (!n || host[n] != '/' || memchr(host, '@', n) || !strncasecmp(host, "127.", 4) ||
      !strncasecmp(host, "localhost", 9) || !strncasecmp(host, "[::1]", 5))
    return 0;
  /* Allow extensionless direct links. FFmpeg still has only one demuxer. */
  const char *path = host + n;
  size_t len = strcspn(path, "?");
  return !(len >= 5 && !strncasecmp(path + len - 5, ".m3u8", 5)) &&
         !(len >= 4 && (!strncasecmp(path + len - 4, ".mp4", 4) || !strncasecmp(path + len - 4, ".mpd", 4)));
}
static int identifier(const char *s, size_t cap) {
  if (!*s || strlen(s) >= cap)
    return 0;
  for (; *s; s++)
    if ((unsigned char)*s < 32 || *s == '"' || *s == '\\')
      return 0;
  return 1;
}
int sf_start(unsigned id, const char *url, const char *app, const char *window, double at) {
  if (!eligible(url) || !identifier(app, sizeof run.app) || !identifier(window, sizeof run.window) || !isfinite(at) ||
      at < 0 || at > 7 * 86400)
    return 0;
  char *dir = SDL_GetBasePath();
  if (!dir)
    return 0;
  pthread_mutex_lock(&lock);
  int ok = 0;
  if (!run.busy) {
    memset(&run, 0, sizeof run);
    int n = snprintf(run.path, sizeof run.path, "%slibstarfish" SB_DL_SUFFIX, dir);
    if (n > 0 && (size_t)n < sizeof run.path) {
      strcpy(run.address, url);
      strcpy(run.app, app);
      strcpy(run.window, window);
      run.id = id;
      run.seek = 1;
      run.target = at;
      run.status.time = run.first = run.status.presented = run.status.dropped = -1;
      run.progress = SDL_GetTicks();
      pthread_t thread;
      ok = run.busy = !pthread_create(&thread, NULL, worker, NULL);
      if (ok)
        pthread_detach(thread);
      else
        memset(run.address, 0, sizeof run.address);
    }
  }
  pthread_mutex_unlock(&lock);
  SDL_free(dir);
  return ok;
}
void sf_stop(unsigned id) {
  pthread_mutex_lock(&lock);
  if (run.busy && id == run.id) {
    run.stop = 1;
    pthread_cond_broadcast(&changed);
  }
  pthread_mutex_unlock(&lock);
}
int sf_releasing(void) {
  pthread_mutex_lock(&lock);
  int busy = run.claimed;
  pthread_mutex_unlock(&lock);
  return busy;
}
void sf_pause(unsigned id, int paused) {
  pthread_mutex_lock(&lock);
  if (id == run.id && run.paused != paused) {
    run.paused = paused;
    run.progress = SDL_GetTicks();
    pthread_cond_broadcast(&changed);
  }
  pthread_mutex_unlock(&lock);
}
void sf_seek(unsigned id, double at) {
  pthread_mutex_lock(&lock);
  if (id == run.id && !run.stop) {
    run.seek++;
    run.target = at;
    run.status.time = run.first = -1;
    run.status.buffered = 0;
    run.status.ended = run.draining = 0;
    run.progress = SDL_GetTicks();
    pthread_cond_broadcast(&changed);
  }
  pthread_mutex_unlock(&lock);
}
void sf_poll(unsigned id, SfStatus *status) {
  pthread_mutex_lock(&lock);
  if (run.id == id) {
    Uint32 age = SDL_GetTicks() - run.progress;
    if (!run.status.ended && (!run.paused || run.status.time < 0) && age >= 8000)
      fail("presentation timeout");
    *status = run.status;
    status->buffering = !run.paused && age > 700;
  } else
    *status = (SfStatus){ .failure = "session expired" };
  pthread_mutex_unlock(&lock);
}
