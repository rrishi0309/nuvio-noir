/* stderr becomes a pipe; a thread reads it, passes every byte on to where stderr went before (so the terminal
   and /tmp/<appid>.log read as they always did) and keeps each line scrubbed and time-stamped in applog.log in
   the data folder (400 KB, then the newer half is kept) and in memory (the last 300). A crash puts stderr back
   before the crash report is written, so the report reaches the terminal / device log even though this
   thread never sees it. */
#include "core/applog.h"
#include "core/logseal.h"
#include "core/update.h"
#include "platform/plat.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#if defined(__arm__) && defined(__linux__)
#include <ucontext.h>
#endif
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#ifdef __ANDROID__
#include <sys/socket.h>
#endif
#ifndef SB_APP_ID
#define SB_APP_ID "io.github.rrishi0309.nuvionoir"
#endif

#define APPLOG_MAX (400 * 1024)
#define RING 300
#define SUMMARIES 20
#define LOG_HEADER "@applog-seq "
static int teeFd = -1, fileFd = -1, pipeR = -1;
static int errFd =
    2; /* stderr's own fd: 2, except in a Windows app started without a console, where it is whatever freopen gave */
static volatile int exiting, drained;
static int sideR = -1, sideW = -1;
/* this build's id: tools/elfstrip.py writes a hash of the linked binary over the dots, so a crash report names the
   exact build its addresses belong to (getlogs.js names them only from that build's symbols) */
__attribute__((used)) static const char buildId[] = "SBBUILDID:................................";
const char *applog_build_id(void) {
  return buildId + 10;
}
static char filePath[1100],
    crashVer[32] = "?"; /* (the version read before any crash: nothing is read in the handler) */
static long fileSize;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static char *ring[RING];
static int ringHead, ringN;
static uint64_t logSeq, fileSeq;
static char *summaries[SUMMARIES];
static unsigned summaryHead, summaryN;
/* Keep significant transitions in this session even after routine frame and
   provider messages have displaced them from the last 400 lines. Protected by mu. */
enum { PLAY_EVENTS = 48 };
static char *events[PLAY_EVENTS], *frameStats;
static unsigned eventHead, eventN;
/* One scrubbed summary per lookup and media type. A Home refresh can log
   dozens of catalogues and must not evict a movie's playback errors. */
static const char *const lookupTags[] = {
  "[catalog] kind=", "[streams] kind=", "[best] kind=", "[episodes] order=", "[guide] day="
};
enum { LOOKUP_KINDS = 4 };
static char lookup[sizeof lookupTags / sizeof *lookupTags][LOOKUP_KINDS][320];
static void remember_playback(const char *line) {
  const char *text = strchr(line, ' ');
  if (!text)
    return;
  text++;
  if (!strncmp(text, "[frame] ", 8) && strstr(text, "UI work p99/max")) {
    free(frameStats);
    frameStats = strdup(line);
    return;
  }
  for (size_t i = 0; i < sizeof lookupTags / sizeof *lookupTags; ++i) {
    size_t n = strlen(lookupTags[i]);
    if (strncmp(text, lookupTags[i], n))
      continue;
    const char *value = text + n;
    int kind = !strncmp(value, "movie ", 6) ? 0 : !strncmp(value, "series ", 7) ? 1 :
               !strncmp(value, "live ", 5) ? 2 : 3;
    size_t len = strlen(line);
    if (len < sizeof lookup[i][kind])
      memcpy(lookup[i][kind], line, len + 1);
    return;
  }
  static const char *const prefixes[] = {
    "[playback] ",   "[sound] ",     "[starfish] ",  "[player] first picture ", "[dts] input ",
    "[dts] track=",  "[dts] converter failed", "[dts] falling back", "[dts] local stream failed",
    "[dts] range ",  "[dv] input ",  "[dv] output ", "[dv] display ",           "[btr] audio ",
    "[dv] summary ", "[life] away:", "[life] back:", "[video] error ",          "[player] the TV's player "
  };
  for (size_t i = 0; i < sizeof prefixes / sizeof *prefixes; i++) {
    if (strncmp(text, prefixes[i], strlen(prefixes[i])))
      continue;
    char *copy = strdup(line);
    if (!copy)
      return;
    free(events[eventHead]);
    events[eventHead] = copy;
    eventHead = (eventHead + 1) % PLAY_EVENTS;
    if (eventN < PLAY_EVENTS)
      eventN++;
    break;
  }
}
static char *read_file(const char *p, size_t max);

