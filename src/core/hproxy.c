#include "core/hproxy.h"
#include "core/net.h"
#include "core/previewmp4.h"
#include "core/rdpar.h"
#include "core/sbdts.h"
#include "platform/plat.h"
#include "platform/mem.h"
#include <SDL2/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <limits.h>
#include <stdint.h>
#include <time.h>
#include <sys/resource.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <pthread.h>
#include <unistd.h>
#include <math.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

/* the streams behind local addresses: a few at a time is plenty (the one playing, the next episode's) */
#define NENT 8
enum { PROXY_CLIENTS = 32 };
typedef struct {
  unsigned id;
  char url[4096], req[512], resp[256];
} Ent;
typedef struct {
  unsigned id;
  char url[4096];
  PreviewMp4 index;
} Preview;
static Preview preview; /* at most one browsing preview can own the decoder */
static Ent ents[NENT];
static int entAt;
static unsigned nextId = 1;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int lsock = -1, port;
static unsigned clients;

static double mono_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}
/* secs: how long one write may wait for the reader; below 0, until the reader takes it or the socket ends. The continuous
   stream (all.ts) needs that: a player with a full buffer, or a paused one, reads nothing for minutes. A seek, a stop and
   a player that goes away all end the socket, so the wait ends too. */
static int send_wait(int fd, const void *p, size_t n, double secs) {
  const char *c = p;
  double start = mono_s(), until = start + secs;
  while (n) {
    ssize_t k = send(fd, c, n, MSG_NOSIGNAL | MSG_DONTWAIT);
    if (k > 0) {
      c += k;
      n -= (size_t)k;
      continue;
    }
    int e = errno, left = secs < 0 ? 1000 : (int)((until - mono_s()) * 1000);
    if (left <= 0 || !k)
      return 0;
    if (e == EINTR)
      continue;
    if (e != EAGAIN && e != EWOULDBLOCK) {
      if (secs < 0)
        fprintf(stderr, "[dts] stream write ended: %s\n", strerror(e));
      return 0;
    }
    struct pollfd wait = { .fd = fd, .events = POLLOUT };
    int ready = poll(&wait, 1, left);
    if (ready < 0 && errno == EINTR)
      continue;
    if (wait.revents & (POLLERR | POLLHUP | POLLNVAL)) {
      if (secs < 0)
        fprintf(stderr, "[dts] stream write ended: socket closed (0x%x) after %.1f s\n", (unsigned)wait.revents,
                mono_s() - start);
      return 0;
    }
    if (ready <= 0 && secs >= 0)
      return 0;
  }
  if (secs < 0 && mono_s() - start >= 5)
    fprintf(stderr, "[dts] player read nothing for up to %.1f s, stream kept\n", mono_s() - start);
  return 1;
}
static int send_all(int fd, const void *p, size_t n) {
  return send_wait(fd, p, n, 5);
}
/* one answer's head, kept until its end so it is sent once, for the last hop (redirects are followed here) */
typedef struct {
  int fd, head, sent, status, failed;
  const char *version;
  char hdr[2048];
  size_t hl;
  const Ent *e;
} Conn;
static const char *const PASS[] = {
  "content-type:", "content-length:", "content-range:", "accept-ranges:", "last-modified:", "etag:", NULL
};
static int overridden(const Ent *e, const char *line) { /* the addon's response headers win over the server's */
  const char *c = strchr(line, ':');
  if (!c)
    return 0;
  size_t n = (size_t)(c - line);
  for (const char *p = e->resp; *p;) {
    const char *nl = strchr(p, '\n');
    const char *pc = strchr(p, ':');
    if (pc && (!nl || pc < nl) && (size_t)(pc - p) == n && !strncasecmp(p, line, n))
      return 1;
    if (!nl)
      break;
    p = nl + 1;
  }
  return 0;
}
static void on_hdr(const char *line, void *ud) {
  Conn *c = ud;
  if (c->sent)
    return;
  int code;
  if (sscanf(line, "HTTP/%*s %d", &code) == 1) {
    c->status = code;
    c->hl = 0;
    return;
  } /* a new hop */
  if (line[0] == '\r' || line[0] == '\n') {
    if (c->status < 200 || (c->status >= 300 && c->status < 400))
      return; /* the end of a redirect's head */
    char head[3072];
    int k = snprintf(head, sizeof head, "%s %d %s\r\n%.*s", c->version, c->status, c->status < 300 ? "OK" : "Error",
                     (int)c->hl, c->hdr);
    for (const char *p = c->e->resp; *p && k < (int)sizeof head - 4;) {
      const char *nl = strchr(p, '\n');
      size_t l = nl ? (size_t)(nl - p) : strlen(p);
      k += snprintf(head + k, sizeof head - k, "%.*s\r\n", (int)l, p);
      if (!nl)
        break;
      p = nl + 1;
    }
    k += snprintf(head + k, sizeof head - k, "Connection: close\r\n\r\n");
    c->sent = 1;
    if (!send_all(c->fd, head, (size_t)(k < (int)sizeof head ? k : (int)sizeof head - 1)))
      c->failed = 1;
    return;
  }
  for (int i = 0; PASS[i]; i++)
    if (!strncasecmp(line, PASS[i], strlen(PASS[i])) && !overridden(c->e, line)) {
      size_t l = strlen(line);
      if (c->hl + l < sizeof c->hdr) {
        memcpy(c->hdr + c->hl, line, l);
        c->hl += l;
      }
    }
}
static int on_body(const unsigned char *p, size_t n, void *ud) {
  Conn *c = ud;
  if (c->failed)
    return 0;
  if (!p)
    return 1;
  if (!c->sent)
    return 1;
  if (!send_all(c->fd, p, n)) {
    c->failed = 1;
    return 0;
  }
  return 1;
}
typedef struct {
  char path[256], range[200];
  int http11, head, keep;
} Request;
static const char *http_version(const Request *q) {
  return q->http11 ? "HTTP/1.1" : "HTTP/1.0";
}
static void empty_reply(int fd, const Request *q, const char *status) {
  char h[128];
  int n = snprintf(h, sizeof h, "%s %s\r\nContent-Length: 0\r\nConnection: close\r\n\r\n", http_version(q), status);
  send_all(fd, h, (size_t)n);
}
#if SB_HAS_DTS
/* ---- a file's sound converted for the TV: a local HLS stream ----
   One conversion at a time (the film playing). Its reading uses kept-alive range connections and a ring of recent
   bytes (the demuxer steps back a little now and then); the library itself is loaded on the first
   conversion only. The playlist is the file's keyframes grouped into segments; each segment is made when the TV asks
   for it, on that request's own thread, and written through as it is made. A request arriving while another runs
   stops it (the TV moved on), then takes its place. */
#define RING (4 << 20)
#define WANT_MAX (4 << 20)
static int start(void);
/* Follow an addon's link once, then use kept-alive ranges on its final address
   until it stops answering. Only contiguous converter reads enable prefetch. */
typedef struct {
  char url[4096];
  char cdn[4096]; /* the link's final address, once followed ("" until then, and after it stopped answering) */
  NetRange *net, *more[RP_MAX - 1];
  long long size;
  unsigned char *ring;
  long long start;
  int len, ringSz;
  volatile int *stop;
  int contig;
  double lastResolve; /* when the addon was last asked again */
  unsigned char prefix[64]; /* compare a renewed link with the opening bytes before switching */
  int havePrefix, changed;
  int inputError, inputHttp; /* latest range result for the player, under lk */
  int interrupted; /* a failed range read reached the converter in this run (converter thread only) */
  /* Once pf starts, only the worker fetches. lk guards the window, policy and
     demand. The reader can invalidate an in-flight round by moving the window. */
  pthread_mutex_t lk;
  pthread_cond_t cv;
  int pf, pfFail, idle, freeMB, target, want;
  unsigned generation, stalls, sampledStalls;
  double checked;
  ReadPolicy policy;
  int rounds;
  double needMbps; /* average bitrate from file size and duration */
  long long lastPos; /* where the demuxer last read up to */
  volatile int *dead; /* the conversion was stopped: the thread ends */
  void (*pfRef)(void *), (*pfUnref)(void *); /* the thread holds the conversion while it runs */
  void *pfUd;
} Reader;
/* A seek can supersede a round even if the demuxer returns to the same offset. */
static int ring_put(Reader *r, unsigned generation, long long at, const unsigned char *b, int n) {
  int R = r->ringSz;
  pthread_mutex_lock(&r->lk);
  if (*r->dead || *r->stop || generation != r->generation || at != r->start + r->len) {
    pthread_mutex_unlock(&r->lk);
    return 0;
  }
  for (int i = 0; i < n;) {
    int o = (int)((at + i) % R), k = n - i < R - o ? n - i : R - o;
    memcpy(r->ring + o, b + i, k);
    i += k;
  }
  r->len += n;
  if (r->len > R) {
    r->start += r->len - R;
    r->len = R;
  }
  pthread_cond_broadcast(&r->cv);
  pthread_mutex_unlock(&r->lk);
  return n;
}
/* A blocked net_range_get has its own timeout. Never start new work for
   a stopped segment, a superseded window or an idle prefetcher. */
