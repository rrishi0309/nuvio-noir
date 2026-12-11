#include "core/warm.h"
#include "core/app.h"
#include "screens/player.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WARM_TTL (30 * 60)
#define WARM_SLOTS 3
typedef struct {
  char type[16], vid[SB_VID];
  unsigned scope;
  int count, hasPick;
  double expires;
  Stream pick;
  StreamGroup groups[WARM_GROUPS];
  unsigned long long answered;
} WarmEntry;
static WarmEntry kept[WARM_SLOTS], *pending;
static unsigned serial, tok;

static void clear(WarmEntry *e) {
  for (int i = 0; i < WARM_GROUPS; i++) free(e->groups[i].items);
  memset(e, 0, sizeof *e);
}
void warm_cancel(void) {
  if (!pending) return;
  best_choose_cancel(tok); clear(pending); pending = NULL; tok = 0;
}
void warm_tick(void) {
  unsigned scope = sb_stream_scope();
  if (pending && (player_open() || pending->scope != scope)) warm_cancel();
  double now = app_now();
  for (int i = 0; i < WARM_SLOTS; i++) {
    WarmEntry *e = &kept[i];
    if (e != pending && e->expires && (e->expires <= now || e->scope != scope)) clear(e);
  }
}
static WarmEntry *find(const char *type, const char *vid) {
  unsigned scope = sb_stream_scope(); double now = app_now();
  for (int i = 0; i < WARM_SLOTS; i++) {
    WarmEntry *e = &kept[i];
    if ((e == pending || e->expires > now) && e->scope == scope && !strcmp(e->type, type) && !strcmp(e->vid, vid)) return e;
  }
  return NULL;
}
static void on_part(StreamGroup *g, int i, void *ud) {
  if (!pending || (unsigned)(uintptr_t)ud != serial || i < 0 || i >= WARM_GROUPS || (pending->answered & (1ull << i))) {
    free(g->items); return;
  }
  pending->groups[i] = *g; pending->answered |= 1ull << i; pending->count += g->n;
}
static void on_done(const Stream *s, const BestRate *rate, void *ud) {
  (void)rate;
  if (!pending || (unsigned)(uintptr_t)ud != serial) return;
  if (!pending->answered || player_open() || pending->scope != sb_stream_scope()) { clear(pending); pending = NULL; tok = 0; return; }
  if (s) { pending->pick = *s; pending->hasPick = 1; }
  pending->expires = app_now() + WARM_TTL;
  pending = NULL; tok = 0;
}
void warm_start(const char *type, const char *vid, int durMin) {
  warm_tick();
  if (pending || player_open() || !*type || !*vid || strlen(type) >= sizeof kept[0].type || strlen(vid) >= sizeof kept[0].vid || find(type, vid)) return;
  WarmEntry *e = &kept[0]; for (int i = 1; i < WARM_SLOTS; i++) if (kept[i].expires < e->expires) e = &kept[i];
  clear(e); e->scope = sb_stream_scope(); snprintf(e->type, sizeof e->type, "%s", type); snprintf(e->vid, sizeof e->vid, "%s", vid);
  pending = e; unsigned request = best_choose_warm(type, vid, durMin, on_part, on_done, (void *)(uintptr_t)++serial);
  if (pending) tok = request; /* no matching addon can complete inside best_choose_warm() */
}
int warm_info(const char *type, const char *vid, WarmInfo *out) {
  WarmEntry *e = find(type, vid);
  *out = (WarmInfo){0}; if (!e) return 0;
  out->count = e->count; out->checking = e == pending; out->pick = e->hasPick ? &e->pick : NULL;
  return 1;
}
unsigned long long warm_sources(const char *type, const char *vid, WarmPartCb cb, void *ud) {
  WarmEntry *e = find(type, vid); unsigned long long mask = e ? e->answered : 0;
  if (e && cb) for (int i = 0; i < WARM_GROUPS; i++) if (mask & (1ull << i)) cb(&e->groups[i], i, ud);
  warm_cancel();
  return mask;
}
