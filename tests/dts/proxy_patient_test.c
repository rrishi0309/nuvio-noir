/* The continuous stream (all.ts) must survive a player whose buffer is full: it stops reading for longer than the
   5 s limit of the other answers, then goes on. A seek or a stop must still end the wait at once. */
#define main cmaf_proxy_main
#include "cmaf_proxy.c"
#undef main
#include "../../src/core/hproxy.c"
#include <assert.h>
#include <fcntl.h>

enum { TOTAL = 8 << 20, PIECE = 32768 };
static int big_run(SbdSrc *src, int seg, double from, sbd_write write, void *ud, volatile int *stop, sbd_stats *st,
                   char *err, int cap) {
  (void)src, (void)seg, (void)from, (void)st, (void)err, (void)cap;
  static unsigned char b[PIECE];
  for (int n = 0; n < TOTAL; n += PIECE)
    if (*stop || write(ud, b, PIECE) < 0)
      return -2;
  return 0;
}
static const sbd_api api = { .run = big_run };
static Conv *new_conv(void) {
  Conv *c = calloc(1, sizeof *c);
  assert(c);
  c->id = c->state = c->refs = 1;
  c->info.indexed = c->info.nseg = 1;
  assert(!pthread_mutex_init(&c->runMu, NULL) && !pthread_mutex_init(&c->rd.lk, NULL));
  assert(!pthread_cond_init(&c->rd.cv, NULL) && !pthread_cond_init(&c->runChanged, NULL));
  D = &api;
  conv = c;
  return c;
}
static pthread_t start_stream(int sockets[2]) {
  assert(!socketpair(AF_UNIX, SOCK_STREAM, 0, sockets));
  assert(!fcntl(sockets[0], F_SETFL, O_NONBLOCK)); /* macOS ignores MSG_DONTWAIT here; the TV does not */
#ifdef SO_NOSIGPIPE
  int one = 1;
  assert(!setsockopt(sockets[0], SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one));
#endif
  static const char request[] = "GET /h/1/all.ts?t=475 HTTP/1.1\r\n\r\n";
  assert(write(sockets[1], request, sizeof request - 1) == sizeof request - 1);
  pthread_t worker;
  assert(!pthread_create(&worker, NULL, serve, (void *)(intptr_t)sockets[0]));
  struct pollfd response = { .fd = sockets[1], .events = POLLIN };
  assert(poll(&response, 1, 2000) == 1);
  return worker;
}
int main(void) {
  int s[2];
  new_conv();
  pthread_t w = start_stream(s);
  sleep(7); /* a full player buffer */
  static char b[65536];
  char tail[5] = "";
  size_t got = 0;
  for (ssize_t n; (n = read(s[1], b, sizeof b)) > 0; got += (size_t)n) {
    size_t k = n < 5 ? (size_t)n : 5;
    memmove(tail, tail + k, 5 - k);
    memcpy(tail + 5 - k, b + n - k, k);
  }
  assert(!pthread_join(w, NULL));
  close(s[1]);
  printf("after a 7 s pause: %zu bytes, %s\n", got, memcmp(tail, "0\r\n\r\n", 5) ? "CUT" : "complete");
  if (got < TOTAL || memcmp(tail, "0\r\n\r\n", 5))
    return 1;
  hls_conv_stop();

  new_conv();
  w = start_stream(s);
  sleep(1);
  double t = mono_s();
  hls_conv_stop();
  assert(!pthread_join(w, NULL));
  assert(mono_s() - t < 2);
  close(s[1]);

  new_conv();
  w = start_stream(s);
  sleep(1);
  t = mono_s();
  close(s[1]); /* the player goes away */
  assert(!pthread_join(w, NULL));
  assert(mono_s() - t < 2);
  hls_conv_stop();
  puts("Continuous stream waits for a full player, and ends at once on a stop or a closed player");
  return 0;
}