static int rd_cancelled(Reader *r, unsigned generation) {
  if (*r->dead || *r->stop)
    return 1;
  pthread_mutex_lock(&r->lk);
  int cancelled = generation != r->generation || r->idle;
  pthread_mutex_unlock(&r->lk);
  return cancelled;
}
typedef struct {
  Reader *reader;
  unsigned generation;
  NetRange *net;
  const char *url;
  long long at;
  long long total;
  long want;
  unsigned char *b;
  long g;
  int e, timeoutMs;
} Part;
static void *part_get(void *a) {
  Part *p = a;
  if (rd_cancelled(p->reader, p->generation))
    return NULL;
  int st = 0;
  p->e = net_range_get(p->net, p->url, p->at, p->want, &p->b, &p->g, &p->total, &st, p->timeoutMs);
  if (p->e != NR_OK && p->g <= 0)
    p->g = 0;
  return NULL;
}
static void rd_delay(Reader *r, unsigned generation, unsigned ms) {
  while (ms && !rd_cancelled(r, generation)) {
    unsigned step = ms > 50 ? 50 : ms;
    SDL_Delay(step);
    ms -= step;
  }
}
static int rd_timeout(long want) { /* 15 s, and 2 s more for every MiB past the first */
  return 15000 + (int)((want >> 20) > 1 ? ((want >> 20) - 1) * 2000 : 0);
}
static void rd_follow(Reader *r, int np) { /* every handle reads the final address once there is one, the link before that */
  int direct = r->cdn[0] != 0;
  net_range_follow(r->net, !direct);
  for (int k = 0; k < np; k++)
    if (r->more[k])
      net_range_follow(r->more[k], !direct);
}
static void rd_resolved(Reader *r) { /* after a good read through the link: its final address, if it moved */
  if (r->cdn[0])
    return;
  const char *e = net_range_url(r->net);
  if (!e[0] || !strcmp(e, r->url) || strstr(e, "://127.0.0.1"))
    return;
  snprintf(r->cdn, sizeof r->cdn, "%s", e);
}
static void rd_drop(Reader *r, unsigned generation) {
  r->cdn[0] = 0;
  double now = mono_s();
  if (now - r->lastResolve < 5)
    rd_delay(r, generation, 1000); /* not more than about one ask a few seconds, whatever fails */
  r->lastResolve = mono_s();
}
/* Some providers only renew their redirect on an opening read. Do this once
   after a failed follow, never feed the probe itself to the running demuxer. */
static int rd_renew(Reader *r, unsigned generation) {
  unsigned char *b = NULL;
  long got = 0;
  long long total = -1;
  int st = 0;
  net_range_follow(r->net, 1);
  net_range_refresh(r->net);
  net_range_strict(r->net, 1);
  int e = net_range_get(r->net, r->url, 0, sizeof r->prefix, &b, &got, &total, &st, 3000);
  net_range_strict(r->net, 0);
  int match =
      e == NR_OK && st == 206 && got == sizeof r->prefix && total == r->size && !memcmp(b, r->prefix, sizeof r->prefix);
  free(b);
  if (rd_cancelled(r, generation))
    return 0;
  if (match)
    rd_resolved(r);
  fprintf(stderr, "[dts] range renew match=%d resolved=%d %s\n", match, !!r->cdn[0], net_range_why(r->net));
  if (e == NR_OK && !match)
    return -1;
  return !!r->cdn[0];
}
static void rd_result(Reader *r, unsigned generation, int e, int st) {
  pthread_mutex_lock(&r->lk);
  if (generation == r->generation && !r->idle && !*r->dead && !*r->stop) {
    r->inputError = e;
    r->inputHttp = e ? st : 0;
  }
  pthread_mutex_unlock(&r->lk);
}
/* One round of reading from `at`: the main request on the reader's own connection and, reading on, the next parts
   alongside, each on a connection of its own. What came back is put in the ring in order, up to the first part that
   came short. Returns 1 for data, 0 for EOF, -1 for failure and -2 for cancellation. */
static int rd_fetch(Reader *r, long long at, int want, int par, unsigned generation, long *gotOut, int *weak) {
  if (r->changed) { /* A fresh source selection must open its own demuxer and index. */
    rd_result(r, generation, NR_CHANGED, 206);
    *gotOut = 0;
    return -1;
  }
  int np = par - 1, started = 0, rv = 1, tmo = rd_timeout(want);
  pthread_t th[RP_MAX - 1];
  Part pt[RP_MAX - 1]; /* reading on: the next parts alongside */
  char pu[4096]; /* the parts' address for this round (the main read may drop r->cdn meanwhile) */
  if (r->size > 0)
    while (np > 0 && (long long)want * np >= r->size - at)
      np--; /* (none past the end) */
  rd_follow(r, np);
  snprintf(pu, sizeof pu, "%s", r->cdn[0] ? r->cdn : r->url);
  for (int k = 0; k < np && !rd_cancelled(r, generation); k++) {
    pt[k] = (Part){ .reader = r, .generation = generation, .net = r->more[k], .url = pu,
                    .at = at + (long long)want * (k + 1), .want = want, .timeoutMs = tmo };
    if (pthread_create(&th[k], NULL, part_get, &pt[k]))
      break;
    started++;
  }
  long gmain = 0;
  int probed = 0, retried = 0;
  for (int tries = 0;; tries++) {
    if (tries) {
      retried = 1;
      *weak = 1;
    }
    if (rd_cancelled(r, generation)) {
      rv = -2;
      break;
    }
    int direct = r->cdn[0] != 0;
    net_range_follow(r->net, !direct);
    unsigned char *b = NULL;
    long g = 0;
    long long total = -1;
    int st = 0;
    if (tries && !direct)
      net_range_refresh(r->net);
    int size = tries && want > (512 << 10) ? (512 << 10) : want;
    int e = net_range_get(r->net, direct ? r->cdn : r->url, at, size, &b, &g, &total, &st, tries ? 5000 : tmo);
    if (rd_cancelled(r, generation)) {
      free(b);
      rv = -2;
      break;
    }
    if (g > 0 && r->size > 0 &&
        ((total > 0 && total != r->size) ||
         (at == 0 && r->havePrefix && g >= (long)sizeof r->prefix && memcmp(b, r->prefix, sizeof r->prefix)))) {
      fprintf(stderr, "[dts] range file changed at=%lld cached=%d\n", at, direct);
      r->changed = 1;
      rd_result(r, generation, NR_CHANGED, st);
      free(b);
      rv = -1;
      break;
    }
    if (total > 0 && g > 0) {
      pthread_mutex_lock(&r->lk); /* (the demuxer reads it on a 32-bit CPU too: not torn) */
      r->size = total;
      pthread_mutex_unlock(&r->lk);
    } /* only a read that returned range data tells the size: an expired link's redirect
                          answers with a re-auth page whose length is not the file's, and trusting it shrank
                          r->size so every later segment read past it as a false end of file (empty segments
                          to the playlist's end -> the player stops) */
    if (g > 0) {
      if (!at && g >= (long)sizeof r->prefix && !r->havePrefix) {
        memcpy(r->prefix, b, sizeof r->prefix);
        r->havePrefix = 1;
      }
      if (!direct)
        rd_resolved(r);
      gmain = ring_put(r, generation, at, b, (int)g);
      if (gmain) {
        rd_result(r, generation, NR_OK, 0);
        if (tries)
          fprintf(stderr, "[dts] range recovered at=%lld bytes=%ld attempt=%d cached=%d %s\n", at, g, tries + 1, direct,
                  net_range_why(r->net));
      }
      free(b);
      break;
    }
    free(b);
    if (e == NR_OK || (r->size > 0 && at >= r->size)) {
      rv = 0;
      break;
    }
    rd_result(r, generation, e, st);
    fprintf(stderr, "[dts] range at=%lld bytes=%d attempt=%d cached=%d result=%d %s\n", at, size, tries + 1, direct, e,
            net_range_why(r->net));
    if (direct && e != NR_BUSY && tries < 3) {
      rd_drop(r, generation); /* moved, refused or gone: the addon's link again, now, not a wait */
      continue;
    }
    if ((e != NR_NET && e != NR_TIMEOUT && e != NR_BUSY) || tries >= 3) {
      fprintf(stderr, "[dts] range failed at=%lld result=%d http=%d\n", at, e, st);
      rv = -1;
      break;
    }
    if (!probed && !direct && at > 0 && r->havePrefix && r->size > 0 && st >= 300 && st < 400) {
      probed = 1;
      int renewed = rd_renew(r, generation);
      if (renewed < 0) {
        r->changed = 1;
        rd_result(r, generation, NR_CHANGED, 206);
        rv = -1;
        break;
      }
      if (renewed)
        continue;
    }
    rd_delay(r, generation, 500u << tries);
  }
  for (int k = 0; k < started; k++)
    pthread_join(th[k], NULL); /* (always: the parts live on this stack) */
  long got = gmain;
  for (int k = 0, gap = retried || gmain < want; k < started; k++) { /* never mix speculative parts across retries */
    if (pt[k].e != NR_OK && pt[k].g <= 0)
      fprintf(stderr, "[dts] part at=%lld result=%d %s\n", pt[k].at, pt[k].e, net_range_why(pt[k].net));
    if (pt[k].total > 0 && r->size > 0 && pt[k].total != r->size)
      gap = 1;
    if (!gap && pt[k].g > 0 && ring_put(r, generation, pt[k].at, pt[k].b, (int)pt[k].g)) {
      got += pt[k].g;
      if (pt[k].g < want)
        gap = 1;
    } else
      gap = 1;
    free(pt[k].b);
  }
  *gotOut = got;
  return rv;
}
/* Bound the entire round, including the range buffers held during joins.
   At least two rounds fit ahead, even after a memory or parallelism change. */
