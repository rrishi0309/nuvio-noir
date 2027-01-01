#include "ui/gfxtiming.h"
#include "ui/gl.h"
#include <SDL2/SDL.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
  double work[300], peak, gpuTotal, gpuMax;
  int n, samples, disjoint;
  char scene[20];
} window;

/* SDL-owned GLES contexts with video on a separate plane. Never time a movie texture
   (video_frame_under) as UI drawing. The recording GL test runs on desktop headers too. */
#if (SB_GL_ES && !SB_PLAT_GL && !SB_VIDEO_UNDER) || SB_GFX_TIMER_TEST
enum {
  ELAPSED = 0x88BF, COUNTER_BITS = 0x8864, CURRENT_QUERY = 0x8865, RESULT = 0x8866,
  AVAILABLE = 0x8867, DISJOINT = 0x8FBB
};
static struct {
  void (*gen)(GLsizei, GLuint *);
  void (*del)(GLsizei, const GLuint *);
  void (*query)(GLenum, GLenum, GLint *);
  void (*begin)(GLenum, GLuint);
  void (*end)(GLenum);
  void (*available)(GLuint, GLenum, GLuint *);
  void (*result)(GLuint, GLenum, uint64_t *);
  GLuint id;
  int active, pending, delay;
} timer;

static int has_timer(const char *list) {
  const char name[] = "GL_EXT_disjoint_timer_query";
  size_t n = sizeof name - 1;
  if (list)
    for (const char *p = list; (p = strstr(p, name)); p += n)
      if ((p == list || p[-1] == ' ') && (!p[n] || p[n] == ' '))
        return 1;
  return 0;
}

void gfx_timing_init(void) {
  const char *enable = getenv("SB_GPU_TIMER");
  /* Development only. On a webOS TV with a Mali-G52 these queries led to a GPU page fault (a write to
     address 0), and the picture stayed frozen until the app restarted. */
  if (!enable || strcmp(enable, "1"))
    return;
  if (!has_timer((const char *)glGetString(GL_EXTENSIONS)))
    return;
  timer.gen = SDL_GL_GetProcAddress("glGenQueriesEXT");
  timer.del = SDL_GL_GetProcAddress("glDeleteQueriesEXT");
  timer.query = SDL_GL_GetProcAddress("glGetQueryivEXT");
  timer.begin = SDL_GL_GetProcAddress("glBeginQueryEXT");
  timer.end = SDL_GL_GetProcAddress("glEndQueryEXT");
  timer.available = SDL_GL_GetProcAddress("glGetQueryObjectuivEXT");
  timer.result = SDL_GL_GetProcAddress("glGetQueryObjectui64vEXT");
  if (!timer.gen || !timer.del || !timer.query || !timer.begin || !timer.end || !timer.available || !timer.result)
    return;
  GLint bits = 0;
  timer.query(ELAPSED, COUNTER_BITS, &bits);
  if (bits >= 30)
    timer.gen(1, &timer.id);
}

void gfx_timing_close(void) {
  if (timer.id) {
    gfx_timing_end();
    timer.del(1, &timer.id);
  }
  memset(&timer, 0, sizeof timer);
}

void gfx_timing_begin(void) {
  /* One query every eight draws at most. Leave the object alone until a later
     frame, and abandon timing if the driver never makes a result available. */
  if (!timer.id || timer.active)
    return;
  if (timer.delay) {
    timer.delay--;
    return;
  }
  GLint disjoint = 1;
  if (timer.pending) {
    GLuint ready = 0;
    timer.available(timer.id, AVAILABLE, &ready);
    if (!ready) {
      if (++timer.pending > 120)
        gfx_timing_close();
      return;
    }
    glGetIntegerv(DISJOINT, &disjoint);
    if (disjoint)
      window.disjoint++;
    else {
      uint64_t ns = UINT64_MAX;
      timer.result(timer.id, RESULT, &ns);
      if (ns != UINT64_MAX) {
        double ms = ns / 1e6;
        window.gpuTotal += ms;
        if (ms > window.gpuMax)
          window.gpuMax = ms;
        window.samples++;
      }
    }
    timer.pending = 0;
  } else
    glGetIntegerv(DISJOINT, &disjoint); /* clear stale status before the first sample */
  GLint current = -1;
  timer.query(ELAPSED, CURRENT_QUERY, &current);
  if (current != 0) {
    gfx_timing_close();
    return;
  }
  timer.begin(ELAPSED, timer.id);
  timer.query(ELAPSED, CURRENT_QUERY, &current);
  if ((GLuint)current != timer.id) {
    gfx_timing_close();
    return;
  }
  timer.active = 1;
}

void gfx_timing_end(void) {
  if (!timer.active)
    return;
  timer.end(ELAPSED);
  timer.active = 0;
  timer.pending = 1;
  timer.delay = 7;
}
#else
void gfx_timing_init(void) {}
void gfx_timing_close(void) {}
void gfx_timing_begin(void) {}
void gfx_timing_end(void) {}
#endif

void gfx_timing_work(double ms, const char *scene) {
  if (!(ms >= 0) || window.n >= (int)(sizeof window.work / sizeof *window.work))
    return;
  if (!window.n || ms > window.peak) {
    window.peak = ms;
    snprintf(window.scene, sizeof window.scene, "%s", scene);
  }
  window.work[window.n++] = ms;
}

static int ascending(const void *a, const void *b) {
  double x = *(const double *)a, y = *(const double *)b;
  return (x > y) - (x < y);
}

void gfx_timing_report(char *out, size_t cap) {
  char gpu[80] = "n/a";
  if (window.samples)
    snprintf(gpu, sizeof gpu, "avg/max %.2f/%.2f ms n=%d", window.gpuTotal / window.samples, window.gpuMax,
             window.samples);
  qsort(window.work, window.n, sizeof *window.work, ascending);
  int rank = (window.n * 99 + 99) / 100;
  snprintf(out, cap, "UI work p99/max %.1f/%.1f ms (%s), UI GPU %s%s", rank ? window.work[rank - 1] : 0,
           window.peak, window.n ? window.scene : "-", gpu, window.disjoint ? " (disjoint skipped)" : "");
  memset(&window, 0, sizeof window);
}
