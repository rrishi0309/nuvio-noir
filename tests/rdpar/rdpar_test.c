/* Use the CMAF fixture's local range reader. No network, media library or TV required. */
#define main cmaf_proxy_main
#define net_range_new fixture_range_new
#define plat_mem_free_mb fixture_free_mb
#define net_range_get fixture_range_get
#include "../dts/cmaf_proxy.c"
#undef net_range_new
#undef plat_mem_free_mb
#undef net_range_get
#undef main
static int fail_alloc, free_mb = 512;
int plat_mem_free_mb(void) {
  return free_mb;
}
static int reads, delay_read, short_read;
static volatile int *cancel;
int net_range_get(NetRange *r, const char *path, long long at, long n, unsigned char **out, long *got, long long *total,
                  int *status, int timeout) {
  __atomic_add_fetch(&reads, 1, __ATOMIC_RELAXED);
  if (short_read && n > 16)
    n = 16;
  if (delay_read && at == 0)
    usleep(350000);
  if (cancel) {
    *cancel = 1;
    return NR_BUSY;
  }
  return fixture_range_get(r, path, at, n, out, got, total, status, timeout);
}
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
  ReadPolicy p = rp_start(60, RP_MAX);
  assert(p.par == 2 && p.seconds == 3);
  rp_sample(&p, 0, 60, 1, 0, RP_MAX);
  rp_sample(&p, NAN, 60, 1, 0, RP_MAX);
  rp_sample(&p, 45, 0, 1, 0, RP_MAX);
  assert(p.mbps == 0 && p.slow == 0);
  rp_sample(&p, 30, 60, 0, 0, RP_MAX);
  assert(p.par == 2 && p.seconds == 6 && p.slow == 0);
  rp_sample(&p, 30, 60, 1, 0, RP_MAX);
  assert(p.par == 2);
  rp_sample(&p, 30, 60, 1, 0, RP_MAX);
  assert(p.par == 3);
  ReadPolicy weak = p;
  rp_sample(&weak, 30, 60, 1, 0, RP_MAX); /* no gain from the third connection */
  assert(weak.par == 2 && weak.cooldown);
  for (int i = 0; i < 10; i++)
    rp_sample(&weak, 30, 60, 1, 1, RP_MAX);
  assert(weak.par == 2);
  rp_sample(&p, 45, 60, 1, 0, RP_MAX);
  rp_sample(&p, 45, 60, 1, 0, RP_MAX);
  assert(p.par == RP_MAX);
  for (int i = 0; i < 16; i++)
    rp_sample(&p, 300, 60, 1, 0, RP_MAX);
  assert(p.par == 1 && p.seconds == 2 && p.mbps > 290);
  rp_sample(&p, 300, 60, 1, 1, RP_MAX);
  assert(p.par == 1 && p.seconds == 6); /* a wait alone doesn't add load */
  assert(rp_ring(4096, -1, 80) == RING && rp_ring(4096, 100, 80) == RING);
  assert(rp_ring(4096, 399, 80) == 16 * RP_MIB && rp_ring(4096, 400, 80) == 48 * RP_MIB);
  assert(rp_ring(1024, 500, 80) == 16 * RP_MIB && rp_ring(4096, 500, 10) == 16 * RP_MIB);
  Reader r = { .policy = rp_start(25, RP_MAX), .needMbps = 25, .size = 1LL << 32,
               .ringSz = 16 * RP_MIB, .freeMB = 512 };
  rd_plan(&r);
  assert(r.target == 9375000 && r.policy.par == 1);
  fail_alloc = 1;
  for (int i = 0; i < 2; i++)
    rd_adapt(&r, r.want, r.want / 1e6, 0, 0, 0);
  assert(r.policy.par == 1 && !r.more[0] && r.policy.cooldown && r.target == 12 * RP_MIB);
  fail_alloc = 0;
  r.policy.cooldown = 0;
  for (int i = 0; i < 2; i++)
    rd_adapt(&r, r.want, r.want / 1e6, 0, 0, 0);
  assert(r.policy.par == 2 && r.more[0]);
  NetRange *kept = r.more[0];
  rd_adapt(&r, 2 * r.want - 1, 1, 0, 0, 0);
  assert(r.policy.par == 1 && r.policy.cooldown);
  r.policy = rp_start(50, RP_MAX);
  rd_plan(&r);
  assert(r.more[0] == kept);
  rd_adapt(&r, 2 * r.want, 1, 0, 0, 1); /* retry, even if ultimately complete */
  assert(r.policy.par == 1 && r.policy.cooldown);
  r.policy = rp_start(50, RP_MAX);
  r.freeMB = 90; /* pressure after startup */
  rd_plan(&r);
  assert(r.policy.par == 1 && r.target == RP_MIB && r.want <= RP_MIB / 2);
  for (int i = 0; i < 10; i++)
    rd_adapt(&r, r.want, 1, 0, 1, 0);
  assert(r.policy.par == 1 && r.target == RP_MIB);
  r.len = 123;
  r.size = r.len;
  rd_adapt(&r, 123, 1, 0, 0, 0);
  assert(!r.policy.cooldown); /* a short final round isn't a host failure */
  net_range_free(kept);
}