static int write_all(int fd, const char *p, size_t n) {
  while (n && fd >= 0) {
    ssize_t w = write(fd, p, n);
    if (w < 0) {
      if (errno == EINTR)
        continue;
      break;
    }
    if (!w)
      break;
    p += w;
    n -= (size_t)w;
  }
  return n == 0;
}
/* 2026-10-25T10:33:00.123Z, as new Date().toISOString() */
static void iso_now(char out[32]) {
  struct timeval tv;
  gettimeofday(&tv, NULL);
  time_t t = tv.tv_sec;
  struct tm tm;
  size_t n = gmtime_r(&t, &tm) ? strftime(out, 25, "%Y-%m-%dT%H:%M:%S", &tm) : 0;
  if (!n) {
    snprintf(out, 32, "%s", "unknown-time");
    return;
  }
  unsigned ms = (unsigned)(tv.tv_usec / 1000) % 1000;
  snprintf(out + n, 32 - n, ".%03uZ", ms);
}
/* The first line's sequence travels with the file when its old half is dropped. Older files start at 1. */
static uint64_t log_header(char *line) {
  if (strncmp(line, LOG_HEADER, sizeof LOG_HEADER - 1))
    return 0;
  return strtoull(line + sizeof LOG_HEADER - 1, NULL, 10);
}
static void remember_summary(const char *line) {
  const char *p = strchr(line, ' ');
  if (!p || strncmp(p + 1, "[dv] summary ", 13))
    return;
  char *s = strdup(line);
  if (!s)
    return;
  free(summaries[summaryHead]);
  summaries[summaryHead] = s;
  summaryHead = (summaryHead + 1) % SUMMARIES;
  if (summaryN < SUMMARIES)
    summaryN++;
}
static void rotate(void) {
  FILE *f = fopen(filePath, "rb");
  if (!f)
    return;
  fseek(f, 0, SEEK_END);
  long n = ftell(f);
  long from = n - APPLOG_MAX / 2;
  if (from < 0)
    from = 0;
  if (n <= 0 || fseek(f, 0, SEEK_SET)) {
    fclose(f);
    return;
  }
  char *b = malloc((size_t)n + 1);
  size_t g = b ? fread(b, 1, (size_t)n, f) : 0;
  fclose(f);
  if (g != (size_t)n) {
    free(b);
    return;
  }
  b[g] = 0;
  uint64_t first = log_header(b);
  size_t k = first ? strcspn(b, "\n") : 0;
  if (first && k < g)
    k++;
  if (!first)
    first = 1;
  while (k < (size_t)from) {
    if (b[k++] == '\n')
      first++;
  }
  while (k < g && k && b[k - 1] != '\n') {
    if (b[k++] == '\n')
      first++;
  }
  char tmp[1200];
  snprintf(tmp, sizeof tmp, "%s.tmp", filePath);
  FILE *o = fopen(tmp, "wb");
  if (o) {
    int head = fprintf(o, LOG_HEADER "%" PRIu64 "\n", first);
    int ok = head > 0 && fwrite(b + k, 1, g - k, o) == g - k;
    ok = fclose(o) == 0 && ok;
    if (ok && !rename(tmp, filePath)) {
      close(fileFd);
      fileFd = open(filePath, O_WRONLY | O_APPEND);
      if (fileFd >= 0)
        fcntl(fileFd, F_SETFD, FD_CLOEXEC);
      fileSize = head + (long)(g - k);
    } else
      unlink(tmp);
  }
  free(b);
}
static void take_line(const char *line) {
  if (!*line)
    return;
  char *s = logscrub_line(line), ts[32];
  if (!s)
    return;
  iso_now(ts);
  size_t n = strlen(ts) + 1 + strlen(s) + 1;
  char *e = malloc(n + 1);
  if (!e) {
    free(s);
    return;
  }
  snprintf(e, n + 1, "%s %s\n", ts, s);
  free(s);
  pthread_mutex_lock(&mu);
  if (fileSeq == logSeq && fileFd >= 0) {
    if (write_all(fileFd, e, n)) {
      fileSeq++;
      fileSize += (long)n;
      if (fileSize > APPLOG_MAX)
        rotate();
    } else if (ftruncate(fileFd, fileSize)) {
      /* Keep a failed write from becoming a phantom sequence on the next launch. */
      close(fileFd);
      fileFd = -1;
    }
  }
  logSeq++;
  e[n - 1] = 0;
  remember_summary(e);
  remember_playback(e);
  if (ringN == RING) {
    free(ring[ringHead]);
    ring[ringHead] = e;
    ringHead = (ringHead + 1) % RING;
  } else
    ring[(ringHead + ringN++) % RING] = e;
  pthread_mutex_unlock(&mu);
}
static void feed_lines(const char *buf, size_t n, char *line, size_t *ln) {
  for (size_t i = 0; i < n; i++) {
    if (buf[i] == '\n' || *ln == 4095) {
      line[*ln] = 0;
      take_line(line);
      *ln = 0;
      if (buf[i] == '\n')
        continue;
    }
    line[(*ln)++] = buf[i];
  }
}
#ifdef __ANDROID__
static void take_side(void) {
  static char sideBuf[32768], sideLine[4096];
  ssize_t m;
  while ((m = recv(sideR, sideBuf, sizeof sideBuf, MSG_DONTWAIT)) > 0) {
    write_all(teeFd, sideBuf, (size_t)m);
    size_t sl = 0;
    feed_lines(sideBuf, (size_t)m, sideLine, &sl);
    if (sl) {
      sideLine[sl] = 0;
      take_line(sideLine);
    }
  }
}
#endif
static void *reader(void *arg) {
  (void)arg;
  static char buf[8192], line[4096];
  size_t ln = 0;
  for (;;) {
    struct pollfd p[2] = { { pipeR, POLLIN, 0 }, { sideR, POLLIN, 0 } };
    int r = poll(p, sideR >= 0 ? 2 : 1, exiting ? 0 : 250);
    if (r <= 0) {
      if (exiting)
        break;
      continue;
    }
#ifdef __ANDROID__
    if (sideR >= 0 && (p[1].revents & POLLIN))
      take_side();
#endif
    if (!(p[0].revents & (POLLIN | POLLHUP | POLLERR)))
      continue;
    ssize_t n = read(pipeR, buf, sizeof buf);
    if (n == 0)
      break;
    if (n < 0) {
      if (errno == EAGAIN || errno == EINTR)
        continue;
      break;
    }
    write_all(teeFd, buf, (size_t)n);
    feed_lines(buf, (size_t)n, line, &ln);
  }
#ifdef __ANDROID__
  if (sideR >= 0)
    take_side();
#endif
  drained = 1;
  return NULL;
}
/* the normal end: what is still in the pipe reaches the terminal before the process goes */
static void at_exit(void) {
  if (teeFd < 0)
    return;
  fflush(stderr);
  dup2(teeFd, errFd);
  exiting = 1;
  for (int i = 0; i < 100 && !drained; i++)
    usleep(5000);
}
/* ---- crashes: stderr straight to its old place, the pipe's rest after it, then the app's own handler ---- */
static const int SIGS[] = { SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGALRM };
static struct sigaction oldAct[sizeof SIGS / sizeof SIGS[0]];
static void drain_now(void) {
  char b[4096];
  ssize_t n;
  dup2(teeFd, errFd);
  while ((n = read(pipeR, b, sizeof b)) > 0)
    write_all(teeFd, b, (size_t)n);
#ifdef __ANDROID__
  if (sideR >= 0) {
    static char sideBuf[32768];
    while ((n = recv(sideR, sideBuf, sizeof sideBuf, MSG_DONTWAIT)) > 0)
      write_all(teeFd, sideBuf, (size_t)n);
  }
#endif
}
static void on_signal(int sig, siginfo_t *si, void *uc) {
  drain_now();
  if (fileFd >= 0) { /* a mark in the kept log: the next share shows that the app died here */
    char m[64] = "[crash] signal ";
    size_t k = strlen(m);
    char d[8];
    int nd = 0, v = sig;
    do {
      d[nd++] = (char)('0' + v % 10);
      v /= 10;
    } while (v && nd < 8);
    while (nd)
      m[k++] = d[--nd];
    m[k++] = '\n';
    write_all(fileFd, m, k);
#if defined(__arm__) && defined(__linux__)
    { /* where: the version, the address, the code and its caller, the code addresses found on the stack (the calls
         that led there, for tools/getlogs.js to name), and where the app's own libraries were loaded */
      ucontext_t *u = uc;
      char b[600];
      int n = snprintf(b, sizeof b, "[crash] version %s build %.12s addr %p pc %p lr %p\n", crashVer, buildId + 10,
                       si ? si->si_addr : NULL, (void *)u->uc_mcontext.arm_pc, (void *)u->uc_mcontext.arm_lr);
      if (n > 0)
        write_all(fileFd, b, (size_t)n);
      extern char __executable_start[], etext[];
      unsigned long lo = (unsigned long)__executable_start, hi = (unsigned long)etext;
      const unsigned long *sp = (const unsigned long *)u->uc_mcontext.arm_sp;
      int k2 = snprintf(b, sizeof b, "[crash] stack"), got = 0;
      for (int w = 0; w < 256 && got < 24 && k2 < (int)sizeof b - 12; w++) {
        unsigned long v = sp[w];
        if (v >= lo && v < hi && (v & 1) == 0) {
          k2 += snprintf(b + k2, sizeof b - k2, " %lx", v);
          got++;
        }
      }
      b[k2++] = '\n';
      write_all(fileFd, b, (size_t)k2);
      int mf = open("/proc/self/maps", O_RDONLY);
      if (mf >= 0) {
        static char mb[4096];
        static char ln[512];
        size_t ll = 0;
        ssize_t r; /* line by line, the whole file */
        while ((r = read(mf, mb, sizeof mb)) > 0)
          for (ssize_t q = 0; q < r; q++) {
            if (mb[q] != '\n') {
              if (ll < sizeof ln - 1)
                ln[ll++] = mb[q];
              continue;
            }
            ln[ll] = 0;
            if (strstr(ln, "r-xp") && (strstr(ln, "stremioorigin") || strstr(ln, "libsbengine") ||
                                       strstr(ln, "libsbdts") || strstr(ln, "libstarfish") ||
                                       strstr(ln, "libseekpreview") || strstr(ln, "libc-") || strstr(ln, "libstdc"))) {
              ln[ll] = '\n';
              write_all(fileFd, "[crash] map ", 12);
              write_all(fileFd, ln, ll + 1);
            }
            ll = 0;
          }
        close(mf);
      }
      write_all(fileFd, "[crash] end\n", 12);
    }
#endif
  }
  for (size_t i = 0; i < sizeof SIGS / sizeof SIGS[0]; i++)
    if (SIGS[i] == sig) {
      struct sigaction *o = &oldAct[i];
      if (o->sa_flags & SA_SIGINFO) {
        if (o->sa_sigaction)
          o->sa_sigaction(sig, si, uc);
      } else if (o->sa_handler != SIG_DFL && o->sa_handler != SIG_IGN)
        o->sa_handler(sig);
      signal(sig, SIG_DFL);
      raise(sig); /* the app's handler came back (or there was none): the default end */
    }
}
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SB_ASAN_ON 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(SB_ASAN_ON)
void __sanitizer_set_death_callback(void (*cb)(void));
static void on_asan_death(void) {
  drain_now();
} /* its report went into the pipe: hand it on before the exit */
#endif

