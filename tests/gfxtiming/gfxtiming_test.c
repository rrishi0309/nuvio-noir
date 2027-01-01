#include "ui/gfxtiming.h"
#include "ui/gl.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *extensions, *missing;
static int bits = 64, allocFail, beginFail, readFail, disjoint, ready;
static int extensionReads, created, deleted, current, begins, ends, polls, reads;
static uint64_t ns;

const GLubyte *glGetString(GLenum name) {
  assert(name == GL_EXTENSIONS);
  extensionReads++;
  return (const GLubyte *)extensions;
}
void glGetIntegerv(GLenum name, GLint *v) {
  assert(name == 0x8FBB);
  *v = disjoint;
  disjoint = 0;
}
static void gen(GLsizei n, GLuint *id) {
  assert(n == 1);
  if (!allocFail) {
    created++;
    *id = 42;
  }
}
static void del(GLsizei n, const GLuint *id) {
  assert(n == 1 && *id == 42 && current != 42);
  deleted++;
}
static void query(GLenum target, GLenum name, GLint *v) {
  assert(target == 0x88BF && (name == 0x8864 || name == 0x8865));
  *v = name == 0x8864 ? bits : current;
}
static void begin(GLenum target, GLuint id) {
  assert(target == 0x88BF && id == 42 && current == 0);
  if (!beginFail) {
    current = id;
    begins++;
  }
}
static void end(GLenum target) {
  assert(target == 0x88BF && current == 42);
  current = 0;
  ends++;
}
static void available(GLuint id, GLenum name, GLuint *v) {
  assert(id == 42 && name == 0x8867 && current == 0);
  polls++;
  *v = ready;
}
static void result(GLuint id, GLenum name, uint64_t *v) {
  assert(id == 42 && name == 0x8866 && current == 0 && ready && !disjoint);
  reads++;
  if (!readFail)
    *v = ns;
}

void *SDL_GL_GetProcAddress(const char *name) {
  if (missing && !strcmp(missing, name))
    return NULL;
  if (!strcmp(name, "glGenQueriesEXT"))
    return gen;
  if (!strcmp(name, "glDeleteQueriesEXT"))
    return del;
  if (!strcmp(name, "glGetQueryivEXT"))
    return query;
  if (!strcmp(name, "glBeginQueryEXT"))
    return begin;
  if (!strcmp(name, "glEndQueryEXT"))
    return end;
  if (!strcmp(name, "glGetQueryObjectuivEXT"))
    return available;
  if (!strcmp(name, "glGetQueryObjectui64vEXT"))
    return result;
  return NULL;
}

static void draw(int frames) {
  for (int i = 0; i < frames; i++) {
    gfx_timing_begin();
    gfx_timing_end();
  }
}
static char out[160];
static void unavailable(void) {
  gfx_timing_init();
  draw(30);
  gfx_timing_report(out, sizeof out);
  assert(strstr(out, "UI GPU n/a") && !begins && !ends && !reads && !polls);
  gfx_timing_close();
  assert(created == deleted);
}
int main(void) {
  setenv("SB_GPU_TIMER", "0", 1);
  unavailable();
  assert(!extensionReads);
  unsetenv("SB_GPU_TIMER"); /* off unless asked for: the queries froze the picture on a Mali-G52 TV */
  extensions = "GL_EXT_disjoint_timer_query";
  unavailable();
  assert(!extensionReads);
  extensions = NULL;
  setenv("SB_GPU_TIMER", "1", 1);
  unavailable(); /* null extension list */
  extensions = "GL_EXT_disjoint_timer_query2 XGL_EXT_disjoint_timer_query";
  unavailable();
  extensions = "GL_EXT_a GL_EXT_disjoint_timer_query GL_EXT_b";
  missing = "glGetQueryObjectui64vEXT";
  unavailable();
  missing = NULL;
  bits = 0;
  unavailable();
  bits = 64;
  allocFail = 1;
  unavailable();
  allocFail = 0;
  assert(!created);
  current = 7; /* leave another user's active timer alone */
  unavailable();
  assert(current == 7);
  current = 0;
  beginFail = 1;
  unavailable();
  beginFail = 0;

  disjoint = 1; /* stale from before the first query */
  gfx_timing_init();
  draw(8);
  assert(!disjoint && begins == 1 && ends == 1 && !polls);
  draw(3);
  assert(polls == 3 && !reads && begins == 1);
  ready = 1;
  disjoint = 1;
  draw(1);
  assert(!disjoint && polls == 4 && !reads && begins == 2);
  gfx_timing_report(out, sizeof out);
  assert(strstr(out, "n/a (disjoint skipped)"));
  readFail = 1;
  draw(8);
  gfx_timing_report(out, sizeof out);
  assert(strstr(out, "n/a") && !strstr(out, "disjoint"));
  readFail = 0;
  ns = 2500000;
  draw(8);
  ns = UINT64_C(5000000000); /* exercise the high word */
  draw(8);
  for (int i = 300; i > 0; --i)
    gfx_timing_work(i, i == 300 ? "seek" : "home");
  gfx_timing_report(out, sizeof out);
  assert(strstr(out, "p99/max 297.0/300.0 ms (seek)") && strstr(out, "UI GPU avg/max 2501.25/5000.00 ms n=2"));
  gfx_timing_work(7.25, "sources");
  gfx_timing_report(out, sizeof out);
  assert(strstr(out, "(sources), UI GPU n/a"));
  ready = 0;
  int before = polls;
  draw(200);
  assert(polls - before == 120 && created == deleted && begins == ends);
  gfx_timing_close();
  assert(created == deleted);
  gfx_timing_init();
  draw(1);
  gfx_timing_close(); /* pending result at shutdown: never wait */
  assert(created == deleted && begins == ends && polls - before == 120);
  puts("gfxtiming: ok");
  return 0;
}
