/* webOS: calls to system services over luna-service2 (the TV's language from its settings service, and the
   like). Two ways, tried in this order:
   - the system's helper library (libhelpers), the one the TV's own SDL makes its calls through. Its handle is
     registered under the app id, and in developer mode (the app installed with ares-install, jailed, no root)
     that is the one name the app's LS2 role lets call any service: the role the installer writes allows the
     anonymous name too but gives it no permissions, and the com.webos.media.client.* names may talk to
     com.webos.media only. Its replies arrive on its own thread;
   - a handle of our own (the libraries opened at run time, as the player's are in video_webos.c), on its own
     glib context, so nothing here runs on, or waits for, the player's service thread. It is what a rooted TV
     has always used.
   A refused call ("Denied method call", "not allowed") is logged and answered with its error payload, never
   waited on: the callers read a missing answer as "the TV does not say". */
#include "platform/plat.h"
#include <dlfcn.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <stdbool.h>
#include <stdint.h>
#include <pthread.h>

typedef struct LSHandle LSHandle;
typedef struct LSMessage LSMessage;
typedef struct {
  int error_code;
  char *message;
  const char *file;
  int line;
  const char *func;
  char pad[64];
} LSErr;
typedef bool (*LSFilterFunc)(LSHandle *sh, LSMessage *reply, void *ctx);
static bool (*lsRegister)(const char *, LSHandle **, void *);
static bool (*lsAttach)(LSHandle *, void *, void *);
static bool (*lsCallOne)(LSHandle *, const char *, const char *, LSFilterFunc, void *, unsigned long *, void *);
static bool (*lsCallCancel)(LSHandle *, unsigned long, void *);
static bool (*lsCall)(LSHandle *, const char *, const char *, LSFilterFunc, void *, unsigned long *, void *);
static bool (*lsErrInit)(void *);
static void (*lsErrFree)(void *);
static const char *(*lsPayload)(LSMessage *);
static void *(*gCtxNew)(void);
static void *(*gLoopNew)(void *, int);
static int (*gCtxIter)(void *, int);
static LSHandle *bus;
static void *ctx;
static int broken;
/* Every operation on the fallback handle and every dispatch of its private GLib context owns callMu. */
static pthread_mutex_t callMu = PTHREAD_MUTEX_INITIALIZER;
/* Serialize one-shot requests separately. The first frame subscribes to audio settings even
   while the startup locale request is waiting for its reply. */
static pthread_mutex_t syncMu = PTHREAD_MUTEX_INITIALIZER;
static struct {
  uintptr_t seq;
  char *payload;
  int done;
} reply;

/* a refusal by the bus or the service's own permission check: the app's role or ACG lacks it */
static int failed(const char *p) {
  const char *v = p ? strstr(p, "\"returnValue\"") : NULL;
  if (!v)
    return 0;
  v += 13;
  while (*v == ' ' || *v == ':')
    v++;
  return !strncmp(v, "false", 5);
}
static int refused(const char *p) {
  return failed(p) && (strstr(p, "Denied") || strstr(p, "denied") || strstr(p, "not allowed") ||
                       strstr(p, "Not permitted") || strstr(p, "ermission"));
}
static void log_refused(const char *via, const char *uri) {
  fprintf(stderr, "[luna] permission denied through %s for %s\n", via, uri);
}