void applog_start(const char *dataDir) {
  if (teeFd >= 0)
    return;
  snprintf(crashVer, sizeof crashVer, "%s", update_current());
  snprintf(filePath, sizeof filePath, "%s/applog.log", dataDir);
  fileFd = open(filePath, O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fileFd < 0 && (errno == EACCES || errno == EPERM)) {
    unlink(filePath);
    fileFd = open(filePath, O_WRONLY | O_CREAT | O_APPEND, 0644);
  } /* left by another user (a development run as root): a new one, or nothing would be kept, a crash's mark included */
  if (fileFd >= 0) {
    struct stat st;
    if (!fstat(fileFd, &st))
      fileSize = (long)st.st_size;
    if (fileSize > APPLOG_MAX)
      rotate();
    char *kept = read_file(filePath, APPLOG_MAX + 65536);
    if (kept && *kept) {
      size_t n = strlen(kept);
      uint64_t first = log_header(kept);
      char *s = first ? strchr(kept, '\n') : NULL;
      logSeq = first ? first - 1 : 0;
      for (s = first ? (s ? s + 1 : kept + n) : kept; *s;) {
        char *end = strchr(s, '\n');
        if (end)
          *end = 0;
        logSeq++;
        remember_summary(s);
        if (!end)
          break;
        s = end + 1;
      }
      fileSeq = logSeq;
      if (kept[n - 1] && write_all(fileFd, "\n", 1))
        fileSize++;
    }
    free(kept);
  }
  int unclean =
      0; /* did the last session end with its own exit line? (the TV ends an app for memory without a word to it) */
  {
    int fd = open(filePath, O_RDONLY);
    if (fd >= 0) {
      static char t[16385];
      off_t n = lseek(fd, 0, SEEK_END), from = n > 16384 ? n - 16384 : 0;
      lseek(fd, from, SEEK_SET);
      ssize_t g = read(fd, t, 16384);
      close(fd);
      if (g > 0) {
        t[g] = 0;
        char *st = NULL;
        for (char *q = t; (q = strstr(q, "[start] ")); q++)
          st = q;
        if (st && !strstr(st, "[exit]") && !strstr(st, "[crash]"))
          unclean = 1;
      }
    }
  }
  int p[2];
  fflush(stderr);
  if (pipe(p))
    return;
  {
    int f = fileno(stderr);
    errFd = f >= 0 ? f : 2;
  }
  teeFd = dup(errFd);
  if (teeFd < 0) {
    close(p[0]);
    close(p[1]);
    return;
  }
  fcntl(teeFd, F_SETFD, FD_CLOEXEC);
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  if (fileFd >= 0)
    fcntl(fileFd, F_SETFD, FD_CLOEXEC);
  fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK);
