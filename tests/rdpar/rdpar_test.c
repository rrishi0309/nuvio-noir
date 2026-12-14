/* Use the CMAF fixture's local range reader. No network, media library or TV required. */
#define main cmaf_proxy_main
#define net_range_new fixture_range_new
#include "../dts/cmaf_proxy.c"
#undef net_range_new
#undef main
static int fail_alloc;
NetRange *net_range_new(void) {
  return fail_alloc ? NULL : fixture_range_new();
}
#include "../../src/core/hproxy.c"
#include <assert.h>

/* No converter loading or retry delays are expected. Only SDL's headers are needed. */
char *SDL_GetBasePath(void) {
  abort();
}
void SDL_free(void *p) {
  free(p);
}
void SDL_Delay(Uint32 ms) {
  (void)ms;
  abort();
}

static void policy(void) {
  const long round = 8 << 20;
  /* 67 Mb/s for a 50 Mb/s file. Exactly one round left is low, one byte more isn't. */
  assert(rp_next(2, round, 1, 50, round, round) == 3);
  assert(rp_next(2, round, 1, 50, round + 1, round) == 2);
  assert(rp_next(2, round, 4, 50, 0, round) == 3);
  assert(rp_next(3, round, 4, 50, 0, round) == 4);
  assert(rp_next(4, round, 4, 50, 0, round) == 4);
  assert(rp_next(2, 75e6 / 8, 1, 50, 0, round) == 2);
  assert(rp_next(3, round, .5, 50, 0, round) == 3);
  assert(rp_next(2, round, 0, 50, 0, round) == 2);
  assert(rp_next(2, 0, 1, 50, 0, round) == 2);
  assert(rp_next(2, round, 1, 0, 0, round) == 2);
  assert(rp_next(0, round, 1, 50, 0, round) == 0);
  Reader r = { .par = 2, .needMbps = 50, .size = 2 * round };
  fail_alloc = 1;
  rd_adapt(&r, round, 4, 0, round);
  assert(r.par == 2 && !r.more[1]);
  fail_alloc = 0;
  rd_adapt(&r, round - 1, 4, 0, round);
  assert(r.par == 2 && !r.more[1]);
  r.len = round;
  rd_adapt(&r, round, 4, 0, round);
  assert(r.par == 2 && !r.more[1]);
  for (int par = 2; par <= RP_MAX; par++) {
    r.par = par;
    r.ringSz = RING_HUGE;
    r.grow = WANT_MAX;
    rd_grow(&r);
    assert(r.grow * par <= RING_HUGE / 2);
    r.ringSz = RING_BIG;
    rd_grow(&r);
    assert(r.grow * par <= RING_BIG / 2);
  }
}

static const sbd_info *file_info(SbdSrc *s) {
  (void)s;
  static const sbd_info info = { .dur = 2 };
  return &info;
}

