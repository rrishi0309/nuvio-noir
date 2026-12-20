/* Exercise the production cache-hit path with a player that stops consuming its socket. */
#define main cmaf_proxy_main
#include "cmaf_proxy.c"
#undef main
#include "../../src/core/hproxy.c"
#include <assert.h>

static const char *runError;
static int failing_run(SbdSrc *src, int seg, double from, sbd_write write, void *ud, volatile int *stop, sbd_stats *st,
                       char *err, int cap) {
  (void)src;
  (void)seg;
  (void)from;
  (void)write;
  (void)ud;
  (void)stop;
  (void)st;
  unsigned char b;
  assert(rd_read(&conv->rd, 0, &b, 1) == -1);
  snprintf(err, cap, "%s", runError);
  return -1;
}
static double one_segment(SbdSrc *src, int seg) {
  (void)src;
  (void)seg;
  return 1;
}
static void check_pack_failure(void) {
  static const sbd_api api = { .run = failing_run, .seg_start = one_segment, .seg_dur = one_segment };
  Conv *c = calloc(1, sizeof *c);
  assert(c);
  assert(pthread_mutex_init(&c->runMu, NULL) == 0);
  assert(pthread_mutex_init(&c->rd.lk, NULL) == 0);
  assert(pthread_cond_init(&c->runChanged, NULL) == 0);
  assert(pthread_cond_init(&c->rd.cv, NULL) == 0);
  c->flags = SBD_FMP4 | SBD_MUXED;
  c->info.indexed = c->info.nseg = c->state = c->refs = 1;
  c->rd.pf = 1;
  c->rd.target = 1024;
  c->rd.dead = &c->dead;
  c->rd.stop = &c->stop;
  D = &api;
  conv = c;
  Request q = { .path = "/h/1/0.m4s", .http11 = 1 };
  for (int mux = 0; mux <= 1; mux++) {
    int sockets[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
    ConvOutput out = { .fd = sockets[0] };
    c->rd.pfFail = 1;
    c->rd.inputError = NR_TIMEOUT;
    runError = mux ? "write: Invalid argument" : "read: Input/output error";
    assert(!conv_serve(c, &out, &q));
    char why[160];
    assert(hls_conv_pack_failure(why, sizeof why) == mux);
    assert(hls_conv_stats().cuts == (unsigned)mux + 1);
    if (mux)
      assert(!strcmp(why, runError));
    close(sockets[0]);
    close(sockets[1]);
  }
  hls_conv_stop();
  puts("Converter distinguishes interrupted range reads from mux failures");
}

int main(void) {
  check_pack_failure();
  int sockets[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  int size = 2048;
  assert(setsockopt(sockets[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof size) == 0);
#ifdef SO_NOSIGPIPE
  int one = 1;
  assert(setsockopt(sockets[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one) == 0);
#endif
  Conv *c = calloc(1, sizeof *c);
  assert(c);
  c->id = 1;
  c->state = 1;
  c->refs = 1;
  c->flags = SBD_FMP4;
  c->info.indexed = 1;
  c->info.nseg = 1;
  c->audioSeg[0] = 1;
  c->audio[0].n = AUDIO_FRAG_MAX;
  c->audio[0].b = calloc(1, AUDIO_FRAG_MAX);
  assert(c->audio[0].b);
  assert(pthread_mutex_init(&c->runMu, NULL) == 0);
  assert(pthread_mutex_init(&c->rd.lk, NULL) == 0);
  assert(pthread_cond_init(&c->rd.cv, NULL) == 0);
  assert(pthread_cond_init(&c->runChanged, NULL) == 0);
  conv = c;

  static const char request[] = "GET /h/1/a0.m4s HTTP/1.1\r\n\r\n";
  assert(write(sockets[1], request, sizeof request - 1) == sizeof request - 1);
  pthread_t worker;
  assert(pthread_create(&worker, NULL, serve, (void *)(intptr_t)sockets[0]) == 0);
  struct pollfd response = { .fd = sockets[1], .events = POLLIN };
  assert(poll(&response, 1, 2000) == 1);
  double start = mono_s();
  hls_conv_stop();
  assert(pthread_join(worker, NULL) == 0);
  assert(mono_s() - start < 2);
  close(sockets[1]);
  puts("Converter stops with a blocked cache-hit client");
}