#ifdef F_SETPIPE_SZ
  fcntl(p[1], F_SETPIPE_SZ,
        1 << 20); /* room for bursts while the thread writes the file: the main thread must never wait on a log line */
#endif
  pipeR = p[0];
#ifdef __ANDROID__
  {
    int sp[2];
    if (socketpair(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0, sp) == 0) {
      sideR = sp[0];
      sideW = sp[1];
    }
  }
#endif
  dup2(p[1], errFd);
  close(p[1]);
  setvbuf(stderr, NULL, _IOLBF, 0);
  pthread_t t;
  if (pthread_create(&t, NULL, reader, NULL)) {
    dup2(teeFd, errFd);
#ifdef __ANDROID__
    if (sideR >= 0) {
      close(sideR);
      close(sideW);
      sideR = sideW = -1;
    }
#endif
    return;
  }
  pthread_detach(t);
  for (size_t i = 0; i < sizeof SIGS / sizeof SIGS[0]; i++) {
    struct sigaction o;
    sigaction(SIGS[i], NULL, &o);
    oldAct[i] = o;
    if (SIGS[i] == SIGALRM && !(o.sa_flags & SA_SIGINFO) && (o.sa_handler == SIG_DFL || o.sa_handler == SIG_IGN))
      continue; /* nobody listens for it */
    struct sigaction a;
    memset(&a, 0, sizeof a);
    a.sa_sigaction = on_signal;
    a.sa_flags = SA_SIGINFO;
    sigemptyset(&a.sa_mask);
    sigaction(SIGS[i], &a, NULL);
  }
