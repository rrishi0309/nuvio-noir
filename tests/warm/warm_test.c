#include "core/warm.h"
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int playing, starts, cancels, visited;
static unsigned scope = 1;
static double now;
static StreamPartCb part;
static BestDoneCb done;
static void *job;
static Stream file = { .url = "https://example.com/stream" };

int player_open(void) { return playing; }
double app_now(void) { return now; }
unsigned sb_stream_scope(void) { return scope; }
unsigned best_choose_warm(const char *type, const char *vid, int dur, StreamPartCb p, BestDoneCb d, void *ud) {
  assert(!strcmp(type, "movie") && vid[0] && dur == 110);
  part = p; done = d; job = ud;
  return (unsigned)++starts;
}
void best_choose_cancel(unsigned tok) { assert(tok == (unsigned)starts); cancels++; }
static void reply(int idx, int n, void *ud) {
  StreamGroup g = { .name = "Example", .items = malloc(sizeof *g.items), .n = n };
  *g.items = file; part(&g, idx, ud);
}
static void visit(const StreamGroup *g, int gi, void *ud) {
  (void)ud;
  assert(!strcmp(g->name, "Example") && (gi == 2 || gi == 4));
  if (g->n) assert(!strcmp(g->items[0].url, file.url));
  visited++;
}
int main(void) {
  WarmInfo info;
  playing = 1; warm_start("movie", "a", 110); assert(starts == 0);
  playing = 0; warm_start("movie", "a", 110); warm_start("movie", "b", 110); assert(starts == 1);
  assert(warm_info("movie", "a", &info) && info.checking && !info.pick);
  assert(!warm_info("movie", "b", &info));
  reply(2, 1, job); reply(4, 0, job);
  done(&file, NULL, job);
  assert(warm_info("movie", "a", &info) && !info.checking && info.count == 1 && info.pick);
  assert(warm_sources("movie", "a", visit, NULL) == ((1ull << 2) | (1ull << 4)) && visited == 2);
  now = 1799; warm_start("movie", "a", 110); assert(starts == 1);
  now = 1800; warm_tick(); assert(!warm_info("movie", "a", &info));
  warm_start("movie", "a", 110); assert(starts == 2);
  void *old = job;
  playing = 1; warm_tick(); assert(cancels == 1);
  playing = 0; warm_start("movie", "a", 110); assert(starts == 3);
  reply(4, 1, old); done(&file, NULL, old);
  assert(warm_info("movie", "a", &info) && info.checking && !info.count && !info.pick);
  reply(2, 1, job);
  assert(warm_sources("movie", "a", visit, NULL) == (1ull << 2) && visited == 3 && cancels == 2);
  warm_start("movie", "b", 110); assert(starts == 4);
  scope++; warm_tick(); assert(cancels == 3 && !warm_info("movie", "b", &info));
  warm_start("movie", "b", 110); assert(starts == 5);
  done(NULL, NULL, job); assert(!warm_info("movie", "b", &info));
  warm_start("movie", "c", 110); assert(starts == 6);
  warm_cancel(); assert(cancels == 4 && !warm_info("movie", "c", &info));
  puts("Warm sources passed");
}