static void rd_plan(Reader *r) {
  int limit = rp_limit(r->ringSz, r->freeMB);
  ReadPolicy *p = &r->policy;
  if (p->par > limit) {
    p->par = limit;
    p->before = p->slow = 0;
  }
  if (p->par > 1 && !r->more[p->par - 2] && !(r->more[p->par - 2] = net_range_new())) {
    p->par--;
    p->before = 0;
    p->cooldown = RP_COOLDOWN;
  }
  r->target = rp_target(p, r->needMbps, r->ringSz, r->freeMB);
  int cap = r->target / (2 * p->par);
  if (cap > WANT_MAX)
    cap = WANT_MAX;
  if (!p->mbps && cap > RP_MIB)
    cap = RP_MIB;
  r->want = cap;
}
static double rd_ahead_sec(const Reader *r) {
  long long ahead = r->start + r->len - r->lastPos;
  return ahead > 0 && r->needMbps > 0 ? ahead / (125000 * r->needMbps) : 0;
}
static void rd_adapt(Reader *r, long got, double secs, long long ahead, int stalled, int weak) {
  int round = r->want * r->policy.par;
  if (r->size > 0 && r->start + r->len >= r->size)
    return; /* a short tail isn't evidence about the host */
  if (weak || got != round) {
    r->policy = (ReadPolicy){ .par = 1, .seconds = 3, .cooldown = RP_COOLDOWN };
  } else if (secs > 0) {
    int limit = rp_limit(r->ringSz, r->freeMB);
    if (r->size > 0 && r->size - (r->start + r->len) <= round)
      limit = 1; /* don't add a connection for the last round */
    rp_sample(&r->policy, got * 8e-6 / secs, r->needMbps, ahead <= round || stalled, stalled, limit);
  }
  rd_plan(r);
  if (++r->rounds == 3 || !(r->rounds % 20))
    fprintf(stderr, "[dts] input %.1f/%.1f Mb/s ahead %.1f/%.1fs %dx%d KiB ring %d MiB waits %u\n",
            r->policy.mbps, r->needMbps, rd_ahead_sec(r), r->target / (125000 * r->needMbps),
            r->policy.par, r->want >> 10, r->ringSz >> 20, r->stalls);
}
static int rd_copy(Reader *r, long long pos, unsigned char *buf, int n) { /* from the ring; under lk */
  int k = (int)(r->start + r->len - pos);
  if (k > n)
    k = n;
  for (int i = 0; i < k;) {
    int o = (int)((pos + i) % r->ringSz), m = k - i < r->ringSz - o ? k - i : r->ringSz - o;
    memcpy(buf + i, r->ring + o, m);
    i += m;
  }
  return k;
}
/* Wait for real demuxer demand. A paused client can fill only the target,
   and between segments even that work stops. */
static void *pf_main(void *a) {
  Reader *r = a;
  plat_thread_background(5);
  pthread_mutex_lock(&r->lk);
  while (!*r->dead) {
    long long end = r->start + r->len, ahead = end - r->lastPos;
    if (r->idle || *r->stop || r->pfFail || end >= r->size ||
        ahead + r->want * r->policy.par > r->target) {
      pthread_cond_wait(&r->cv, &r->lk);
      continue;
    }
    double t0 = mono_s();
    if (t0 - r->checked >= 2) {
      r->checked = t0;
      r->freeMB = plat_mem_free_mb();
      rd_plan(r);
      continue; /* check room again under the new limit */
    }
    int want = r->want, par = r->policy.par;
    unsigned generation = r->generation;
    pthread_mutex_unlock(&r->lk);
    long got = 0;
    int weak = 0;
    int rv = rd_fetch(r, end, want, par, generation, &got, &weak);
    pthread_mutex_lock(&r->lk);
    if (generation == r->generation && !*r->dead && !*r->stop && rv != -2) {
      if (rv <= 0)
        r->pfFail = 1;
      rd_adapt(r, got, mono_s() - t0, ahead, r->sampledStalls != r->stalls, weak);
      r->sampledStalls = r->stalls;
    }
    pthread_cond_broadcast(&r->cv);
  }
  pthread_cond_broadcast(&r->cv);
  pthread_mutex_unlock(&r->lk);
  if (r->pfUnref)
    r->pfUnref(r->pfUd); /* (the last holder of the conversion frees it, this reader with it) */
  return NULL;
}
static void pf_start(Reader *r, long long pos) { /* from the demuxer's thread, between two reads */
  pthread_t t;
  if (r->pfRef)
    r->pfRef(r->pfUd);
  pthread_mutex_lock(&r->lk);
  r->pf = 1;
  r->lastPos = pos;
  pthread_mutex_unlock(&r->lk);
  if (pthread_create(&t, NULL, pf_main, r)) {
    pthread_mutex_lock(&r->lk);
    r->pf = 0;
    r->needMbps = 0; /* (no thread: reads as any other file) */
    pthread_mutex_unlock(&r->lk);
    if (r->pfUnref)
      r->pfUnref(r->pfUd);
    return;
  }
  pthread_detach(t);
}
/* the demuxer's side of a converter read: what is in the ring is copied; what is not is waited for from the
   thread; a position the thread is not heading for is a seek, which moves the window there */
static int rd_read_ahead(Reader *r, long long pos, unsigned char *buf, int n) {
  pthread_mutex_lock(&r->lk);
  int rv = 0;
  double waiting = 0;
  r->idle = 0;
  for (;;) {
    if (*r->dead || *r->stop) {
      rv = -1;
      break;
    }
    if (r->size > 0 && pos >= r->size) {
      rv = 0;
      break;
    }
    if (pos >= r->start && pos < r->start + r->len) {
      rv = rd_copy(r, pos, buf, n);
      r->lastPos = pos + rv;
      pthread_cond_broadcast(&r->cv);
      break;
    }
    long long end = r->start + r->len;
    if (!(pos >= end && pos - end < r->target / 2)) { /* a seek (or a step back out of the ring) */
      r->start = pos;
      r->len = 0;
      r->generation++;
      r->inputError = r->inputHttp = 0;
      r->sampledStalls = r->stalls;
      int cooldown = r->policy.cooldown;
      r->policy = (ReadPolicy){ .par = 1, .seconds = 3, .cooldown = cooldown };
      rd_plan(r);
      r->pfFail = 0;
    }
    r->lastPos = pos;
    if (r->pfFail) {
      rv = -1;
      r->pfFail = 0;
      r->idle = 1; /* only retry on fresh demand */
      break;
    }
    if (!waiting)
      waiting = mono_s();
    pthread_cond_broadcast(&r->cv);
    struct timespec t;
    clock_gettime(CLOCK_REALTIME, &t);
    t.tv_nsec += 100 * 1000000;
    if (t.tv_nsec >= 1000000000) {
      t.tv_sec++;
      t.tv_nsec -= 1000000000;
    }
    pthread_cond_timedwait(&r->cv, &r->lk, &t);
    if (waiting > 0 && mono_s() - waiting >= .25) {
      r->stalls++;
      waiting = -1;
    }
  }
  pthread_mutex_unlock(&r->lk);
  return rv;
}
static int rd_read_bytes(Reader *r, long long pos, unsigned char *buf, int n) {
  if (*r->dead || *r->stop)
    return -1;
  if (r->pf)
    return rd_read_ahead(r, pos, buf, n);
  if (r->size > 0 && pos >= r->size)
    return 0;
  if (!(pos >= r->start && pos < r->start + r->len)) {
    long long end = r->start + r->len, at = pos;
    if (r->len && pos >= end && pos - end < (512 << 10))
      at = end;
    else {
      r->start = pos;
      r->len = 0;
    } /* a short hop forward reads through */
    int reading = at == end && r->contig > 2;
    int want = reading ? (2 << 20) : (512 << 10);
    long got;
    int weak = 0;
    int rv = rd_fetch(r, at, want, 1, r->generation, &got, &weak);
    if (rv != 1)
      return rv < 0 ? -1 : 0;
    /* A short 206 while reading through a small gap may end before the
       requested byte. Retry once from the exact seek target. */
    if (at < pos && got <= pos - at) {
      if (r->size > 0 && pos >= r->size)
        return 0;
      r->start = at = pos;
      r->len = 0;
      weak = 1;
      rv = rd_fetch(r, at, 512 << 10, 1, r->generation, &got, &weak);
      if (rv != 1)
        return rv < 0 ? -1 : 0;
    }
    r->contig = at == end ? r->contig + 1 : 0;
    if (!(pos >= r->start && pos < r->start + r->len))
      return -1;
    if (r->needMbps > 0 && (weak || (got != want && at + got < r->size))) {
      r->policy = (ReadPolicy){ .par = 1, .seconds = 3, .cooldown = RP_COOLDOWN };
      rd_plan(r);
    }
    if (r->needMbps > 0 && r->contig > 2) {
      pf_start(r, pos);
      if (r->pf)
        return rd_read_ahead(r, pos, buf, n);
    }
  }
  pthread_mutex_lock(&r->lk);
  int k = rd_copy(r, pos, buf, n);
  pthread_mutex_unlock(&r->lk);
  return k;
}
static int rd_read(void *ud, long long pos, unsigned char *buf, int n) {
  Reader *r = ud;
  int got = rd_read_bytes(r, pos, buf, n);
  if (got < 0) {
    pthread_mutex_lock(&r->lk);
    int e = r->inputError;
    if (e == NR_NET || e == NR_TIMEOUT || e == NR_BUSY || e == NR_HTTP || e == NR_MOVED)
      r->interrupted = 1;
    pthread_mutex_unlock(&r->lk);
  }
  return got;
}
static const sbd_api *D;
static int dTried;
static int dts_load_locked(void) { /* the converter library, beside the app */
  if (D)
    return 1;
  if (dTried)
    return 0;
  dTried = 1;
  char *base = SDL_GetBasePath(), p[1200];
  snprintf(p, sizeof p, "%slibsbdts" SB_DL_SUFFIX, base ? base : "");
  SDL_free(base);
  void *h = dlopen(p, RTLD_NOW | RTLD_LOCAL);
  if (!h) {
    fprintf(stderr, "[dts] no converter library: %s\n", dlerror());
    return 0;
  }
  const sbd_api *(*get)(void) = (const sbd_api *(*)(void))dlsym(h, "sbd_get");
  if (!get || !get() || get()->api() != SBD_API_VERSION) {
    fprintf(stderr, "[dts] the converter library does not match\n");
    return 0;
  }
  D = get();
  fprintf(stderr, "[dts] converter %s\n", D->version());
  return 1;
}
static int dts_load(void) {
  static pthread_mutex_t libMu = PTHREAD_MUTEX_INITIALIZER;
  pthread_mutex_lock(&libMu);
  int ok = dts_load_locked();
  pthread_mutex_unlock(&libMu);
  return ok;
}
int hls_conv_available(void) {
  char *base = SDL_GetBasePath(), p[1200];
  snprintf(p, sizeof p, "%slibsbdts" SB_DL_SUFFIX, base ? base : "");
  SDL_free(base);
  return access(p, R_OK) == 0;
}
static int rss_mb(void) {
#ifdef __APPLE__
  struct rusage u;
  getrusage(RUSAGE_SELF, &u);
  return (int)(u.ru_maxrss >> 20); /* (the peak, on the Mac) */
#else
  FILE *f = fopen("/proc/self/statm", "r");
  long a = 0, b = 0;
  if (f) {
    if (fscanf(f, "%ld %ld", &a, &b) != 2)
      b = 0;
    fclose(f);
  }
  return (int)(b * (sysconf(_SC_PAGESIZE) / 1024) / 1024);
#endif
}
enum {
  AUDIO_CACHE = 16,
  AUDIO_FRAG_MAX = 2 << 20
}; /* (16: segments are 2 s, and a player may fetch audio well behind the picture; a 768 kb/s track keeps about 3 MB) */
/* Leave room for parallel audio/video requests and fresh clients while kept connections wait for more work. */
enum { KEEP_CLIENTS = 8, KEEP_REQUESTS = 64, KEEP_IDLE_S = 3 };
static unsigned keepClients; /* under mu, includes replies that advertised keep-alive */
typedef struct {
  size_t n, cap;
  unsigned char *b;
} AudioFrag;
typedef struct ConvOutput {
  int fd, keep;
  struct ConvOutput *next;
} ConvOutput;
typedef struct Conv {
  unsigned id, seek[2];
  int ord, flags, state, refs, running, runningFd, copyFailed, continuous, keepDv81;
  int runningAudio, requested[2]; /* last segment requested in each rendition, under mu */
  int audioSeg[AUDIO_CACHE]; /* cached segment + 1, under mu */
  volatile int stop, dead;
  ConvOutput *outputs; /* linked under mu until the serving thread takes its socket back */
  char err[160];
  Reader rd;
  SbdSrc *src;
  sbd_info info;
  pthread_mutex_t runMu;
  pthread_cond_t runChanged;
  double t0;
  HlsConvStats stats;
  AudioFrag audio[AUDIO_CACHE];
} Conv;
static Conv *conv;
/* The converter drops invalid 8.1 metadata before opening. Only retain its TS
   tags when the player also identified a compatible single-layer file. */
