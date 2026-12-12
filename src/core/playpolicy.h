#ifndef SB_PLAYPOLICY_H
#define SB_PLAYPOLICY_H
#include "core/store.h"
#include "core/stremio.h"
#include <string.h>
#include <strings.h>

/* The engine serves resolved torrents over loopback. Recognize that route as well as raw torrent addresses. */
static inline int sb_playback_p2p_url(const char *url) {
  if (!strncasecmp(url, "p2p:", 4) || !strncasecmp(url, "magnet:", 7))
    return 1;
  if (strncasecmp(url, "http://", 7))
    return 0;
  const char *host = url + 7;
  size_t len = strcspn(host, ":/?#");
  if (len != 9 || (strncmp(host, "127.0.0.1", len) && strncasecmp(host, "localhost", len)))
    return 0;
  const char *path = host + len;
  if (*path == ':')
    path += 1 + strspn(path + 1, "0123456789");
  return !strncmp(path, "/stream/", 8);
}

static inline int sb_playback_p2p(const Stream *s) {
  return s->p2p || sb_playback_p2p_url(s->url[0] ? s->url : s->ext);
}

static inline int sb_debrid_only(void) {
  return !strcmp(store_get("prefStreamType", "both"), "debrid");
}

static inline int sb_playback_allows(const Stream *s) {
  return !sb_playback_p2p(s) || !sb_debrid_only();
}

static inline int sb_playback_allows_url(const char *url) {
  return !sb_playback_p2p_url(url) || !sb_debrid_only();
}
#endif