#if defined(__SANITIZE_ADDRESS__) || defined(SB_ASAN_ON)
  __sanitizer_set_death_callback(on_asan_death);
#endif
  atexit(at_exit);
  if (unclean)
    fprintf(
        stderr,
        "[start] the last session ended without its exit line: the TV ended it (memory) or it stopped answering (its last [mem] lines above say how big it was)\n");
}

int applog_side_fd(void) {
  return sideW;
}

/* ---- the bundle ---- */
typedef struct {
  char *p;
  size_t n, cap;
} Buf;
static void b_add(Buf *b, const char *s) {
  size_t l = strlen(s);
  if (b->n + l + 1 > b->cap) {
    b->cap = (b->n + l + 1) * 2 + 256;
    b->p = realloc(b->p, b->cap);
  }
  memcpy(b->p + b->n, s, l + 1);
  b->n += l;
}
static char *read_file(const char *p, size_t max) {
  FILE *f = fopen(p, "rb");
  if (!f)
    return NULL;
  char *b = malloc(max + 1);
  if (b) {
    size_t n = fread(b, 1, max, f);
    b[n] = 0;
  }
  fclose(f);
  return b;
}
static int page_line(AppLogLine *out, uint64_t seq, const char *text) {
  out->seq = seq;
  out->text = strdup(text);
  return out->text != NULL;
}
size_t applog_page(uint64_t since, AppLogLine *out, size_t cap, uint64_t *next) {
  size_t n = 0;
  pthread_mutex_lock(&mu);
  if (since > logSeq)
    since = 0; /* the log was removed or could not be written before a restart */
  uint64_t first = logSeq + 1 - (unsigned)ringN;
  if (since + 1 < first && filePath[0]) {
    char *kept = read_file(filePath, APPLOG_MAX + 65536);
    if (kept) {
      uint64_t seq = log_header(kept);
      char *s = seq ? strchr(kept, '\n') : NULL;
      s = seq ? (s ? s + 1 : kept + strlen(kept)) : kept;
      if (!seq)
        seq = 1;
      while (*s && seq < first && seq <= fileSeq && n < cap) {
        char *end = strchr(s, '\n');
        if (end)
          *end = 0;
        if (seq > since) {
          if (!page_line(out + n, seq, s))
            break;
          n++;
        }
        if (!end)
          break;
        s = end + 1;
        seq++;
      }
      free(kept);
    }
  }
  for (int i = 0; i < ringN && n < cap; i++)
    if (first + (unsigned)i > since) {
      if (!page_line(out + n, first + (unsigned)i, ring[(ringHead + i) % RING]))
        break;
      n++;
    }
  *next = n ? out[n - 1].seq : since;
  pthread_mutex_unlock(&mu);
  return n;
}
char *applog_dolby_summaries(void) {
  Buf b = { 0 };
  pthread_mutex_lock(&mu);
  for (unsigned i = 0; i < summaryN; i++) {
    b_add(&b, summaries[(summaryHead + SUMMARIES - summaryN + i) % SUMMARIES]);
    b_add(&b, "\n");
  }
  pthread_mutex_unlock(&mu);
  return b.p ? b.p : strdup("");
}
static void json_str(const char *j, const char *key, char *out,
                     size_t cap) { /* a flat "key": "value" from a small system file */
  out[0] = 0;
  char k[64];
  snprintf(k, sizeof k, "\"%s\"", key);
  const char *p = j ? strstr(j, k) : NULL;
  if (!p)
    return;
  p = strchr(p + strlen(k), ':');
  if (!p)
    return;
  p = strchr(p, '"');
  if (!p)
    return;
  p++;
  size_t i = 0;
  while (*p && *p != '"' && i + 1 < cap)
    out[i++] = *p++;
  out[i] = 0;
}
static long proc_kb(const char *file, const char *key) {
  char *t = read_file(file, 16384);
  if (!t)
    return -1;
  char *p = strstr(t, key);
  long v = p ? atol(p + strlen(key)) : -1;
  free(t);
  return v;
}
/* the device lines both the Share logs bundle and the network log start with */
static void bundle_head(Buf *bp) {
  Buf b = *bp;
  char ts[32], l[512];
  iso_now(ts);
  snprintf(l, sizeof l, "Nuvio Noir logs - %s\n", ts);
  b_add(&b, l);
  snprintf(l, sizeof l, "app %s %s (build %.12s)", SB_APP_ID, update_current(), buildId + 10);
  b_add(&b, l);
  char *os = read_file("/var/run/nyx/os_info.json", 8192), *di = read_file("/var/run/nyx/device_info.json", 8192);
  if (os) {
    char r[64], c[64], n[64], bid[64];
    json_str(os, "webos_release", r, sizeof r);
    json_str(os, "core_os_release", c, sizeof c);
    json_str(os, "webos_name", n, sizeof n);
    json_str(os, "webos_build_id", bid, sizeof bid);
    snprintf(l, sizeof l, "\nwebOS %s (%s) %s", r[0] ? r : c[0] ? c : "?", n, bid);
    b_add(&b, l);
  } else {
    snprintf(l, sizeof l, "\n%s", plat_device_name());
    b_add(&b, l);
  }
  if (di) {
    char m[96], h[96];
    json_str(di, "device_name", m, sizeof m);
    json_str(di, "hardware_id", h, sizeof h);
    snprintf(l, sizeof l, "\nmodel %s", m[0] ? m : h);
    b_add(&b, l);
  }
  free(os);
  free(di);
  long rss = proc_kb("/proc/self/status", "VmRSS:"), avail = proc_kb("/proc/meminfo", "MemAvailable:");
  char rs[24] = "?", av[24] = "?";
  if (rss >= 0)
    snprintf(rs, sizeof rs, "%ld", rss / 1024);
  if (avail >= 0)
    snprintf(av, sizeof av, "%ld", avail / 1024);
  snprintf(l, sizeof l, "\nnative · app %s MB · TV free %s MB · up %u s", rs, av, (unsigned)(SDL_GetTicks() / 1000));
  b_add(&b, l);
  *bp = b;
}
char *applog_bundle(void) {
  Buf b = { 0 };
  bundle_head(&b);
#ifdef __ANDROID__
  const char *lastExit = getenv("SB_ANDROID_LAST_EXIT");
  if (lastExit && *lastExit) {
    char l[512];
    snprintf(l, sizeof l, "\n\n[android] previous process exit: %s", lastExit);
    b_add(&b, l);
  }
#endif
  pthread_mutex_lock(&mu);
  int anyLookup = 0;
  for (size_t i = 0; i < sizeof lookupTags / sizeof *lookupTags; ++i)
    for (int k = 0; k < LOOKUP_KINDS; ++k) {
      if (!lookup[i][k][0])
        continue;
      if (!anyLookup)
        b_add(&b, "\n\n== latest lookups this session (UTC) ==");
      anyLookup = 1;
      b_add(&b, "\n");
      b_add(&b, lookup[i][k]);
    }
  if (eventN || frameStats) {
    b_add(&b, "\n\n== playback this session (UTC) ==\n");
    for (unsigned i = 0; i < eventN; i++) {
      b_add(&b, events[(eventHead + PLAY_EVENTS - eventN + i) % PLAY_EVENTS]);
      b_add(&b, "\n");
    }
    if (frameStats)
      b_add(&b, frameStats);
  }
  pthread_mutex_unlock(&mu);
  b_add(&b, "\n\n== app ==\n");
  /* the last 400 lines of the kept file (each scrubbed again, as the helper did), else the ones in memory */
  char *f = fileFd >= 0 ? read_file(filePath, APPLOG_MAX + 65536) : NULL, *p = NULL;
  int lines = 0; /* (a file it could not write to: the lines in memory) */
  long lastCrash = -1;
  if (f) {
    for (char *q = f; (q = strstr(q, "[crash] signal")); q++)
      lastCrash = q - f;
  } /* (found before the lines below are cut up) */
  if (f && *f) {
    size_t n = strlen(f);
    p = f + n;
    while (p > f && lines <= 400) {
      p--;
      if (*p == '\n')
        lines++;
    }
    if (*p == '\n')
      p++;
    for (char *s = p; *s;) {
      char *e = strchr(s, '\n');
      if (e)
        *e = 0;
      if (*s && !log_header(s)) {
        char *c = logscrub_line(s);
        b_add(&b, c);
        b_add(&b, "\n");
        free(c);
      }
      if (!e)
        break;
      s = e + 1;
    }
  } else {
    pthread_mutex_lock(&mu);
    for (int i = 0; i < ringN; i++) {
      b_add(&b, ring[(ringHead + i) % RING]);
      b_add(&b, "\n");
    }
    pthread_mutex_unlock(&mu);
  }
  /* the last crash, with the lines before it, when it is further back than the lines above (the app was opened again
     and used before the logs were shared: its report must still be there) */
  if (f && *f && lastCrash >= 0) {
    char *c = f + lastCrash;
    if (c < p) {
      char *from = c;
      int back = 0;
      while (from > f && back <= 60) {
        from--;
        if (*from == '\n')
          back++;
      }
      if (*from == '\n')
        from++;
      char *to = strstr(c, "[crash] end");
      to = to ? strchr(to, '\n') : NULL;
      if (!to) {
        to = c;
        for (int q = 0; q < 40 && to && *to; q++) {
          to = strchr(to, '\n');
          if (to)
            to++;
        }
      }
      b_add(&b, "\n== the last crash ==\n");
      for (char *s = from; *s && (!to || s < to);) {
        char *e = strchr(s, '\n');
        if (e)
          *e = 0;
        if (*s) {
          char *cl = logscrub_line(s);
          b_add(&b, cl);
          b_add(&b, "\n");
          free(cl);
        }
        if (!e)
          break;
        s = e + 1;
      }
    }
  }
  free(f);
  /* what the TV itself said about this app: its memory manager's lists (which apps were biggest when it ended one)
     and the launches (an "autoReload" is the TV starting it again after ending it) */
  char *m = read_file("/var/log/messages", 262144);
  if (m) {
    b_add(&b, "\n== system ==\n");
    const char *lns[60];
    int k = 0;
    for (char *s = m; *s;) {
      char *e = strchr(s, '\n');
      if (e)
        *e = 0;
      if (strstr(s, SB_APP_ID) || strstr(s, "stremioorigin") || strstr(s, "memchute") || strstr(s, "Out of memory") ||
          strstr(s, "Killed process")) {
        lns[k % 60] = s;
        k++;
      }
      if (!e)
        break;
      s = e + 1;
    }
    for (int i = k > 60 ? k - 60 : 0; i < k; i++) {
      char *c = logscrub_line(lns[i % 60]);
      b_add(&b, c);
      b_add(&b, "\n");
      free(c);
    }
    free(m);
  }
  return b.p;
}