/* ---- the system helper library ---- */
typedef struct HCtx {
  LSFilterFunc cb;
  void *ud;
  void *unknown;
  int multiple;
  int pub;
  unsigned long tok;
} HCtx; /* libhelpers' HContext */
static int (*hCall)(const char *, const char *, HCtx *);
static int (*hUnreg)(HCtx *);
static const char *(*hMsg)(LSMessage *);
static int hState; /* 0 untried, 1 in use, -1 absent or silent */
static pthread_mutex_t hMu = PTHREAD_MUTEX_INITIALIZER;
static int helpers(void) {
  pthread_mutex_lock(&hMu);
  if (!hState) {
    hState = -1;
    void *H = getenv("SB_NOHELPERS")
                  ? NULL
                  : dlopen("libhelpers.so.2", RTLD_NOW); /* SB_NOHELPERS=1: development, the own handle only */
    if (!H && !getenv("SB_NOHELPERS"))
      H = dlopen("libhelpers.so", RTLD_NOW);
    if (H) {
      *(void **)(&hCall) = dlsym(H, "HLunaServiceCall");
      *(void **)(&hMsg) = dlsym(H, "HLunaServiceMessage");
      *(void **)(&hUnreg) = dlsym(H, "HUnregisterServiceCallback");
    }
    if (hCall && hMsg)
      hState = 1;
    fprintf(stderr, "[luna] system helper library: %s\n", hState > 0 ? "in use" : "not there (own handle)");
  }
  int ok = hState > 0;
  pthread_mutex_unlock(&hMu);
  return ok;
}
/* one reply, waited for with a deadline; a reply after the deadline frees what the caller left behind */
typedef struct {
  HCtx h;
  pthread_mutex_t m;
  pthread_cond_t c;
  int done, gone;
  char *out;
} HSync;
static void hsync_free(HSync *s) {
  pthread_mutex_destroy(&s->m);
  pthread_cond_destroy(&s->c);
  free(s->out);
  free(s);
}
static bool h_one(LSHandle *sh, LSMessage *msg, void *u) {
  (void)sh;
  HSync *s = u;
  const char *p = hMsg(msg);
  char *copy = p ? strdup(p) : NULL;
  pthread_mutex_lock(&s->m);
  if (s->gone) {
    pthread_mutex_unlock(&s->m);
    free(copy);
    hsync_free(s);
    return true;
  }
  if (!s->done) {
    s->out = copy;
    copy = NULL;
    s->done = 1;
    pthread_cond_signal(&s->c);
  }
  pthread_mutex_unlock(&s->m);
  free(copy);
  return true;
}
/* -1: the library could not send it; 0: no answer in time; 1: answered (*out may still be NULL) */
static int h_call(const char *uri, const char *payload, int timeoutMs, char **out) {
  *out = NULL;
  HSync *s = calloc(1, sizeof *s);
  if (!s)
    return -1;
  pthread_mutex_init(&s->m, NULL);
  pthread_cond_init(&s->c, NULL);
  s->h.cb = h_one;
  s->h.pub = 1;
  if (hCall(uri, payload, &s->h)) {
    hsync_free(s);
    return -1;
  }
  struct timespec ts;
  clock_gettime(CLOCK_REALTIME, &ts);
  ts.tv_sec += timeoutMs / 1000;
  ts.tv_nsec += (long)(timeoutMs % 1000) * 1000000L;
  if (ts.tv_nsec >= 1000000000L) {
    ts.tv_sec++;
    ts.tv_nsec -= 1000000000L;
  }
  pthread_mutex_lock(&s->m);
  while (!s->done)
    if (pthread_cond_timedwait(&s->c, &s->m, &ts) == ETIMEDOUT)
      break;
  if (!s->done) {
    /* The helper can still dispatch h_one. It owns the context until a late reply
       arrives. A silent helper is disabled after this one timeout. */
    s->gone = 1;
    pthread_mutex_unlock(&s->m);
    return 0;
  }
  *out = s->out;
  s->out = NULL;
  pthread_mutex_unlock(&s->m);
  hsync_free(s);
  return 1;
}
static bool h_drop(LSHandle *sh, LSMessage *msg, void *u) {
  (void)sh;
  const char *p = hMsg(msg);
  if (refused(p))
    log_refused("helper", "a sent call");
  free(u);
  return true;
}

/* ---- the own handle ---- */
static void err_reset(LSErr *e) {
  if (lsErrFree && e->message)
    lsErrFree(e);
  memset(e, 0, sizeof *e);
  if (lsErrInit)
    lsErrInit(e);
}
#define SYM(lib, var, name)                    \
  do {                                         \
    *(void **)(&var) = dlsym(lib, name);       \
    if (!var) {                                \
      fprintf(stderr, "[luna] no %s\n", name); \
      return 0;                                \
    }                                          \
  } while (0)
