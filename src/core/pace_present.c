#include "core/pace_present.h"
#include <stdio.h>
#include <string.h>

#if SB_WEBOS
#include <dlfcn.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

#ifndef SB_PRESENT_TEST
enum { PACE_PRESENT_BINS = 513 };
typedef struct {
  unsigned hist[PACE_PRESENT_BINS];
  unsigned count;
} PaceHistogram;
#define PACE_LOCAL static
#else
#define PACE_LOCAL
#endif

PACE_LOCAL void pace_hist_add(PaceHistogram *h, double ms) {
  if (!(ms >= 0))
    return;
  unsigned b = ms >= 128 ? PACE_PRESENT_BINS - 1 : (unsigned)(ms * 4 + 0.5);
  h->hist[b]++;
  h->count++;
}
PACE_LOCAL double pace_hist_pct(const PaceHistogram *h, unsigned pct) {
  if (!h->count)
    return 0;
  unsigned want = (h->count * pct + 99) / 100;
  for (unsigned i = 0; i < PACE_PRESENT_BINS; i++) {
    if (want <= h->hist[i])
      return i / 4.0;
    want -= h->hist[i];
  }
  return 128;
}
PACE_LOCAL unsigned pace_missed(double interval, double period) {
  if (!(period > 0 && interval > period * 1.5))
    return 0;
  double periods = interval / period;
  return periods < 1000 ? (unsigned)(periods + 0.5) - 1 : 999;
}

static struct {
  PaceScene scene;
  PaceClock clock;
  double period, lastSwap;
  PaceHistogram submit, draw, swap, wait, shown;
  unsigned submitMiss, shownMiss, reported, invalid, unresolved;
} s;

#if SB_WEBOS
/* Use EGL's display-present timestamp when the SDL-owned EGL surface provides it.
   No Wayland queue access, extra commit, wait or inference from swap return. */
static struct {
  void *lib;
  PFNEGLGETCURRENTDISPLAYPROC display;
  PFNEGLGETCURRENTSURFACEPROC surface;
  PFNEGLQUERYSTRINGPROC extensions;
  PFNEGLSURFACEATTRIBPROC attrib;
  PFNEGLGETPROCADDRESSPROC proc;
  PFNEGLGETFRAMETIMESTAMPSANDROIDPROC get;
  PFNEGLGETNEXTFRAMEIDANDROIDPROC next;
  EGLDisplay dpy;
  EGLSurface surf;
  int supported;
} egl;

#define PENDING 16
static EGLuint64KHR ids[PENDING];
static unsigned head, pending;
static EGLnsecsANDROID lastShown;
static const EGLint presentTime = EGL_DISPLAY_PRESENT_TIME_ANDROID;

static int has_extension(const char *list, const char *name) {
  size_t len = strlen(name);
  if (list)
    for (const char *p = list; (p = strstr(p, name)); p += len)
      if ((p == list || p[-1] == ' ') && (!p[len] || p[len] == ' '))
        return 1;
  return 0;
}
static void present_surface(void) {
  if (!egl.display || !egl.surface || !egl.extensions || !egl.attrib || !egl.proc)
    return;
  EGLDisplay dpy = egl.display();
  EGLSurface surf = egl.surface(EGL_DRAW);
  if (dpy == egl.dpy && surf == egl.surf)
    return;
  s.unresolved += pending;
  pending = head = 0;
  lastShown = 0;
  s.lastSwap = 0;
  egl.dpy = dpy;
  egl.surf = surf;
  egl.supported = 0;
  if (dpy == EGL_NO_DISPLAY || surf == EGL_NO_SURFACE ||
      !has_extension(egl.extensions(dpy, EGL_EXTENSIONS), "EGL_ANDROID_get_frame_timestamps"))
    return;
  PFNEGLGETFRAMETIMESTAMPSUPPORTEDANDROIDPROC supported =
      (PFNEGLGETFRAMETIMESTAMPSUPPORTEDANDROIDPROC)egl.proc("eglGetFrameTimestampSupportedANDROID");
  egl.get = (PFNEGLGETFRAMETIMESTAMPSANDROIDPROC)egl.proc("eglGetFrameTimestampsANDROID");
  egl.next = (PFNEGLGETNEXTFRAMEIDANDROIDPROC)egl.proc("eglGetNextFrameIdANDROID");
  egl.supported = supported && egl.get && egl.next && supported(dpy, surf, presentTime) &&
                  egl.attrib(dpy, surf, EGL_TIMESTAMPS_ANDROID, EGL_TRUE);
}
static void present_poll(void) {
  if (!egl.supported)
    return;
  for (unsigned i = 0; i < 4 && pending; i++) {
    EGLnsecsANDROID t;
    EGLBoolean ok = egl.get(egl.dpy, egl.surf, ids[head], 1, &presentTime, &t);
    if (ok && t == EGL_TIMESTAMP_PENDING_ANDROID && pending < PENDING)
      break;
    if (ok && t > 0) {
      s.reported++;
      if (lastShown && t > lastShown) {
        double ms = (t - lastShown) / 1000000.0;
        pace_hist_add(&s.shown, ms);
        if (s.clock != PACE_CALIBRATING)
          s.shownMiss += pace_missed(ms, s.period);
      }
      lastShown = t;
    } else if (ok && t == EGL_TIMESTAMP_INVALID_ANDROID) {
      s.invalid++;
    } else {
      s.unresolved++;
      lastShown = 0;
    }
    head = (head + 1) % PENDING;
    pending--;
  }
}
#endif