static const sbd_info *file_info(SbdSrc *s) {
  (void)s;
  static const sbd_info info = { .dur = 2 };
  return &info;
}

static void read_ahead(void) {
  /* The real worker, ordered parallel ranges, ring wrap, seek and short tail. */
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
  r->ringSz = RING;
  r->ring = malloc(RING);
  r->size = 10000000;
  free_mb = 100;
  conv_tune(c, NULL, 4096);
  assert(r->needMbps == 40 && r->policy.par == 1 && r->target == RP_MIB && !r->more[0]);
  assert(!r->pf && !reads);
  strcpy(r->url, "rdpar-XXXXXX");
  int fd = mkstemp(r->url);
  assert(fd >= 0);
  for (unsigned char i = 0; i <= 35; i++)
    assert(pwrite(fd, &i, 1, i * RP_MIB) == 1);
  r->size = lseek(fd, 0, SEEK_END);
  close(fd);
  /* A short 206 can stop before the demuxer's requested offset on a small forward seek. */
  unsigned char sample;
  short_read = 1;
  assert(rd_read(r, RP_MIB - 80, &sample, 1) == 1 && sample == 0);
  assert(rd_read(r, RP_MIB, &sample, 1) == 1 && sample == 1);
  assert(reads == 3 && !r->interrupted && !r->inputError && !r->pf);
  short_read = reads = r->contig = r->len = 0;
  /* A probe that straddles both the old and new ring boundaries. */
  r->start = 16 * RP_MIB - 1;
  unsigned char probe[] = { 17, 18 }, copy[2];
  assert(ring_put(r, 0, r->start, probe, sizeof probe) == 2);
  free_mb = 512;
  conv_tune(c, NULL, 1024);
  assert(rd_read(r, r->start, copy, sizeof copy) == 2 && !memcmp(probe, copy, sizeof copy) && !reads);
  r->start = r->len = 0;
  assert(r->policy.par == 2 && r->ringSz == 16 * RP_MIB && r->needMbps > 130);
  assert(r->more[0] && !r->more[1] && !r->more[2]);
  for (int i = 3; i <= RP_MAX; i++) {
    r->policy.par = i;
    rd_plan(r);
    assert(r->want * i <= r->target / 2 && r->target <= 3 * r->ringSz / 4);
  }
  r->pf = r->idle = delay_read = 1;
  conv = c;
  c->state = 1;
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, pf_main, r));
  unsigned char b;
  for (int i = 0; i <= 35; i++)
    assert(rd_read(r, i * RP_MIB, &b, 1) == 1 && b == i);
  assert(rd_read(r, 35 * RP_MIB + 1, &b, 1) == 0);
  HlsConvStats stats = hls_conv_stats();
  assert(stats.netMbps > 0 && stats.needMbps > 130 && stats.targetSec > 0 && stats.aheadSec == 0);
  assert(stats.readStalls >= 1);
  assert(stats.ringMiB == 16 && stats.parallel >= 1 && stats.parallel <= RP_MAX);
  assert(rd_read(r, RP_MIB, &b, 1) == 1 && b == 1);
  pthread_mutex_lock(&r->lk);
  assert(r->generation == 1 && r->len <= r->target);
  c->dead = 1;
  pthread_cond_signal(&r->cv);
  pthread_mutex_unlock(&r->lk);
  assert(!pthread_join(worker, NULL));
  delay_read = 0;
  conv = NULL;
  assert(rd_read(r, RP_MIB, &b, 1) == -1);
  c->dead = 0;
  r->idle = 1;
  int before = reads, weak = 0;
  long got;
  assert(rd_fetch(r, 0, 512, 4, r->generation, &got, &weak) < 0 && reads == before);
  r->idle = 0;
  assert(rd_fetch(r, 0, 512, 4, 0, &got, &weak) < 0 && reads == before);
  assert(!ring_put(r, 0, r->start + r->len, probe, sizeof probe)); /* stale at an otherwise valid offset */
  cancel = &c->stop;
  assert(rd_fetch(r, 0, 512, 1, r->generation, &got, &weak) < 0 && reads == before + 1);
  cancel = NULL;
  unlink(r->url);
  conv_unref(c);
}

static void request_deadline(void) {
  int pair[2];
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, pair));
  char buf[128];
  const char req[] = "GET /h/1/all.ts HTTP/1.1\r\n\r\n";
  const size_t partial = sizeof req - 3;
  size_t got = 0;
  assert(write(pair[0], req, partial) == (ssize_t)partial);
  assert(!read_request(pair[1], buf, sizeof buf, &got, mono_s() + .05));
  assert(write(pair[0], req + partial, 2) == 2);
  assert(read_request(pair[1], buf, sizeof buf, &got, mono_s() + 1) == sizeof req - 1);
  assert(!memcmp(buf, req, sizeof req - 1));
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
  ConvOutput out = { .fd = *(int *)arg };
  Request req = { .path = "/h/1/all.ts", .http11 = 1 };
  conv_serve(conv, &out, &req);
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
  ConvOutput out = { .fd = second[0] };
  Request req = { .path = "/h/1/all.ts?t=120", .http11 = 1 };
  conv_serve(&c, &out, &req);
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