static int setup(void) {
  if (bus)
    return 1;
  if (broken)
    return 0;
  broken = 1; /* one try per run */
  void *L = dlopen("libluna-service2.so.3", RTLD_NOW), *G = dlopen("libglib-2.0.so.0", RTLD_NOW);
  if (!L || !G) {
    fprintf(stderr, "[luna] luna/glib not found\n");
    return 0;
  }
  SYM(L, lsRegister, "LSRegister");
  SYM(L, lsAttach, "LSGmainAttach");
  SYM(L, lsCallOne, "LSCallOneReply");
  SYM(L, lsPayload, "LSMessageGetPayload");
  *(void **)(&lsCallCancel) = dlsym(L, "LSCallCancel");
  *(void **)(&lsCall) = dlsym(L, "LSCall");
  *(void **)(&lsErrInit) = dlsym(L, "LSErrorInit");
  *(void **)(&lsErrFree) = dlsym(L, "LSErrorFree");
  SYM(G, gCtxNew, "g_main_context_new");
  SYM(G, gLoopNew, "g_main_loop_new");
  SYM(G, gCtxIter, "g_main_context_iteration");
  /* the window's own registration (SDL) holds the app id: anonymous first (a rooted TV lets it call anything),
     then a media-client name, which the developer-mode role allows (for com.webos.media only) */
  const char *app = getenv("APPID");
  if (!app)
    app = SB_APP_ID; /* (tools/build.sh -DSB_APP_ID) */
  const char *shortId = strrchr(app, '.') ? strrchr(app, '.') + 1 : app;
  char name[160];
  snprintf(name, sizeof name, "com.webos.media.client.%s.sys%d", shortId, (int)getpid());
  const char *tries[2] = { NULL, name };
  LSErr e;
  memset(&e, 0, sizeof e);
  for (int i = 0; i < 2 && !bus; i++) {
    err_reset(&e);
    LSHandle *h = NULL;
    if (lsRegister(tries[i], &h, &e) && h)
      bus = h;
    else
      fprintf(stderr, "[luna] register refused (code %d)\n", e.error_code);
  }
  if (!bus) {
    err_reset(&e);
    return 0;
  }
  ctx = gCtxNew();
  void *loop = gLoopNew(ctx, 0);
  err_reset(&e);
  if (!lsAttach(bus, loop, &e)) {
    fprintf(stderr, "[luna] attach failed (code %d)\n", e.error_code);
    err_reset(&e);
    bus = NULL;
    return 0;
  }
  err_reset(&e);
  broken = 0;
  return 1;
}
static bool on_reply(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  if ((uintptr_t)u != reply.seq || reply.done)
    return true; /* a late answer to a call given up on */
  const char *p = lsPayload(m);
  reply.payload = p ? strdup(p) : NULL;
  reply.done = 1;
  return true;
}
static bool on_drop(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  (void)u;
  const char *p = lsPayload(m);
  if (refused(p))
    log_refused("own handle", "a sent call");
  return true;
}
static char *own_call(const char *uri, const char *payload, int timeoutMs) {
  if (!setup())
    return NULL;
  reply.seq++;
  reply.done = 0;
  reply.payload = NULL;
  unsigned long tok = 0;
  LSErr e;
  memset(&e, 0, sizeof e);
  if (lsErrInit)
    lsErrInit(&e);
  if (!lsCallOne(bus, uri, payload, on_reply, (void *)reply.seq, &tok, &e)) {
    fprintf(stderr, "[luna] call to %s failed (code %d)\n", uri, e.error_code);
    err_reset(&e);
    return NULL;
  }
  err_reset(&e);
  /* Leave the shared handle available between polls. The main pump can dispatch
     on_reply too, under callMu. syncMu keeps the reply slot ours throughout. */
  Uint32 t0 = SDL_GetTicks();
  while (!reply.done && SDL_GetTicks() - t0 < (Uint32)timeoutMs)
    if (!gCtxIter(ctx, 0)) {
      pthread_mutex_unlock(&callMu);
      usleep(2000);
      pthread_mutex_lock(&callMu);
    }
  if (!reply.done) {
    fprintf(stderr, "[luna] %s: no answer in %d ms\n", uri, timeoutMs);
    reply.seq++;
    if (lsCallCancel) {
      lsCallCancel(bus, tok, &e);
      err_reset(&e);
    }
    return NULL;
  }
  if (lsErrFree && e.message)
    lsErrFree(&e);
  char *r = reply.payload;
  reply.payload = NULL;
  return r;
}