void pace_present_init(void) {
#if SB_WEBOS
  egl.lib = dlopen("libEGL.so.1", RTLD_LAZY | RTLD_LOCAL);
  if (!egl.lib)
    egl.lib = dlopen("libEGL.so", RTLD_LAZY | RTLD_LOCAL);
  if (egl.lib) {
    egl.display = (PFNEGLGETCURRENTDISPLAYPROC)dlsym(egl.lib, "eglGetCurrentDisplay");
    egl.surface = (PFNEGLGETCURRENTSURFACEPROC)dlsym(egl.lib, "eglGetCurrentSurface");
    egl.extensions = (PFNEGLQUERYSTRINGPROC)dlsym(egl.lib, "eglQueryString");
    egl.attrib = (PFNEGLSURFACEATTRIBPROC)dlsym(egl.lib, "eglSurfaceAttrib");
    egl.proc = (PFNEGLGETPROCADDRESSPROC)dlsym(egl.lib, "eglGetProcAddress");
  }
#endif
}

static void print_hist(const char *label, const PaceHistogram *h) {
  if (h->count)
    fprintf(stderr, " %s=%.2f/%.2f/%.2f", label, pace_hist_pct(h, 50), pace_hist_pct(h, 95), pace_hist_pct(h, 99));
}
static void report(void) {
  if (!s.draw.count)
    return;
  static const char *const scenes[] = { "boot", "home-active", "home-idle", "ui", "preview", "player", "resume" };
  static const char *const clocks[] = { "software", "swap", "probe" };
  fprintf(stderr, "[present] %s %s target=%.2fms n=%u p50/95/99ms(cap128)",
          scenes[s.scene], clocks[s.clock], s.period, s.draw.count);
  print_hist("swap-interval", &s.submit);
  print_hist("draw", &s.draw);
  print_hist("swap", &s.swap);
  print_hist("pace-wait", &s.wait);
#if SB_WEBOS
  if (egl.supported || s.reported || s.invalid) {
    print_hist("display-interval", &s.shown);
    fprintf(stderr, " egl-presented=%u invalid=%u unresolved=%u", s.reported, s.invalid, s.unresolved + pending);
  } else
#endif
    fprintf(stderr, " display=unavailable");
  if (s.clock != PACE_CALIBRATING) {
    fprintf(stderr, " swap-missed-est=%u", s.submitMiss);
    if (s.shown.count)
      fprintf(stderr, " display-missed-est=%u", s.shownMiss);
  }
  fputc('\n', stderr);
}
void pace_present_gap(void) {
#if SB_WEBOS
  present_poll();
#endif
  report();
  memset(&s, 0, sizeof s);
#if SB_WEBOS
  head = pending = 0;
  lastShown = 0;
#endif
}
void pace_present_begin(PaceScene scene, PaceClock clock, double period) {
#if SB_WEBOS
  present_surface();
#endif
  if (s.draw.count && (s.draw.count >= 600 || s.scene != scene || s.clock != clock || s.period != period))
    pace_present_gap();
  s.scene = scene;
  s.clock = clock;
  s.period = period;
#if SB_WEBOS
  present_poll();
  if (egl.supported && pending < PENDING) {
    if (egl.next(egl.dpy, egl.surf, &ids[(head + pending) % PENDING]))
      pending++;
    else
      s.unresolved++;
  }
#endif
}
void pace_present_end(double swapEnd, double draw, double swap, double wait) {
  pace_hist_add(&s.draw, draw);
  pace_hist_add(&s.swap, swap);
  pace_hist_add(&s.wait, wait);
  if (s.lastSwap && swapEnd > s.lastSwap) {
    double interval = swapEnd - s.lastSwap;
    pace_hist_add(&s.submit, interval);
    if (s.clock != PACE_CALIBRATING)
      s.submitMiss += pace_missed(interval, s.period);
  }
  s.lastSwap = swapEnd;
}
