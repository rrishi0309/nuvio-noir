/* A synthetic converter drives the real listener, routing, request loop and Stop path. */
#define main cmaf_proxy_main
#define net_pipe_sync unused_pipe
#include "../dts/cmaf_proxy.c"
#undef net_pipe_sync
#undef main
#include <assert.h>

int net_pipe_sync(const char *url, const char *headers, const char *range, int head, NetHdrSink hdr, NetSink body,
                  void *ud, int timeout) {
  (void)timeout;
  assert(!strcmp(url, "http://fixture.invalid/input.ts"));
  assert(!strcmp(headers, "X-Fixture: offline"));
  assert(!strcmp(range, "2-4"));
  hdr("HTTP/1.1 206 Partial Content\r\n", ud);
  hdr("Content-Type: video/mp2t\r\n", ud);
  hdr("Content-Length: 3\r\n", ud);
  hdr("Content-Range: bytes 2-4/5\r\n", ud);
  hdr("\r\n", ud);
  if (!head)
    body((const unsigned char *)"cde", 3, ud);
  return 206;
}
#include "../../src/core/hproxy.c"

static double segment_start(SbdSrc *s, int seg) {
  (void)s;
  return 2.0 * seg;
}
static double segment_duration(SbdSrc *s, int seg) {
  (void)s;
  (void)seg;
  return 2;
}
static const unsigned char *init_data(SbdSrc *s, int track, size_t *n) {
  (void)s;
  (void)track;
  *n = 4;
  return (const unsigned char *)"init";
}
static int run(SbdSrc *s, int seg, double from, sbd_write write, void *ud, volatile int *stop,
               sbd_stats *stats, char *err, int cap) {
  (void)s;
  (void)from;
  (void)stats;
  if (seg == 2 && write == fd_write) {
    /* Keep the queued tail small enough to drain promptly after the seek. */
    int send_buffer = 16 * 1024;
    assert(!setsockopt(((Wr *)ud)->fd, SOL_SOCKET, SO_SNDBUF, &send_buffer, sizeof send_buffer));
  }
  if (write(ud, (const unsigned char *)"video", 5) != 5)
    return -2;
  if (seg == 1) {
    snprintf(err, (size_t)cap, "synthetic conversion failure");
    return -1;
  }
  if (seg == 2) {
    /* Backpressure holds the run open until the seek shuts down the writer. */
    static const unsigned char data[32768];
    for (int i = 0; i < 2048; i++)
      if (*stop || write(ud, data, sizeof data) != (int)sizeof data)
        return -2;
  }
  return 0;
}
static int split(SbdSrc *s, int seg, sbd_write video, void *vud, sbd_write audio, void *aud,
                 volatile int *stop, sbd_stats *stats, char *err, int cap) {
  int rc = run(s, seg, 0, video, vud, stop, stats, err, cap);
  if (rc)
    return rc;
  return audio(aud, (const unsigned char *)"audio", 5) == 5 ? 0 : -2;
}
static const sbd_api fixture = {
  .seg_start = segment_start, .seg_dur = segment_duration, .init = init_data, .run = run, .split = split
};

static void install(int fmp4) {
  hls_conv_stop();
  Conv *c = calloc(1, sizeof *c);
  assert(c);
  c->state = 1;
  c->refs = 1;
  c->flags = fmp4 ? SBD_FMP4 : 0;
  c->info.indexed = 1;
  c->info.nseg = 6;
  c->info.bandwidth = 2000000;
  c->running = -100;
  c->requested[0] = c->requested[1] = -1;
  assert(!pthread_mutex_init(&c->runMu, NULL));
  assert(!pthread_mutex_init(&c->rd.lk, NULL));
  assert(!pthread_cond_init(&c->rd.cv, NULL));
  assert(!pthread_cond_init(&c->runChanged, NULL));
  pthread_mutex_lock(&mu);
  c->id = ++convN;
  conv = c;
  pthread_mutex_unlock(&mu);
  printf("%u\n", c->id);
}

int main(void) {
  alarm(30);
  setvbuf(stdout, NULL, _IOLBF, 0);
  D = &fixture;
  char source[256];
  assert(hproxy_url("http://fixture.invalid/input.ts", "X-Fixture: offline", "X-Proxy: fixture", source, sizeof source));
  printf("%d %s\n", port, source);
  char cmd[32];
  while (fgets(cmd, sizeof cmd, stdin)) {
    if (!strcmp(cmd, "split\n"))
      install(1);
    else if (!strcmp(cmd, "ts\n"))
      install(0);
    else if (!strcmp(cmd, "stop\n")) {
      hls_conv_stop();
      puts("ok");
    } else if (!strcmp(cmd, "counts\n")) {
      pthread_mutex_lock(&mu);
      printf("%u %u\n", clients, keepClients);
      pthread_mutex_unlock(&mu);
    } else
      return 2;
  }
  hls_conv_stop();
  return 0;
}
