/* Muted browsing on LG. Some outputs play sound even after acknowledging volume zero.
   Hide non-video tracks from the demuxer without moving any samples. Only ordinary
   progressive MP4s with a complete, bounded movie index are eligible. */
#ifndef SB_PREVIEWMP4_H
#define SB_PREVIEWMP4_H
#include <stdint.h>
#include <string.h>

typedef struct {
  long long size, hide[16];
  int count;
} PreviewMp4;

static uint32_t preview_u32(const unsigned char *p) {
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* Exactly one child of the requested type. All nested boxes must fit their parent. */
static const unsigned char *preview_child(const unsigned char *p, size_t n, const char *type, size_t *len) {
  const unsigned char *found = NULL;
  while (n) {
    if (n < 8)
      return NULL;
    size_t size = preview_u32(p);
    if (size < 8 || size > n)
      return NULL;
    if (!memcmp(p + 4, type, 4)) {
      if (found)
        return NULL;
      found = p + 8;
      *len = size - 8;
    }
    p += size;
    n -= size;
  }
  return found;
}

static int preview_tracks(PreviewMp4 *m, const unsigned char *p, size_t n, long long offset) {
  int video = 0;
  while (n) {
    if (n < 8)
      return 0;
    size_t size = preview_u32(p);
    if (size < 8 || size > n || !memcmp(p + 4, "mvex", 4))
      return 0;
    if (!memcmp(p + 4, "trak", 4)) {
      size_t len = 0;
      const unsigned char *media = preview_child(p + 8, size - 8, "mdia", &len);
      const unsigned char *handler = media ? preview_child(media, len, "hdlr", &len) : NULL;
      if (!handler || len < 12)
        return 0;
      if (!memcmp(handler + 8, "vide", 4))
        video++;
      else {
        if (m->count >= (int)(sizeof m->hide / sizeof m->hide[0]))
          return 0;
        m->hide[m->count++] = offset + 4;
      }
    }
    p += size;
    offset += size;
    n -= size;
  }
  return video > 0;
}

/* A TV can ask for any byte range, including part of a four-byte box type. */
static void preview_patch(const PreviewMp4 *m, unsigned char *p, long long at, long n) {
  for (int i = 0; i < m->count; i++) {
    long long pos = m->hide[i] - at;
    for (int j = 0; j < 4; j++)
      if (pos + j >= 0 && pos + j < n)
        p[pos + j] = (unsigned char)"free"[j];
  }
}
#endif
