#include "core/prefetch.h"
extern double app_now(void);
#include <stdint.h>

static struct {
  unsigned id, generation;
  NetCb cb;
  void *ud;
} jobs[PREFETCH_REQUESTS];
static double sent[PREFETCH_REQUESTS];
static int nSent, nextSent;
static unsigned generation;

static void on_done(int status, const unsigned char *body, size_t len, void *ud) {
  unsigned token = (unsigned)(uintptr_t)ud;
  unsigned i = token % PREFETCH_REQUESTS;
  if (!jobs[i].id || jobs[i].generation != token / PREFETCH_REQUESTS)
    return;
  NetCb cb = jobs[i].cb;
  void *owner = jobs[i].ud;
  jobs[i].id = 0;
  cb(status, body, len, owner);
}

static int has_budget(double now) {
  return nSent < PREFETCH_REQUESTS || now - sent[nextSent] >= 12;
}
static void record_request(double now) {
  sent[nextSent] = now;
  nextSent = (nextSent + 1) % PREFETCH_REQUESTS;
  if (nSent < PREFETCH_REQUESTS)
    nSent++;
}
int prefetch_get(const char *url, size_t maxBody, NetCb cb, void *ud) {
  double now = app_now();
  if (!has_budget(now))
    return 0;
  unsigned i = 0;
  while (i < PREFETCH_REQUESTS && jobs[i].id)
    i++;
  if (i == PREFETCH_REQUESTS)
    return 0;
  generation = generation % (UINT32_MAX / PREFETCH_REQUESTS) + 1;
  jobs[i].generation = generation;
  jobs[i].cb = cb;
  jobs[i].ud = ud;
  unsigned token = generation * PREFETCH_REQUESTS + i;
  void *tag = (void *)(uintptr_t)token;
  jobs[i].id = net_get_bg_max(url, 5000, maxBody, on_done, tag);
  if (!jobs[i].id)
    return 0;
  record_request(now);
  return 1;
}

unsigned prefetch_addon(const char *url, size_t maxBody, NetCb cb, void *ud) {
  double now = app_now();
  unsigned id = has_budget(now) ? net_addon_get(url, 5000, 1, maxBody, cb, ud) : 0;
  if (id)
    record_request(now);
  return id;
}

void prefetch_cancel(void) {
  for (int i = 0; i < PREFETCH_REQUESTS; i++)
    if (jobs[i].id) {
      unsigned id = jobs[i].id;
      jobs[i].id = 0;
      net_cancel(id);
    }
}