static void read_ahead(void) {
  /* The real prefetch loop, including an ordered four-part read, ring wrap and short final read. */
  static const sbd_api api = { .info = file_info };
  D = &api;
  Conv *c = calloc(1, sizeof *c);
  assert(c);
  c->refs = 1;
  Reader *r = &c->rd;
  assert(!pthread_mutex_init(&c->runMu, NULL));
  assert(!pthread_cond_init(&c->runChanged, NULL));
  assert(!pthread_mutex_init(&r->lk, NULL));
  assert(!pthread_cond_init(&r->cv, NULL));
  r->dead = r->stop = &c->dead;
  r->net = net_range_new();
  r->par = 1;
  r->ringSz = RING;
  r->size = 10000000;
  conv_tune(c, NULL, 1024); /* 40 Mb/s on a small TV */
  assert(!r->heavy && r->par == 1 && r->ringSz == RING && !r->more[0]);
  strcpy(r->url, "rdpar-XXXXXX");
  int fd = mkstemp(r->url);
  assert(fd >= 0);
  for (unsigned char i = 0; i <= 9; i++)
    assert(pwrite(fd, &i, 1, i * WANT_MIN) == 1);
  r->size = lseek(fd, 0, SEEK_END);
  close(fd);
  conv_tune(c, NULL, 1024);
  assert(r->heavy && r->par == 2 && r->ringSz == RING_BIG && r->needMbps > 75);
  assert(r->more[0] && !r->more[1] && !r->more[2]);
  r->needMbps = 1e12; /* even a local read is slow relative to this rate */
  r->pf = 1;
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, pf_main, r));
  unsigned char b;
  for (int i = 0; i <= 9; i++)
    assert(rd_read(r, i * WANT_MIN, &b, 1) == 1 && b == i);
  assert(rd_read(r, 9 * WANT_MIN + 1, &b, 1) == 0);
  pthread_mutex_lock(&r->lk);
  r->pfQuit = 1;
  pthread_cond_signal(&r->cv);
  pthread_mutex_unlock(&r->lk);
  assert(!pthread_join(worker, NULL));
  assert(r->par == 4 && r->more[1] && r->more[2]);
  assert(r->ringSz == RING_BIG && r->len == RING_BIG && r->grow * r->par <= RING_BIG / 2);
  unlink(r->url);
  conv_unref(c);
}

static void request_deadline(void) {
  int pair[2];
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
  char buf[128];
  const char req[] = "GET /h/1/all.ts HTTP/1.1\r\n\r\n";
  assert(write(pair[0], req, sizeof req - 3) == sizeof req - 3);
  assert(!read_request(pair[1], buf, sizeof buf, mono_s() + .05));
  assert(write(pair[0], req, sizeof req - 1) == sizeof req - 1);
  assert(read_request(pair[1], buf, sizeof buf, mono_s() + 1));
  assert(!strcmp(buf, req));
  close(pair[0]);
  close(pair[1]);
}

static int stream(SbdSrc *src, int seg, double from, sbd_write write_chunk, void *ud, volatile int *stop,
                  sbd_stats *st, char *err, int errn) {
  (void)src;
  (void)seg;
  (void)stop;
  (void)err;
  (void)errn;
  *st = (sbd_stats){ 0 };
  static const unsigned char body[1 << 20];
  return write_chunk(ud, body, from ? 1 : sizeof body) < 0 ? -2 : 0;
}

static void *first_stream(void *arg) {
  conv_serve(conv, *(int *)arg, "/h/1/all.ts", 0);
  return NULL;
}

static void seek_stalled_stream(void) {
  int first[2], second[2], size = 2048;
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, first));
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, second));
  assert(!setsockopt(first[0], SOL_SOCKET, SO_SNDBUF, &size, sizeof size));
#ifdef SO_NOSIGPIPE
  int one = 1;
  assert(!setsockopt(first[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one));
#endif
  static const sbd_api api = { .run = stream };
  D = &api;
  Conv c = { .running = -100, .runMu = PTHREAD_MUTEX_INITIALIZER };
  conv = &c;
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, first_stream, first));
  /* Read past the headers so the old run holds runMu, then leave its socket full. */
  char buf[256] = "";
  for (size_t n = 0; !strstr(buf, "\r\n\r\n"); n++) {
    assert(n + 1 < sizeof buf);
    assert(recv(first[1], buf + n, 1, 0) == 1);
  }
  assert(recv(first[1], buf, 1, 0) == 1);
  double start = mono_s();
  conv_serve(&c, second[0], "/h/1/all.ts?t=120", 0);
  assert(!pthread_join(worker, NULL));
  assert(mono_s() - start < 2);
  assert(c.stats.cuts == 1 && c.stats.video == 2 && !c.copyFailed);
  conv = NULL;
  pthread_mutex_destroy(&c.runMu);
  close(first[0]);
  close(first[1]);
  close(second[0]);
  close(second[1]);
}

int main(void) {
  alarm(15);
  policy();
  read_ahead();
  request_deadline();
  seek_stalled_stream();
  alarm(0);
  puts("rdpar: ok");
  return 0;
}