/* A complete private snapshot, written atomically. */
static int save_snapshot(const char *name, const char *text) {
  char path[1200], tmp[1200];
  const char *dir = plat_data_dir();
  if (!dir || !*dir || !text)
    return 0;
  snprintf(path, sizeof path, "%s/%s", dir, name);
  snprintf(tmp, sizeof tmp, "%s/%s.XXXXXX", dir, name);
  int fd = mkstemp(tmp);
  if (fd < 0)
    return 0;
  FILE *f = fdopen(fd, "w");
  int ok = 0;
  if (f) {
    ok = fputs(text, f) >= 0;
    if (fclose(f))
      ok = 0;
  } else
    close(fd);
  ok = ok && !rename(tmp, path);
  if (!ok)
    unlink(tmp);
  return ok;
}

void applog_tvprobe(const char *report) {
  if (!save_snapshot("applog-tvprobe.log", report))
    fprintf(stderr, "[tvprobe] could not save the local report\n");
}

static int shareState, shareRunning;
static void *share_job(void *arg) {
  char *raw = applog_bundle();
  char *text = raw ? logscrub_share(raw) : NULL;
  free(raw);
  int ok = save_snapshot("applog-share.txt", text);
  free(text);
  pthread_mutex_lock(&mu);
  shareState = ok ? 1 : -1;
  shareRunning = 0;
  pthread_mutex_unlock(&mu);
  return NULL;
}

void applog_share_start(void) {
  pthread_mutex_lock(&mu);
  if (!shareRunning) {
    pthread_t th;
    shareState = 0;
    shareRunning = 1;
    if (!pthread_create(&th, NULL, share_job, NULL))
      pthread_detach(th);
    else {
      shareState = -1;
      shareRunning = 0;
    }
  }
  pthread_mutex_unlock(&mu);
}
int applog_share_state(void) {
  pthread_mutex_lock(&mu);
  int state = shareState;
  pthread_mutex_unlock(&mu);
  return state;
}
char *applog_share_read(void) {
  char path[1200];
  const char *dir = plat_data_dir();
  if (!dir || !*dir)
    return NULL;
  snprintf(path, sizeof path, "%s/applog-share.txt", dir);
  return read_file(path, 4 * 1024 * 1024);
}
