/* Drive the loopback proxy with a local file or the production range reader. */
#include "core/hproxy.h"
#include "core/net.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#ifndef SBD_TEST_HTTP
NetRange *net_range_new(void) {
  return malloc(1);
}
void net_range_free(NetRange *r) {
  free(r);
}
void net_range_follow(NetRange *r, int on) {
  (void)r;
  (void)on;
}
void net_range_refresh(NetRange *r) {
  (void)r;
}
void net_range_strict(NetRange *r, int on) {
  (void)r;
  (void)on;
}
const char *net_range_url(NetRange *r) {
  (void)r;
  return "";
}
const char *net_range_why(NetRange *r) {
  (void)r;
  return "";
}
long net_range_conns(NetRange *r) {
  (void)r;
  return 1;
}
void net_range_info(void) {}
int net_range_get(NetRange *r, const char *path, long long at, long n, unsigned char **out, long *got, long long *total,
                  int *status, int timeout) {
  (void)r;
  (void)timeout;
  int fd = open(path, O_RDONLY);
  struct stat st;
  *out = NULL;
  *got = 0;
  if (fd < 0)
    return -1;
  int rc = fstat(fd, &st);
  if (!rc) {
    *total = st.st_size;
    *status = 206;
    *out = malloc((size_t)n);
    if (*out)
      *got = pread(fd, *out, (size_t)n, at);
  }
  close(fd);
  return rc || !*out || *got < 0 ? -1 : 0;
}
int net_pipe_sync(const char *u, const char *h, const char *range, int head, NetHdrSink hs, NetSink ns, void *ud, int sec) {
  (void)u;
  (void)h;
  (void)range;
  (void)head;
  (void)hs;
  (void)ns;
  (void)ud;
  (void)sec;
  return -1;
}
#else
const char *plat_device_name(void) { return "fixture"; }
const char *update_current(void) { return "test"; }
#endif
int plat_mem_free_mb(void) {
  return -1;
}
int plat_mem_total_mb(void) {
  return -1;
}
void plat_thread_background(int nice) {
  (void)nice;
}
int main(int argc, char **argv) {
  if (argc < 2 || argc > 4)
    return 2;
  if (argc == 3 && !strcmp(argv[2], "silent")) {
    char local[128];
    if (!hproxy_muted_preview(argv[1], local, sizeof local))
      return 1;
    puts(local);
    fflush(stdout);
    getchar();
    return 0;
  }
  int flags = HC_COPYAUDIO | HC_FMP4, ord = 0;
  for (int i = 2; i < argc; i++) {
    if (!strcmp(argv[i], "dv81"))
      flags |= HC_DV81;
    else if (!strcmp(argv[i], "dvh1"))
      flags |= HC_DVH1;
    else if (!strcmp(argv[i], "muxed"))
      flags |= HC_MUXED;
    else if (!strcmp(argv[i], "supplemental"))
      flags |= HC_SUPPLEMENTAL;
    else if (!strcmp(argv[i], "ts-dts"))
      flags = HC_KEEP_DV81;
    else if (!strcmp(argv[i], "ts-base"))
      flags = 0;
    else if (!strcmp(argv[i], "ts-copy"))
      flags = HC_COPYAUDIO;
    else if (!strcmp(argv[i], "ts-second")) {
      flags = HC_COPYAUDIO;
      ord = 1;
    }
    else
      return 2;
  }
  hls_conv_start(argv[1], ord, flags);
  char url[256], err[160];
  int s = 0;
  for (int i = 0; !s && i < 500; i++) {
    s = hls_conv_poll(url, sizeof url, err, sizeof err, NULL);
    if (!s)
      usleep(10000);
  }
  if (s != 1) {
    fprintf(stderr, "conversion failed: %s\n", s ? err : "timed out");
    return 1;
  }
  puts(url);
  fflush(stdout);
  getchar();
  HlsConvStats stats = hls_conv_stats();
  fprintf(stderr, "proxy totals: playlists=%u inits=%u video=%u audio=%u cuts=%u pack=%s\n",
          stats.playlists, stats.inits, stats.video, stats.audio, stats.cuts, stats.packError[0] ? stats.packError : "none");
  hls_conv_stop();
  return 0;
}