static int strip_dv(const Conv *c) {
  return !(c->flags & SBD_FMP4) && c->info.dvIn == 8 && c->info.dvOut == 8 && !c->keepDv81;
}
static unsigned convN; /* the current one, under mu */
HlsConvStats hls_conv_stats(void) {
  pthread_mutex_lock(&mu);
  HlsConvStats stats = conv ? conv->stats : (HlsConvStats){ 0 };
  if (conv) {
    Reader *r = &conv->rd;
    pthread_mutex_lock(&r->lk);
    stats.inputError = r->inputError;
    stats.inputHttp = r->inputHttp;
    if (conv->state > 0) {
      stats.ringMiB = r->ringSz >> 20;
      stats.needMbps = r->needMbps;
      stats.parallel = r->pf ? r->policy.par : 1;
      if (r->pf && r->needMbps > 0) {
        stats.netMbps = r->policy.mbps;
        stats.aheadSec = rd_ahead_sec(r);
        stats.targetSec = r->target / (125000 * r->needMbps);
        stats.readStalls = r->stalls;
      }
    }
    pthread_mutex_unlock(&r->lk);
  }
  if (conv && conv->copyFailed)
    snprintf(stats.packError, sizeof stats.packError, "%s", conv->err);
  pthread_mutex_unlock(&mu);
  return stats;
}
int hls_conv_pack_failure(char *why, size_t cap) {
  pthread_mutex_lock(&mu);
  int failed = conv && conv->copyFailed;
  if (failed)
    snprintf(why, cap, "%s", conv->err);
  pthread_mutex_unlock(&mu);
  return failed;
}
static void
conv_unref(Conv *c) { /* the last holder frees it (the run in progress, the opening thread, the current slot) */
  pthread_mutex_lock(&mu);
  int last = --c->refs == 0;
  pthread_mutex_unlock(&mu);
  if (!last)
    return;
  for (int i = 0; i < AUDIO_CACHE; i++)
    free(c->audio[i].b);
  if (c->src)
    D->close(c->src);
  net_range_free(c->rd.net);
  for (int k = 0; k < RP_MAX - 1; k++)
    if (c->rd.more[k])
      net_range_free(c->rd.more[k]);
  free(c->rd.ring);
  pthread_mutex_destroy(&c->runMu);
  pthread_mutex_destroy(&c->rd.lk);
  pthread_cond_destroy(&c->rd.cv);
  pthread_cond_destroy(&c->runChanged);
  free(c);
}
static void conv_ref_cb(void *c) {
  pthread_mutex_lock(&mu);
  ((Conv *)c)->refs++;
  pthread_mutex_unlock(&mu);
}
static void conv_unref_cb(void *c) {
  conv_unref(c);
}
static Conv *conv_attach_output(unsigned id, ConvOutput *output) {
  pthread_mutex_lock(&mu);
  Conv *c = conv && conv->id == id && conv->state > 0 ? conv : NULL;
  if (c) {
    c->refs++;
    output->next = c->outputs;
    c->outputs = output;
  }
  pthread_mutex_unlock(&mu);
  return c;
}
static void conv_detach_output(Conv *c, ConvOutput *output) {
  pthread_mutex_lock(&mu);
  ConvOutput **link = &c->outputs;
  while (*link != output)
    link = &(*link)->next;
  *link = output->next;
  keepClients -= output->keep;
  output->keep = 0;
  pthread_mutex_unlock(&mu);
  conv_unref(c);
}
static const char *conv_connection(Conv *c, ConvOutput *out, int want) {
  pthread_mutex_lock(&mu);
  if (want && !c->dead) {
    if (!out->keep && keepClients < KEEP_CLIENTS) {
      out->keep = 1;
      keepClients++;
    }
  } else {
    keepClients -= out->keep;
    out->keep = 0;
  }
  pthread_mutex_unlock(&mu);
  return out->keep ? "keep-alive" : "close";
}
/* Probe and index with one small ring. Only allocate the playback budget
   when the converter has opened a file with a measurable input bitrate. */
