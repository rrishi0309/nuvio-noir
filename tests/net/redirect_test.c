/* Account and addon requests through the production libcurl wrappers. */
#include "core/net.h"
#include <SDL2/SDL.h>
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "../../src/core/hproxy.c"

const char *plat_device_name(void) { return "fixture"; }
const char *update_current(void) { return "0.0.0"; }
void plat_thread_background(int nice) { (void)nice; }
int plat_mem_total_mb(void) { return 1024; }
int plat_mem_free_mb(void) {
  return 256;
}
char *SDL_GetBasePath(void) {
  abort();
}
void SDL_free(void *p) {
  free(p);
}
void SDL_Delay(Uint32 ms) {
  (void)ms;
}
Uint32 SDL_GetTicks(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (Uint32)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

static void response(int status, const unsigned char *body, size_t len, void *ud) {
  (void)body; (void)len;
  *(int *)ud = status;
}

static void wait_status(int *status, int expected) {
  for (int i = 0; *status == -2 && i < 500; i++) {
    net_pump();
    usleep(10000);
  }
  assert(*status == expected);
}

static void headers(const char *line, void *ud) { (void)line; (void)ud; }
static int data(const unsigned char *p, size_t len, void *ud) {
  (void)p; (void)len; (void)ud;
  return 1;
}

static void conversion_redirects(const char *host) {
  int stopped = 0, weak = 0;
  unsigned char bytes[256] = { 0 };
  long got;
  Reader r = { .net = net_range_new(),
               .ringSz = sizeof bytes,
               .ring = bytes,
               .stop = &stopped,
               .dead = &stopped,
               .lk = PTHREAD_MUTEX_INITIALIZER,
               .cv = PTHREAD_COND_INITIALIZER };
  assert(r.net);
  snprintf(r.url, sizeof r.url, "%s/range", host);
  assert(rd_fetch(&r, 0, 64, 1, 0, &got, &weak) == 1 && got == 64 && r.havePrefix && r.cdn[0]);
  assert(r.size == 90000000000LL && !weak);
  r.start = 74368048960LL;
  r.len = 0;
  assert(rd_fetch(&r, r.start, 64, 1, 0, &got, &weak) == 1 && got == 64 && weak && !r.inputError);
  assert(strstr(r.cdn, "/new") && r.len == 64 && r.ring[r.start % r.ringSz] == 'V');
  r.len = 0;
  r.cdn[0] = 0;
  for (int i = 0; i < 2; i++) {
    r.changed = 0; /* a new reader for each invalid replacement */
    snprintf(r.url, sizeof r.url, "%s/wrong-%s", host, i ? "size" : "prefix");
    assert(rd_fetch(&r, r.start, 64, 1, 0, &got, &weak) == -1);
    assert(!r.cdn[0] && !got && !r.len && r.size == 90000000000LL);
    assert(r.inputError == NR_CHANGED && r.inputHttp == 206);
    assert(rd_fetch(&r, r.start, 64, 1, 0, &got, &weak) == -1 && !got && r.changed);
  }
  r.changed = r.havePrefix = 0;
  r.start = r.size = 0;
  snprintf(r.url, sizeof r.url, "%s/converter-down", host);
  assert(rd_fetch(&r, 0, 64, 1, 0, &got, &weak) == -1);
  assert(!got && !r.len && r.inputError == NR_NET && r.inputHttp == 302);
  unsigned char *b;
  snprintf(r.url, sizeof r.url, "%s/missing?private", host);
  assert(net_range_get(r.net, r.url, 0, 64, &b, &got, NULL, NULL, 3000) == NR_NET);
  assert(strstr(net_range_why(r.net), "no-location") && strstr(net_range_why(r.net), "redirects=0"));
  snprintf(r.url, sizeof r.url, "%s/loop?private", host);
  assert(net_range_get(r.net, r.url, 0, 64, &b, &got, NULL, NULL, 3000) == NR_NET);
  const char *why = net_range_why(r.net);
  assert(strstr(why, "redirect-limit") && strstr(why, "redirects=5") && strstr(why, "location=1"));
  assert(!strstr(why, "private") && !strstr(why, "127.0.0.1"));
  net_range_free(r.net);
  pthread_mutex_destroy(&r.lk);
  pthread_cond_destroy(&r.cv);
}

static void redirected_playback(const char *host, const char *custom) {
  NetRange *net = net_range_new();
  assert(net);
  net_range_strict(net, 1);
  const char *cases[] = { "range", "headers", "down", "denied", "short" };
  for (int i = 0; i < 5; i++) {
    char origin[256], local[128];
    snprintf(origin, sizeof origin, "%s/retry-%s", host, cases[i]);
    assert(hproxy_url(origin, i == 1 ? custom : NULL, NULL, local, sizeof local));
    unsigned char *b = NULL;
    long got;
    int status;
    int result = net_range_get(net, local, 73, 4, &b, &got, NULL, &status, 3000);
    if (i < 2)
      assert(result == NR_OK && status == 206 && got == 4 && !memcmp(b, "film", 4));
    else if (i == 4)
      assert(status == 206 && got < 4);
    else
      assert(result != NR_OK && status == (i == 2 ? 502 : 403));
    free(b);
  }
  net_range_free(net);
}

static void muted_preview(const char *host) {
  NetRange *net = net_range_new();
  assert(net);
  net_range_strict(net, 1);
  char origin[256], local[128], ordinary[128];
  snprintf(origin, sizeof origin, "%s/preview", host);
  assert(hproxy_muted_preview(origin, local, sizeof local));
  assert(hproxy_url(origin, NULL, NULL, ordinary, sizeof ordinary) && strcmp(local, ordinary));
  unsigned char *b;
  long got;
  long long total;
  int status;
  /* Begin in the middle of the audio track declaration before asking for the head. */
  assert(net_range_get(net, local, 61, 2, &b, &got, &total, &status, 3000) == NR_OK);
  assert(status == 206 && got == 2 && !memcmp(b, "re", 2));
  free(b);
  assert(net_range_get(net, local, 0, 160000, &b, &got, &total, &status, 3000) == NR_OK);
  assert(total == 150100 && got == total && !memcmp(b + 24, "trak", 4) && !memcmp(b + 60, "free", 4));
  free(b);
  hproxy_stop_preview();
  assert(net_range_get(net, local, 0, 64, &b, &got, &total, &status, 3000) != NR_OK && status == 404);
  const char *bad[] = { "fragment", "damaged", "audio" };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    snprintf(origin, sizeof origin, "%s/%s", host, bad[i]);
    assert(hproxy_muted_preview(origin, local, sizeof local));
    assert(net_range_get(net, local, 0, 64, &b, &got, &total, &status, 3000) != NR_OK && status == 502);
  }
  hproxy_stop_preview();
  net_range_free(net);
}

int main(int argc, char **argv) {
  assert(argc == 2 && net_init(NULL));
  const char *custom = "Authorization: Bearer fixture\nCookie: example=fixture\nX-Addon: fixture";
  char url[256];
  int status = -2;
  snprintf(url, sizeof url, "%s/account", argv[1]);
  net_account(url, custom, "{\"password\":\"fixture\"}", 25000, response, &status);
  wait_status(&status, 307);

  status = -2;
  snprintf(url, sizeof url, "%s/read", argv[1]);
  net_account(url, custom, NULL, 25000, response, &status);
  wait_status(&status, 308);

  status = -2;
  snprintf(url, sizeof url, "%s/addon", argv[1]);
  net_get_hdr(url, custom, response, &status);
  wait_status(&status, 200);
  assert(net_pipe_sync(url, custom, "0-1", 0, headers, data, NULL, 2) == 200);
  conversion_redirects(argv[1]);
  redirected_playback(argv[1], custom);
  muted_preview(argv[1]);
}
