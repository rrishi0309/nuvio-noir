#ifndef SB_PLAYPOLICY_H
#define SB_PLAYPOLICY_H
#include "core/mkvsubs.h"
#include "core/soundpath.h"
#include "core/store.h"
#include "core/stremio.h"
#include <stdlib.h>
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

/* A local remux is a single retry of a direct file, only for a native startup error.
   The webOS adapter reports a list of numeric codes with optional sanitized categories. */
typedef struct {
  int pictured, trailer, hls, p2p, alternate, converted, seeking;
} SbStartup;
static inline int sb_playback_rescue_candidate(SbStartup p, const char *url, const char *error) {
  if (p.pictured || p.trailer || p.hls || p.p2p || p.alternate || p.converted || p.seeking ||
      (strncmp(url, "http://", 7) && strncmp(url, "https://", 8)) || sb_playback_p2p_url(url) ||
      strstr(error, "Network"))
    return 0;
  for (const char *e = error;;) {
    long code = strtol(e, NULL, 10);
    if (code != -1 && (code < 200 || code > 203))
      return 0; /* includes seek/resume, service and connection errors, even after a codec error */
    e = strstr(e, "; ");
    if (!e)
      return 1;
    e += 2;
  }
}

static inline int sb_playback_rescue_file(int http, int file) {
  return http == 206 && (file == MKV_FILE_MATROSKA || file == MKV_FILE_MP4);
}

/* These tracks may play natively. Decode only on refusal, a missing selected track, or remux. */
static inline int sb_audio_extra_decoder(const char *codec) {
  if (!strncasecmp(codec, "A_", 2))
    codec += 2;
  return !strcasecmp(codec, "FLAC") || !strcasecmp(codec, "ALAC") || !strcasecmp(codec, "OPUS") ||
         !strcasecmp(codec, "VORBIS");
}

/* Treat DTS as unavailable for this one attempt, without teaching a TV-wide lesson. */
static inline int sb_rescue_convert_audio(const char *codec, unsigned pass, int mode, int forceDts) {
  return sb_audio_extra_decoder(codec) || sound_codec_bad(sound_codec(codec), pass, mode, 1, mode != 2 && forceDts);
}
#endif