static void conv_tune(Conv *c, const SbdSrc *s, int mb) {
  const sbd_info *i = D->info((SbdSrc *)s);
  Reader *r = &c->rd;
  r->stop = &c->stop;
  double mbps = r->size > 0 && i->dur > 0 ? (double)r->size * 8 / 1e6 / i->dur : 0;
  if (!isfinite(mbps) || mbps <= 0 || c->dead)
    return;
  r->freeMB = plat_mem_free_mb();
  r->checked = mono_s();
  int ring = rp_ring(mb, r->freeMB, mbps);
  if (ring > r->ringSz) {
    unsigned char *nr = malloc(ring);
    if (nr) {
      /* Keep probe bytes so playback doesn't have to fetch them again. */
      int offset = (int)(r->start % ring);
      int copied = rd_copy(r, r->start, nr + offset, ring - offset);
      if (copied < r->len)
        rd_copy(r, r->start + copied, nr, r->len - copied);
      free(r->ring);
      r->ring = nr;
      r->ringSz = ring;
    }
  }
  r->contig = 0;
  r->needMbps = mbps;
  r->policy = rp_start(mbps, rp_limit(r->ringSz, r->freeMB));
  rd_plan(r);
}
static void *conv_open(void *a) {
  plat_thread_background(5);
  Conv *c = a;
  char err[160] = "";
  SbdSrc *s = NULL;
  int mb = plat_mem_total_mb();
  c->rd.ringSz = RING;
  net_range_info();
  c->rd.net = net_range_new();
  c->rd.ring = malloc(c->rd.ringSz);
  c->rd.stop = &c->dead;
  if (!c->rd.net || !c->rd.ring)
    snprintf(err, sizeof err, "out of memory");
  else if (!dts_load())
    snprintf(err, sizeof err, "no converter library");
  else {
    unsigned char b1;
    if (rd_read(&c->rd, 0, &b1, 1) < 1)
      snprintf(err, sizeof err, "the file can't be read"); /* (its first bytes, and its size with them) */
    else
      s = D->open(rd_read, &c->rd, c->rd.size, c->ord, c->flags, 2.0, &c->dead, err, sizeof err);
  }
  if (s)
    conv_tune(c, s, mb);
  int initialPar = c->rd.policy.par, adaptive = c->rd.needMbps > 0;
  pthread_mutex_lock(&mu);
  if (s) {
    c->src = s;
    c->info = *D->info(s);
    c->state = 1;
  } else {
    c->state = -1;
    snprintf(c->err, sizeof c->err, "%s", err[0] ? err : "failed");
  }
  pthread_mutex_unlock(&mu);
  if (s)
    fprintf(
        stderr,
        "[dts] path: converted, %s (%s %dx%d, %d %s), %d segments of %.0f s, opened in %.1f s, %d MB; the TV has %d MB, "
        "reading on %d connection(s) into %d MiB%s\n",
        c->info.path, c->info.vcodec, c->info.width, c->info.height, c->info.inCh, c->info.acodec, c->info.nseg,
        c->info.dur, mono_s() - c->t0, rss_mb(), mb, adaptive ? initialPar : 1, c->rd.ringSz >> 20,
        adaptive ? ", adaptive" : "");
  else
    fprintf(stderr, "[dts] the converter can't take this file: %s\n", c->err);
  conv_unref(c);
  return NULL;
}
void hls_conv_start(const char *url, int audioOrd, int flags) {
  hls_conv_stop();
  Conv *c = calloc(1, sizeof *c);
  if (!c)
    return;
  snprintf(c->rd.url, sizeof c->rd.url, "%s", url);
  c->rd.size = -1;
  c->running = -100;
  c->requested[0] = c->requested[1] = -1;
  c->ord = audioOrd;
  c->continuous = (flags & HC_CONTINUOUS) != 0;
  c->keepDv81 = (flags & HC_KEEP_DV81) != 0;
  c->flags = (flags & HC_NOINDEX ? SBD_NOINDEX : 0) | (flags & HC_DV81 ? SBD_DV81 : 0) |
             (flags & HC_COPYAUDIO ? SBD_COPYAUDIO : 0) | (flags & HC_FMP4 ? SBD_FMP4 : 0) |
             (flags & HC_DVH1 ? SBD_DVH1 : 0) | (flags & HC_MUXED ? SBD_MUXED : 0) |
             (flags & HC_SUPPLEMENTAL ? SBD_SUPPLEMENTAL : 0) | (flags & HC_AUTOAUDIO ? SBD_AUTOAUDIO : 0) |
             (flags & HC_CONVERT_DTS ? SBD_CONVERT_DTS : 0) | (flags & HC_CONVERT_TRUEHD ? SBD_CONVERT_TRUEHD : 0);
  c->refs = 2;
  c->t0 = mono_s();
  pthread_mutex_init(&c->runMu, NULL);
  pthread_mutex_init(&c->rd.lk, NULL);
  pthread_cond_init(&c->rd.cv, NULL);
  c->rd.dead = &c->dead;
  c->rd.pfRef = conv_ref_cb;
  c->rd.pfUnref = conv_unref_cb;
  c->rd.pfUd = c;
  pthread_cond_init(&c->runChanged, NULL);
  if (!start()) {
    c->state = -1;
    snprintf(c->err, sizeof c->err, "no local server");
  }
  pthread_mutex_lock(&mu);
  c->id = ++convN;
  conv = c;
  pthread_mutex_unlock(&mu);
  if (c->state < 0) {
    conv_unref(c);
    return;
  }
  pthread_t t;
  if (pthread_create(&t, NULL, conv_open, c)) {
    c->state = -1;
    snprintf(c->err, sizeof c->err, "thread");
    conv_unref(c);
    return;
  }
  pthread_detach(t);
}
int hls_conv_poll(char *url, size_t cap, char *why, size_t whyCap, HlsConvInfo *info) {
  pthread_mutex_lock(&mu);
  Conv *c = conv;
  int st = c ? c->state : -1;
  if (c && st > 0) {
    if (c->info.indexed && !c->continuous)
      snprintf(url, cap, "http://127.0.0.1:%d/h/%u/%s.m3u8", port, c->id, c->flags & SBD_FMP4 ? "master" : "index");
    else
      snprintf(url, cap, "http://127.0.0.1:%d/h/%u/all.ts", port, c->id);
    if (info) {
      memset(info, 0, sizeof *info);
      info->indexed = c->info.indexed;
      info->continuous = !c->info.indexed || c->continuous;
      info->dur = c->info.dur;
      info->outCh = c->info.outCh;
      info->inCh = c->info.inCh;
      info->audioTracks = c->info.audioTracks;
      info->copiedAudio = c->info.copiedAudio;
      info->dvIn = c->info.dvIn;
      info->dvOut = strip_dv(c) ? 0 : c->info.dvOut;
      info->joc = c->info.joc;
      snprintf(info->acodec, sizeof info->acodec, "%s", c->info.acodec);
      snprintf(info->vcodec, sizeof info->vcodec, "%s", c->info.vcodec);
      snprintf(info->path, sizeof info->path, "%s", c->info.path);
    }
  }
  if (st < 0 && why)
    snprintf(why, whyCap, "%s", c ? c->err : "none");
  pthread_mutex_unlock(&mu);
  return st;
}
void hls_conv_stop(void) {
  pthread_mutex_lock(&mu);
  Conv *c = conv;
  conv = NULL;
  if (c) {
    c->dead = 1;
    c->stop = 1;
    for (ConvOutput *out = c->outputs; out; out = out->next)
      shutdown(out->fd, SHUT_RDWR);
    pthread_cond_broadcast(&c->runChanged);
  }
  pthread_mutex_unlock(&mu);
  if (c) {
    pthread_mutex_lock(&c->rd.lk);
    pthread_cond_broadcast(&c->rd.cv);
    pthread_mutex_unlock(&c->rd.lk);
    fprintf(stderr, "[dts] conversion ended (%d MB)\n", rss_mb());
    conv_unref(c);
  }
}
static int chunk_out(int fd, const unsigned char *p, int n, double secs) {
  char h[16];
  int hl = snprintf(h, sizeof h, "%x\r\n", n);
  return !n || (send_wait(fd, h, (size_t)hl, secs) && send_wait(fd, p, (size_t)n, secs) && send_wait(fd, "\r\n", 2, secs));
}
static int payload_out(int fd, int chunked, const unsigned char *p, int n, double secs) {
  return chunked ? chunk_out(fd, p, n, secs) : send_wait(fd, p, (size_t)n, secs);
}
/* Base-layer fallback only. The converter labels the stream in each PMT (a "DOVI" registration and the 0xB0
   configuration in the HEVC entry); those two tags become private ones the TV ignores, lengths kept, the CRC again. The
   packets go out whole (a 188-byte tail is held) */