/* one call at a time: the answer slot and the context are shared, and callers include worker threads */
char *plat_luna_call(const char *uri, const char *payload, int timeoutMs) {
  pthread_mutex_lock(&syncMu);
  char *r = NULL;
  Uint32 t0 = SDL_GetTicks();
  if (helpers()) {
    int st = h_call(uri, payload, timeoutMs, &r);
    if (st == 0) {
      fprintf(stderr, "[luna] %s: no answer through the helper in %d ms: own handle from now on\n", uri, timeoutMs);
      pthread_mutex_lock(&hMu);
      hState = -1;
      pthread_mutex_unlock(&hMu);
    }
    if (st == 1 && !refused(r)) {
      pthread_mutex_unlock(&syncMu);
      return r;
    }
    if (st == 1)
      log_refused("helper", uri);
  }
  int left = timeoutMs - (int)(SDL_GetTicks() - t0);
  if (left < 500)
    left = 500;
  pthread_mutex_lock(&callMu);
  char *o = own_call(uri, payload, left);
  pthread_mutex_unlock(&callMu);
  if (o && refused(o))
    log_refused("own handle", uri);
  if (o && (!r || !refused(o))) {
    free(r);
    r = o;
  } else
    free(o); /* the better of the two answers */
  pthread_mutex_unlock(&syncMu);
  return r;
}
int plat_luna_send(const char *uri, const char *payload) {
  if (helpers()) {
    HCtx *h = calloc(1, sizeof *h);
    if (h) {
      h->cb = h_drop;
      h->pub = 1;
      if (!hCall(uri, payload, h))
        return 1;
      free(h);
    }
  }
  pthread_mutex_lock(&callMu);
  int ok = 0;
  if (setup()) {
    LSErr e;
    memset(&e, 0, sizeof e);
    if (lsErrInit)
      lsErrInit(&e);
    unsigned long tok = 0;
    ok = lsCallOne(bus, uri, payload, on_drop, NULL, &tok, &e);
    if (!ok)
      fprintf(stderr, "[luna] call to %s failed (code %d)\n", uri, e.error_code);
    err_reset(&e);
  }
  pthread_mutex_unlock(&callMu);
  return ok;
}

/* Subscription callbacks belong to the main thread. Each registration has a unique handle, so queued
   replies and late transport callbacks cannot target a new subscriber that reused the same slot. */
#define SUBS 4
typedef struct HSub {
  HCtx h; /* first: the helper passes this address to its callbacks */
  unsigned long handle;
  struct HSub *next;
} HSub;
/* One small context per canceled helper subscription remains reachable until process exit.
   Helper unregister has no callback-quiescence guarantee. Slot reuse changes the handle while
   this context stays valid for a callback the helper may already have dispatched. */
static HSub *retiredHelpers;
static struct {
  unsigned long handle, token;
  PlatLunaCb cb;
  void *ud;
  HSub *helper;
} subs[SUBS];
typedef struct QMsg {
  unsigned long handle;
  char *p;
  struct QMsg *next;
} QMsg;
static QMsg *qHead, *qTail;
static pthread_mutex_t qMu = PTHREAD_MUTEX_INITIALIZER;
static unsigned long nextHandle;