typedef struct {
  int fd, strip, chunked, failed;
  double secs; /* send_wait's */
  unsigned char carry[188];
  int cl;
} Wr;
static uint32_t crc32_ts(const unsigned char *p, int n) {
  uint32_t c = 0xFFFFFFFFu;
  while (n--) {
    c ^= (uint32_t)*p++ << 24;
    for (int i = 0; i < 8; i++)
      c = c & 0x80000000u ? c << 1 ^ 0x04C11DB7u : c << 1;
  }
  return c;
}
static void pmt_undv(unsigned char *t) {
  if (t[0] != 0x47 || !(t[1] & 0x40) || (((t[1] & 0x1f) << 8) | t[2]) != 0x1000 || (t[3] & 0x30) != 0x10)
    return;
  unsigned char *sec = t + 5 + t[4];
  if (sec + 12 > t + 188 || sec[0] != 0x02)
    return;
  int sl = ((sec[1] & 0x0f) << 8) | sec[2], end = 3 + sl, hit = 0;
  if (sec + end > t + 188 || sl < 13)
    return;
  int pil = ((sec[10] & 0x0f) << 8) | sec[11], at = 12 + pil;
  while (at + 5 <= end - 4) {
    int eil = ((sec[at + 3] & 0x0f) << 8) | sec[at + 4], de = at + 5 + eil;
    if (de > end - 4)
      return;
    if (sec[at] == 0x24)
      for (int i = at + 5; i + 1 < de && i + 2 + sec[i + 1] <= de; i += 2 + sec[i + 1]) {
        if (sec[i] == 0xB0) {
          sec[i] = 0xF0;
          hit = 1;
        } else if (sec[i] == 0x05 && sec[i + 1] >= 4 && !memcmp(sec + i + 2, "DOVI", 4)) {
          sec[i] = 0xF1;
          hit = 1;
        }
      }
    at = de;
  }
  if (hit) {
    uint32_t c = crc32_ts(sec, end - 4);
    sec[end - 4] = (unsigned char)(c >> 24);
    sec[end - 3] = (unsigned char)(c >> 16);
    sec[end - 2] = (unsigned char)(c >> 8);
    sec[end - 1] = (unsigned char)c;
  }
}
static int fd_write(void *ud, const unsigned char *p, int n) { /* one HTTP chunk per write (the muxer's 32 KB) */
  Wr *w = ud;
  if (w->failed)
    return -1;
  if (!w->strip) {
    w->failed = !payload_out(w->fd, w->chunked, p, n, w->secs);
    return w->failed ? -1 : n;
  }
  unsigned char *b = malloc((size_t)n + 188);
  if (!b) {
    w->failed = 1;
    return -1;
  }
  memcpy(b, w->carry, (size_t)w->cl);
  memcpy(b + w->cl, p, (size_t)n);
  int all = w->cl + n, whole = all - all % 188;
  for (int o = 0; o < whole; o += 188)
    pmt_undv(b + o);
  w->failed = !payload_out(w->fd, w->chunked, b, whole, w->secs);
  w->cl = all - whole;
  memcpy(w->carry, b + whole, (size_t)w->cl);
  free(b);
  return w->failed ? -1 : n;
}
static int discard_fragment(void *ud, const unsigned char *p, int n) {
  (void)ud;
  (void)p;
  return n;
}
static int cache_audio(void *ud, const unsigned char *p, int n) {
  AudioFrag *a = ud;
  if (a->n > AUDIO_FRAG_MAX)
    return n;
  size_t need = a->n + n;
  if (need > a->cap && need <= AUDIO_FRAG_MAX) {
    size_t cap = a->cap ? a->cap * 2 : 32768;
    if (cap < need)
      cap = need;
    if (cap > AUDIO_FRAG_MAX)
      cap = AUDIO_FRAG_MAX;
    unsigned char *b = realloc(a->b, cap);
    if (b) {
      a->b = b;
      a->cap = cap;
    }
  }
  if (need > a->cap) {
    a->n = AUDIO_FRAG_MAX + 1;
    return n;
  }
  memcpy(a->b + a->n, p, (size_t)n);
  a->n = need;
  return n;
}
static int conv_reply(Conv *c, ConvOutput *out, const Request *q, const char *type, const void *b, size_t n) {
  char h[200];
  int k = snprintf(h, sizeof h, "%s 200 OK\r\nContent-Type: %s\r\nContent-Length: %zu\r\nConnection: %s\r\n\r\n",
                   http_version(q), type, n, conv_connection(c, out, q->keep));
  return send_all(out->fd, h, (size_t)k) && (q->head || send_all(out->fd, b, n));
}
static const char hls_type[] = "application/vnd.apple.mpegurl";
static int conv_playlist(Conv *c, ConvOutput *out, const Request *q, const char *pl, size_t n) {
  int sent = conv_reply(c, out, q, hls_type, pl, n);
  if (sent && !q->head) {
    pthread_mutex_lock(&mu);
    c->stats.playlists++;
    pthread_mutex_unlock(&mu);
  }
  return sent && out->keep;
}
/* True only after a complete, self-delimited reply on a reserved socket. */
static int conv_serve(Conv *c, ConvOutput *out, const Request *q) {
  int fd = out->fd;
  int seg = -1;
  double from = 0;
  const char *nm = strchr(q->path + 3, '/') + 1;
  int mp4 = !!(c->flags & SBD_FMP4), split = mp4 && !(c->flags & SBD_MUXED);
  if (mp4 && !strcmp(nm, "master.m3u8")) {
    char pl[640], rendition[192] = "", supplemental[64] = "";
    if (split)
      snprintf(
          rendition, sizeof rendition,
          "#EXT-X-MEDIA:TYPE=AUDIO,GROUP-ID=\"audio\",NAME=\"Audio\",DEFAULT=YES,AUTOSELECT=YES,LANGUAGE=\"%s\",CHANNELS=\"%d%s\",URI=\"audio.m3u8\"\n",
          c->info.language, c->info.joc ? c->info.joc : c->info.outCh, c->info.joc ? "/JOC" : "");
    if (c->info.supplementalCodec[0])
      snprintf(supplemental, sizeof supplemental, ",SUPPLEMENTAL-CODECS=\"%s\"", c->info.supplementalCodec);
    int n = snprintf(
        pl, sizeof pl,
        "#EXTM3U\n#EXT-X-VERSION:7\n%s"
        "#EXT-X-STREAM-INF:BANDWIDTH=%d,AVERAGE-BANDWIDTH=%d,RESOLUTION=%dx%d,FRAME-RATE=%.3f,VIDEO-RANGE=%s,CODECS=\"%s,%s\"%s%s\nindex.m3u8\n",
        rendition, c->info.bandwidth, (int)(c->info.bandwidth / 1.5), c->info.width, c->info.height, c->info.fps,
        c->info.videoRange, c->info.videoCodec, c->info.audioCodec, supplemental, split ? ",AUDIO=\"audio\"" : "");
    if (n > 0 && (size_t)n < sizeof pl)
      return conv_playlist(c, out, q, pl, (size_t)n);
    goto missing;
  }
  int track = !strcmp(nm, "video-init.mp4") ? 1 : !strcmp(nm, "audio-init.mp4") ? 2 : !strcmp(nm, "init.mp4") ? 0 : -1;
  if (mp4 && (track == 0 || (split && track > 0))) {
    size_t n = 0;
    const unsigned char *b = D->init(c->src, track, &n);
    if (!b && n)
      goto missing;
    int sent = conv_reply(c, out, q, track == 2 ? "audio/mp4" : "video/mp4", b, n);
    if (sent && !q->head) {
      pthread_mutex_lock(&mu);
      c->stats.inits++;
      pthread_mutex_unlock(&mu);
    }
    return sent && out->keep;
  }
  int audio = split && !strcmp(nm, "audio.m3u8");
  if ((!strcmp(nm, "index.m3u8") || audio) && c->info.indexed &&
      !c->continuous) { /* the keyframe index as a VOD playlist */
    int n = c->info.nseg;
    if (n <= 0 || (size_t)n > (SIZE_MAX - 256) / 40)
      goto missing;
    size_t cap = 256 + (size_t)n * 40, k = 0;
    double mx = 1;
    for (int i = 0; i < n; i++) {
      double d = D->seg_dur(c->src, i);
      if (!isfinite(d) || d <= 0 || d > INT_MAX)
        goto missing;
      if (d > mx)
        mx = d;
    }
    char *pl = malloc(cap);
    if (!pl)
      goto missing;
    k += snprintf(
        pl + k, cap - k,
        "#EXTM3U\n#EXT-X-VERSION:%d\n#EXT-X-TARGETDURATION:%d\n#EXT-X-MEDIA-SEQUENCE:0\n#EXT-X-PLAYLIST-TYPE:VOD\n",
        mp4 ? 7 : 3, (int)ceil(mx));
    if (mp4 && k < cap)
      k += snprintf(pl + k, cap - k, "#EXT-X-MAP:URI=\"%s\"\n",
                    audio   ? "audio-init.mp4"
                    : split ? "video-init.mp4"
                            : "init.mp4");
    for (int i = 0; i < n && k < cap; i++)
      k += snprintf(pl + k, cap - k, "#EXTINF:%.3f,\n%s%d.%s\n", D->seg_dur(c->src, i), audio ? "a" : "", i,
                    mp4 ? "m4s" : "ts");
    if (k < cap)
      k += snprintf(pl + k, cap - k, "#EXT-X-ENDLIST\n");
    int keep = k < cap && conv_playlist(c, out, q, pl, k);
    free(pl);
    if (k >= cap)
      goto missing;
    return keep;
  }
  audio = split && *nm == 'a';
  if (audio)
    nm++;
  char *ext;
  long num = strtol(nm, &ext, 10);
  if (!mp4 && (!strcmp(nm, "all.ts") || !strncmp(nm, "all.ts?", 7))) {
    const char *t = strstr(nm, "t=");
    from = t ? atof(t + 2) : 0;
  } else if (*nm < '0' || *nm > '9' || strcmp(ext, mp4 ? ".m4s" : ".ts") || num < 0 || num >= c->info.nseg ||
             !c->info.indexed)
    goto missing;
  else
    seg = (int)num;
  /* The muxer writes chunks. The last chunk marks a complete segment. */
  char h[160];
  int chunked = q->http11;
  int hl = snprintf(h, sizeof h, "%s 200 OK\r\nContent-Type: %s\r\nCache-Control: no-cache\r\n%sConnection: %s\r\n\r\n",
                    http_version(q), mp4 ? audio ? "audio/mp4" : "video/mp4" : "video/mp2t",
                    chunked ? "Transfer-Encoding: chunked\r\n" : "", conv_connection(c, out, seg >= 0 && q->keep));
  if (q->head)
    return send_all(fd, h, (size_t)hl) && out->keep;
  /* (the head goes out at once: a player opening the next segment while still reading this one waits for it, and this
     one's run would wait for that player) */
  pthread_mutex_lock(&mu);
  if (audio)
    c->stats.audio++;
  else
    c->stats.video++;
  pthread_mutex_unlock(&mu);
  if (!send_all(fd, h, (size_t)hl))
    return 0;
  int slot = mp4 ? seg % AUDIO_CACHE : 0;
  pthread_mutex_lock(&mu);
  if (!mp4 && !(seg >= 0 && c->running >= 0 && seg == c->running + 1)) {
    c->stop = 1;
    /* A seek can leave the old socket full while its writer holds runMu. -1 is a live all.ts run. */
    if (c->running >= -1)
      shutdown(c->runningFd, SHUT_RDWR);
  }
  /* A seek invalidates queued requests in its rendition. Audio and video buffer independently. */
  if (mp4) {
    int prev = c->requested[audio];
    c->requested[audio] = seg;
    if (prev >= 0 && abs(seg - prev) > 1) {
      c->seek[audio]++;
      if (c->running >= 0 && c->runningAudio == audio && c->running != seg && !c->stop &&
          !(audio && c->audioSeg[slot] == seg + 1)) {
        c->stop = 1;
        shutdown(c->runningFd, SHUT_WR);
      }
      pthread_cond_broadcast(&c->runChanged);
    }
  }
  unsigned seek = c->seek[audio];
  if (audio && c->audioSeg[slot] != seg + 1 && (c->running != seg || c->stop)) {
    /* If audio comes first, let the matching video request make both fragments. */
    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_sec++;
    while (!c->dead && seek == c->seek[audio] && c->audioSeg[slot] != seg + 1 && (c->running != seg || c->stop))
      if (pthread_cond_timedwait(&c->runChanged, &mu, &until))
        break;
  }
  pthread_mutex_unlock(&mu);
  pthread_mutex_lock(&c->runMu);
  pthread_mutex_lock(&mu);
  if (c->dead || seek != c->seek[audio]) {
    pthread_mutex_unlock(&mu);
    pthread_mutex_unlock(&c->runMu);
    return 0;
  }
  AudioFrag *cache = &c->audio[slot];
  if (audio && c->audioSeg[slot] == seg + 1) {
    pthread_mutex_unlock(&mu);
    int sent = payload_out(fd, chunked, cache->b, (int)cache->n, 5) && (!chunked || send_all(fd, "0\r\n\r\n", 5));
    pthread_mutex_unlock(&c->runMu);
    return sent && out->keep;
  }
  c->stop = 0;
  c->running = seg;
  c->runningAudio = audio;
  c->runningFd = fd;
  if (split && !audio) {
    c->audioSeg[slot] = 0;
    pthread_cond_broadcast(&c->runChanged);
  }
  pthread_mutex_unlock(&mu);
  int keep;
  {
    sbd_stats st = { 0 };
    char err[160] = "";
    Wr w = { .fd = fd, .strip = strip_dv(c), .chunked = chunked, .secs = seg < 0 ? -1 : 5 };
    int r;
    c->rd.interrupted = 0;
    if (!split)
      r = D->run(c->src, seg, from, fd_write, &w, &c->stop, &st, err, sizeof err);
    else if (audio)
      r = D->split(c->src, seg, discard_fragment, NULL, fd_write, &w, &c->stop, &st, err, sizeof err);
    else {
      /* Most players ask for video first. Keep its small audio fragment for the companion request. */
      cache->n = 0;
      r = D->split(c->src, seg, fd_write, &w, cache_audio, cache, &c->stop, &st, err, sizeof err);
      if (!r && cache->n && cache->n <= AUDIO_FRAG_MAX) {
        pthread_mutex_lock(&mu);
        c->audioSeg[slot] = seg + 1;
        pthread_mutex_unlock(&mu);
      }
    }
    pthread_mutex_lock(&mu);
    int stopped = c->stop;
    pthread_mutex_unlock(&mu);
    if (r == 0 && (stopped || w.failed || !payload_out(fd, chunked, w.carry, w.cl, w.secs) ||
                   (chunked && !send_wait(fd, "0\r\n\r\n", 5, w.secs))))
      r = -2; /* (a run cut short ends without the final chunk: the player sees it incomplete) */
    /* Clear the active writer as soon as framing is done. A later seek must leave an idle socket alone. */
    pthread_mutex_lock(&mu);
    stopped = c->stop;
    keep = r == 0 && out->keep && !stopped;
    c->running = -100;
    /* The converter reports input and mux failures with the same return code.
       Match its input diagnostics as well, since a seek can read past a fault
       and then reach a genuine mux error. */
    int retryRead = c->rd.interrupted &&
                    (!strncmp(err, "read: ", 6) || !strncmp(err, "seek: ", 6) || !strncmp(err, "can't find ", 11));
    if (r == -1 && !stopped && err[0] && !retryRead) {
      c->copyFailed = 1;
      snprintf(c->err, sizeof c->err, "%s", err);
    }
    if (r != 0)
      c->stats.cuts++;
    if (mp4)
      pthread_cond_broadcast(&c->runChanged);
    pthread_mutex_unlock(&mu);
    if (c->rd.pf) {
      pthread_mutex_lock(&c->rd.lk);
      c->rd.idle = 1;
      if (stopped || r)
        c->rd.generation++;
      pthread_mutex_unlock(&c->rd.lk);
    }
    if (seg < 0)
      fprintf(stderr, "[dts] stream from %.0f s: %s, %.1f MB, cpu %.1f s over %.0f s\n", from,
              r == 0    ? "to the end"
              : r == -2 ? "stopped"
                        : err,
              st.bytes / 1048576.0, st.cpu, st.wall);
    else
      fprintf(
          stderr,
          "[dts] segment %d%s: %.1f-%.1f s, %s, %.0f KB, cpu %.0f ms, wall %.0f ms (reading %.0f), queue %.1f MB, %d MB\n",
          seg, st.fresh ? " (seek)" : "", D->seg_start(c->src, seg),
          D->seg_start(c->src, seg) + D->seg_dur(c->src, seg),
          r == 0    ? "done"
          : r == -2 ? "stopped"
                    : err,
          st.bytes / 1024.0, st.cpu * 1000, st.wall * 1000, st.readWait * 1000, st.peakQueue / 1048576.0, rss_mb());
    if (st.rpuBad || (seg <= 0 && st.rpuOk))
      fprintf(stderr, "[dv] segment %d: %ld RPUs converted, %ld left out, %ld enhancement-layer units dropped\n", seg,
              st.rpuOk, st.rpuBad, st.elDropped);
  }
  pthread_mutex_unlock(&c->runMu);
  return keep;

missing:
  empty_reply(fd, q, "404 Not Found");
  return 0;
}
#endif