static void queue_reply(unsigned long handle, const char *payload) { /* qMu held */
  if (!handle)
    return;
  QMsg *q = calloc(1, sizeof *q);
  if (!q)
    return;
  q->p = strdup(payload ? payload : "");
  if (!q->p) {
    free(q);
    return;
  }
  q->handle = handle;
  if (qTail)
    qTail->next = q;
  else
    qHead = q;
  qTail = q;
}

static bool on_sub(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  pthread_mutex_lock(&qMu);
  queue_reply((unsigned long)(uintptr_t)u, lsPayload(m));
  pthread_mutex_unlock(&qMu);
  return true;
}

static bool h_sub(LSHandle *h, LSMessage *m, void *u) {
  (void)h;
  HSub *sub = u;
  pthread_mutex_lock(&qMu);
  if (sub->handle)
    queue_reply(sub->handle, hMsg(m));
  pthread_mutex_unlock(&qMu);
  return true;
}

unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  int i = 0;
  while (i < SUBS && subs[i].handle)
    i++;
  if (i == SUBS || !cb)
    return 0;
  unsigned long handle = ++nextHandle;
  if (!handle)
    handle = ++nextHandle;
  subs[i].cb = cb;
  subs[i].ud = ud;
  if (helpers()) {
    HSub *s = calloc(1, sizeof *s);
    if (s) {
      s->h.cb = h_sub;
      s->h.multiple = 1;
      s->h.pub = 1;
      s->handle = handle;
      if (!hCall(uri, payload, &s->h)) {
        subs[i].helper = s;
        subs[i].handle = handle;
        return handle;
      }
      free(s);
    }
  }
  pthread_mutex_lock(&callMu);
  if (!setup() || !lsCall) {
    pthread_mutex_unlock(&callMu);
    return 0;
  }
  LSErr e = { 0 };
  if (lsErrInit)
    lsErrInit(&e);
  unsigned long tok = 0;
  if (!lsCall(bus, uri, payload, on_sub, (void *)(uintptr_t)handle, &tok, &e) || !tok) {
    fprintf(stderr, "[luna] call to %s failed (code %d)\n", uri, e.error_code);
    err_reset(&e);
    pthread_mutex_unlock(&callMu);
    return 0;
  }
  err_reset(&e);
  subs[i].handle = handle;
  subs[i].token = tok;
  pthread_mutex_unlock(&callMu);
  return handle;
}

void plat_luna_cancel(unsigned long handle) {
  if (!handle)
    return;
  for (int i = 0; i < SUBS; i++) {
    if (subs[i].handle != handle)
      continue;
    subs[i].handle = 0;
    HSub *s = subs[i].helper;
    subs[i].helper = NULL;
    if (s) {
      pthread_mutex_lock(&qMu);
      s->handle = 0;
      pthread_mutex_unlock(&qMu);
      if (hUnreg)
        hUnreg(&s->h);
      /* The helper does not expose a quiescence guarantee. Keep its small retired context alive
         so a callback already dispatched can exit safely, even when this slot has been reused. */
      s->next = retiredHelpers;
      retiredHelpers = s;
    } else {
      pthread_mutex_lock(&callMu);
      if (lsCallCancel) {
        LSErr e = { 0 };
        if (lsErrInit)
          lsErrInit(&e);
        lsCallCancel(bus, subs[i].token, &e);
        err_reset(&e);
      }
      pthread_mutex_unlock(&callMu);
    }
    return;
  }
}

void plat_luna_pump(void) {
  if (!pthread_mutex_trylock(&callMu)) {
    if (bus && ctx)
      for (int n = 0; n < 8 && gCtxIter(ctx, 0); n++) {
      }
    pthread_mutex_unlock(&callMu);
  }
  pthread_mutex_lock(&qMu);
  QMsg *q = qHead;
  qHead = qTail = NULL;
  pthread_mutex_unlock(&qMu);
  while (q) {
    QMsg *n = q->next;
    for (int i = 0; i < SUBS; i++)
      if (subs[i].handle == q->handle) {
        subs[i].cb(q->p, subs[i].ud);
        break;
      }
    free(q->p);
    free(q);
    q = n;
  }
}