/* Keep bytes after the first header for the next request, including pipelined requests. */
static size_t read_request(int fd, char *buf, size_t cap, size_t *got, double until) {
  size_t scan = 0;
  for (;;) {
    for (; scan + 4 <= *got; scan++)
      if (!memcmp(buf + scan, "\r\n\r\n", 4))
        return scan + 4;
    int left = (int)((until - mono_s()) * 1000);
    if (left <= 0 || *got == cap)
      return 0;
    struct pollfd wait = { .fd = fd, .events = POLLIN };
    int ready = poll(&wait, 1, left);
    if (ready < 0 && errno == EINTR)
      continue;
    if (ready <= 0 || !(wait.revents & POLLIN))
      return 0;
    ssize_t k = recv(fd, buf + *got, cap - *got, MSG_DONTWAIT);
    if (k < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
      continue;
    if (k <= 0)
      return 0;
    *got += (size_t)k;
  }
}
static int conn_close(const char *value) {
  while (*value) {
    value += strspn(value, " \t");
    const char *end = value + strcspn(value, ",");
    const char *last = end;
    while (last > value && (last[-1] == ' ' || last[-1] == '\t'))
      last--;
    if (last - value == 5 && !strncasecmp(value, "close", 5))
      return 1;
    value = *end ? end + 1 : end;
  }
  return 0;
}
static int parse_request(char *buf, size_t n, Request *q) {
  if (memchr(buf, 0, n))
    return 0;
  buf[n - 2] = 0; /* the final blank line, still inside this request */
  char *end = strstr(buf, "\r\n");
  if (!end)
    return 0;
  *end = 0;
  char *target = strchr(buf, ' ');
  if (!target)
    return 0;
  *target++ = 0;
  char *version = strchr(target, ' ');
  if (!version)
    return 0;
  *version++ = 0;
  q->http11 = !strcmp(version, "HTTP/1.1");
  if (!q->http11 && strcmp(version, "HTTP/1.0"))
    return 0;
  q->head = !strcmp(buf, "HEAD");
  if (!q->head && strcmp(buf, "GET"))
    return 0;
  size_t len = strlen(target);
  if (*target != '/' || len >= sizeof q->path)
    return 0;
  for (size_t i = 0; i < len; i++)
    if ((unsigned char)target[i] <= ' ' || target[i] == 127)
      return 0;
  memcpy(q->path, target, len + 1);
  q->keep = q->http11;
  int lengthSeen = 0, rangeSeen = 0;
  for (char *line = end + 2; *line; line = end + 2) {
    end = strstr(line, "\r\n");
    if (!end)
      return 0;
    *end = 0;
    size_t name = strspn(line, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!#$%&'*+-.^`_|~");
    if (!name || line[name] != ':')
      return 0;
    line[name] = 0;
    char *value = line + name + 1;
    value += strspn(value, " \t");
    for (const unsigned char *p = (const unsigned char *)value; *p; p++)
      if ((*p < ' ' && *p != '\t') || *p == 127)
        return 0;
    char *last = end;
    while (last > value && (last[-1] == ' ' || last[-1] == '\t'))
      *--last = 0;
    /* This proxy serves bodyless GET/HEAD. Refuse any framing that could consume another request's bytes. */
    if (!strcasecmp(line, "Transfer-Encoding") || !strcasecmp(line, "Expect"))
      return 0;
    if (!strcasecmp(line, "Content-Length")) {
      if (lengthSeen || !*value || strspn(value, "0") != strlen(value))
        return 0;
      lengthSeen = 1;
    }
    if (!strcasecmp(line, "Connection") && conn_close(value))
      q->keep = 0;
    if (!rangeSeen && !strcasecmp(line, "Range")) {
      rangeSeen = 1;
      if (!strncasecmp(value, "bytes=", 6)) {
        value += 6;
        size_t len = strlen(value);
        if (len < sizeof q->range && strspn(value, "0123456789-, ") == len)
          memcpy(q->range, value, len + 1);
      }
    }
  }
  return 1;
}
static int path_id(const char *path, char route, unsigned *id) {
  if (path[0] != '/' || path[1] != route || path[2] != '/' || path[3] < '0' || path[3] > '9')
    return 0;
  char *end;
  errno = 0;
  unsigned long n = strtoul(path + 3, &end, 10);
  if (errno || n > UINT_MAX || (*end != '/' && (route == 'h' || *end)))
    return 0;
  *id = (unsigned)n;
  return 1;
}
/* A muted preview has its own short-lived address. Never share its movie index
   or playback URL with the ordinary header proxy, even for the same file. */
static int preview_index(NetRange *net, Preview *e, const unsigned char *first, long got, long long total) {
  if (total < got || total > INT32_MAX || got < 8 || memcmp(first + 4, "ftyp", 4))
    return 0;
  long long at = 0;
  unsigned char *extra = NULL;
  int ok = 0;
  const unsigned char *p = first;
  long left = got;
  /* Fast-start previews usually need one read. Skip a leading mdat by size,
     and allow a single additional read for a large or trailing movie index. */
  for (int i = 0; i < 32 && at <= total - 8; i++) {
    if (left < 8 || (!memcmp(p + 4, "moov", 4) && preview_u32(p) > (uint32_t)left)) {
      long long size;
      int status;
      if (extra || net_range_get(net, e->url, at, 512 * 1024, &extra, &left, &size, &status, 4000) != NR_OK ||
          status != 206 || size != total || left < 8)
        break;
      p = extra;
    }
    long long len = preview_u32(p);
    if (len < 8 || len > total - at || !memcmp(p + 4, "moof", 4))
      break;
    if (!memcmp(p + 4, "moov", 4)) {
      ok = len <= left && preview_tracks(&e->index, p + 8, (size_t)len - 8, at + 8);
      break;
    }
    at += len;
    if (len >= left)
      left = 0;
    else {
      p += len;
      left -= (long)len;
    }
  }
  free(extra);
  if (ok) {
    e->index.size = total;
    pthread_mutex_lock(&mu);
    ok = preview.id == e->id;
    if (ok)
      preview.index = e->index;
    pthread_mutex_unlock(&mu);
  }
  return ok;
}

static int preview_range(const char *range, long long size, long long *start, long long *end) {
  *start = 0;
  *end = size - 1;
  if (!*range)
    return 1;
  const char *dash = strchr(range, '-');
  if (!dash || range[strspn(range, "0123456789-")] || strchr(dash + 1, '-'))
    return 0;
  if (dash == range) {
    long long n = strtoll(dash + 1, NULL, 10);
    *start = n < size ? size - n : 0;
  } else {
    *start = strtoll(range, NULL, 10);
    if (dash[1]) {
      long long last = strtoll(dash + 1, NULL, 10);
      if (last < size)
        *end = last;
    }
  }
  return *start <= *end;
}

static void serve_preview(int fd, const Request *q, Preview *e) {
  NetRange *net = net_range_new();
  net_range_strict(net, 1);
  unsigned char *buf = NULL;
  long got = 0;
  long long total = e->index.size, at, end;
  int status = 0;
  if (!net || (!total && (net_range_get(net, e->url, 0, 128 * 1024, &buf, &got, &total, &status, 4000) != NR_OK ||
                          status != 206 || !preview_index(net, e, buf, got, total)))) {
    fprintf(stderr, "[btr] audio muted: no usable MP4 index (HTTP %d), keeping artwork\n", status);
    empty_reply(fd, q, "502 Bad Gateway");
    goto done;
  }
  if (!preview_range(q->range, total, &at, &end)) {
    empty_reply(fd, q, "416 Range Not Satisfiable");
    goto done;
  }
  char hdr[320], range[96] = "";
  if (*q->range)
    snprintf(range, sizeof range, "Content-Range: bytes %lld-%lld/%lld\r\n", at, end, total);
  int n = snprintf(hdr, sizeof hdr,
                   "%s %s\r\nContent-Type: video/mp4\r\nAccept-Ranges: bytes\r\n"
                   "%sContent-Length: %lld\r\nConnection: close\r\n\r\n",
                   http_version(q), *q->range ? "206 Partial Content" : "200 OK", range, end - at + 1);
  if (!send_all(fd, hdr, (size_t)n) || q->head)
    goto done;
  /* Reuse the opening bytes. Later requests, including seeks into the index,
     see the same track table and exactly the original sample offsets. */
  if (at < got) {
    long take = (long)(got - at < end - at + 1 ? got - at : end - at + 1);
    preview_patch(&e->index, buf + at, at, take);
    if (!send_all(fd, buf + at, (size_t)take))
      goto done;
    at += take;
  }
  while (at <= end) {
    free(buf);
    buf = NULL;
    pthread_mutex_lock(&mu);
    int current = preview.id == e->id;
    pthread_mutex_unlock(&mu);
    if (!current)
      break;
    long want = end - at + 1 < 512 * 1024 ? (long)(end - at + 1) : 512 * 1024;
    long long size;
    if (net_range_get(net, e->url, at, want, &buf, &got, &size, &status, 5000) != NR_OK || status != 206 ||
        got != want || size != total)
      break;
    preview_patch(&e->index, buf, at, got);
    if (!send_all(fd, buf, (size_t)got))
      break;
    at += got;
  }
done:
  free(buf);
  net_range_free(net);
}

static void serve_source(int fd, const Request *q, unsigned id) {
  Ent e;
  int found = 0;
  pthread_mutex_lock(&mu);
  for (int i = 0; i < NENT; i++)
    if (ents[i].id && ents[i].id == id) {
      e = ents[i];
      found = 1;
      break;
    }
  pthread_mutex_unlock(&mu);
  if (found) {
    Conn c = { .fd = fd, .head = q->head, .version = http_version(q), .e = &e };
    int st = net_pipe_sync(e.url, e.req, q->range, c.head, on_hdr, on_body, &c, 60);
    if (!c.sent) {
      empty_reply(fd, q, "502 Bad Gateway");
      fprintf(stderr, "[hproxy] the source failed (HTTP %d)\n", st);
    }
  } else
    empty_reply(fd, q, "404 Not Found");
}
static void *serve(void *a) {
  plat_thread_background(5);
  int fd = (int)(intptr_t)a;
  char buf[8192];
  size_t got = 0;
  double deadline = mono_s() + 10;
#if SB_HAS_DTS
  ConvOutput out = { .fd = fd };
  Conv *c = NULL;
  unsigned count = 0;
#endif
  for (;;) {
    size_t n = read_request(fd, buf, sizeof buf, &got, deadline);
    if (!n)
      break;
    Request q = { .http11 = 1 };
    if (!parse_request(buf, n, &q)) {
      empty_reply(fd, &q, "400 Bad Request");
      break;
    }
    unsigned id;
#if SB_HAS_DTS
    int conversion = path_id(q.path, 'h', &id);
    if (c) {
      pthread_mutex_lock(&mu);
      int dead = c->dead;
      pthread_mutex_unlock(&mu);
      if (dead)
        break;
    }
    if (c && (!conversion || id != c->id)) {
      conv_detach_output(c, &out);
      c = NULL;
      q.keep = 0;
    }
    if (conversion) {
      if (!c)
        c = conv_attach_output(id, &out);
      if (!c) {
        empty_reply(fd, &q, "404 Not Found");
        break;
      }
      if (++count >= KEEP_REQUESTS)
        q.keep = 0;
      if (!conv_serve(c, &out, &q))
        break;
      got -= n;
      memmove(buf, buf + n, got);
      deadline = mono_s() + KEEP_IDLE_S;
      continue;
    }
#endif
    if (path_id(q.path, 'p', &id)) {
      pthread_mutex_lock(&mu);
      Preview e = preview;
      pthread_mutex_unlock(&mu);
      if (e.id && e.id == id)
        serve_preview(fd, &q, &e);
      else
        empty_reply(fd, &q, "404 Not Found");
    } else if (path_id(q.path, 's', &id))
      serve_source(fd, &q, id);
    else
      empty_reply(fd, &q, "404 Not Found");
    break;
  }
#if SB_HAS_DTS
  if (c)
    conv_detach_output(c, &out);
#endif
  close(fd);
  return NULL;
}
/* Initial headers and non-converter clients also count towards the worker limit. */
static void *serve_worker(void *a) {
  serve(a);
  pthread_mutex_lock(&mu);
  clients--;
  pthread_mutex_unlock(&mu);
  return NULL;
}
static void *accept_loop(void *a) {
  (void)a;
  plat_thread_background(5);
  for (;;) {
    int fd = accept(lsock, NULL, NULL);
    if (fd < 0) {
      if (errno != EINTR)
        SDL_Delay(50); /* descriptor exhaustion would otherwise spin on the accept thread */
      continue;
    }
#ifdef SO_NOSIGPIPE
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    pthread_mutex_lock(&mu);
    if (clients >= PROXY_CLIENTS) {
      pthread_mutex_unlock(&mu);
      close(fd);
      continue;
    }
    clients++;
    pthread_mutex_unlock(&mu);
    pthread_t t;
    if (pthread_create(&t, NULL, serve_worker, (void *)(intptr_t)fd)) {
      close(fd);
      pthread_mutex_lock(&mu);
      clients--;
      pthread_mutex_unlock(&mu);
    } else
      pthread_detach(t);
  }
  return NULL;
}
static int start(void) {
  if (lsock >= 0)
    return 1;
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0)
    return 0;
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = 0; /* this device only, any free port */
  socklen_t al = sizeof a;
  if (bind(s, (struct sockaddr *)&a, sizeof a) || listen(s, 16) || getsockname(s, (struct sockaddr *)&a, &al)) {
    close(s);
    return 0;
  }
  port = ntohs(a.sin_port);
  lsock = s;
  pthread_t t;
  if (pthread_create(&t, NULL, accept_loop, NULL)) {
    close(s);
    lsock = -1;
    return 0;
  }
  pthread_detach(t);
  fprintf(stderr, "[hproxy] on 127.0.0.1:%d\n", port);
  return 1;
}
int hproxy_muted_preview(const char *url, char *out, size_t cap) {
  if (!url || !*url || strlen(url) >= sizeof preview.url || !start())
    return 0;
  pthread_mutex_lock(&mu);
  preview = (Preview){ .id = nextId++ };
  snprintf(preview.url, sizeof preview.url, "%s", url);
  int n = snprintf(out, cap, "http://127.0.0.1:%d/p/%u/preview.mp4", port, preview.id);
  pthread_mutex_unlock(&mu);
  return n > 0 && (size_t)n < cap;
}
void hproxy_stop_preview(void) {
  pthread_mutex_lock(&mu);
  preview = (Preview){ 0 };
  pthread_mutex_unlock(&mu);
}
int hproxy_url(const char *url, const char *req, const char *resp, char *out, size_t cap) {
  if (!start()) {
    snprintf(out, cap, "%s", url);
    return 0;
  }
  pthread_mutex_lock(&mu);
  Ent *e = NULL;
  for (int i = 0; i < NENT; i++)
    if (ents[i].id && !strcmp(ents[i].url, url) && !strcmp(ents[i].req, req ? req : "") &&
        !strcmp(ents[i].resp, resp ? resp : ""))
      e = &ents[i];
  if (!e) {
    e = &ents[entAt];
    entAt = (entAt + 1) % NENT;
    e->id = nextId++;
    snprintf(e->url, sizeof e->url, "%s", url);
    snprintf(e->req, sizeof e->req, "%s", req ? req : "");
    snprintf(e->resp, sizeof e->resp, "%s", resp ? resp : "");
  }
  /* the file's name stays at the end: players and the subtitle reader guess the container from it */
  const char *q = strchr(url, '?'), *sl = url;
  for (const char *p = url; *p && (!q || p < q); p++)
    if (*p == '/')
      sl = p + 1;
  size_t nl = q ? (size_t)(q - sl) : strlen(sl);
  if (nl > 120)
    nl = 0;
  snprintf(out, cap, "http://127.0.0.1:%d/s/%u/%.*s", port, e->id, (int)nl, sl);
  pthread_mutex_unlock(&mu);
  return 1;
}
