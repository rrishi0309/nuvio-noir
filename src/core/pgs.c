#include "core/pgs.h"
#include <stdlib.h>
#include <string.h>

/* Never allocate a canvas. An epoch can retain up to 1 MiB of object data
   (including unfinished fragments), and a display set at most 1 Mi pixels. */
enum { OBJECTS = 16, PALETTES = 8, RLE_LIMIT = 1024 * 1024, MAX_SEGMENTS = 256 };
typedef struct {
  int id, version, w, h, size, used, complete;
  uint8_t *data;
} Object;
typedef struct {
  int id, x, y, forced, cx, cy, cw, ch;
} Ref;
struct PgsDecoder {
  Object obj[OBJECTS];
  int objects, bytes;
  uint8_t palette[PALETTES][256][4], present[PALETTES];
  int active, segments, w, h, pal, count;
  double start, end;
  Ref ref[PGS_RECTS];
};

PgsDecoder *pgs_new(void) {
  return calloc(1, sizeof(PgsDecoder));
}
static void reset(PgsDecoder *d) {
  for (int i = 0; i < d->objects; ++i)
    free(d->obj[i].data);
  memset(d, 0, sizeof *d);
}
void pgs_free(PgsDecoder *d) {
  if (d)
    reset(d);
  free(d);
}
static int be16(const uint8_t *p) {
  return (p[0] << 8) | p[1];
}
static uint8_t channel(int c) {
  return c <= 0 ? 0 : c >= 255 * 256 ? 255 : (c + 128) / 256;
}
static int palette(PgsDecoder *d, const uint8_t *p, int n) {
  if (n < 7 || n > 2 + 256 * 5 || (n - 2) % 5 || p[0] >= PALETTES)
    return 0;
  int id = p[0], hd = d->h >= 720;
  d->present[id] = 1;
  /* Studio-range Y, Cr, Cb, alpha. BT.709 for HD, BT.601 for SD. */
  for (int i = 2; i < n; i += 5) {
    int y = 298 * (p[i + 1] - 16), cr = p[i + 2] - 128, cb = p[i + 3] - 128;
    uint8_t *rgba = d->palette[id][p[i]];
    rgba[0] = channel(y + (hd ? 459 : 409) * cr);
    rgba[1] = channel(y - (hd ? 55 : 100) * cb - (hd ? 136 : 208) * cr);
    rgba[2] = channel(y + (hd ? 541 : 516) * cb);
    rgba[3] = p[i + 4];
  }
  return 1;
}
static Object *object(PgsDecoder *d, int id) {
  for (int i = 0; i < d->objects; ++i)
    if (d->obj[i].id == id)
      return &d->obj[i];
  return NULL;
}
static int fragment(PgsDecoder *d, const uint8_t *p, int n) {
  if (n < 4)
    return 0;
  int id = be16(p), version = p[2], last = !!(p[3] & 0x40);
  Object *o = object(d, id);
  if (p[3] & 0x80) {
    if (n < 11 || (!o && d->objects == OBJECTS))
      return 0;
    int size = (p[4] << 16) + be16(p + 5) - 4, w = be16(p + 7), h = be16(p + 9);
    if (!w || !h || w > d->w || h > d->h || w * h > PGS_PIXELS || size <= 0)
      return 0;
    if (!o)
      o = &d->obj[d->objects++];
    d->bytes -= o->size;
    if (size > RLE_LIMIT - d->bytes)
      return 0;
    free(o->data);
    *o = (Object){ .id = id, .version = version, .w = w, .h = h, .size = size, .data = malloc(size) };
    if (!o->data)
      return 0;
    d->bytes += size;
    p += 11;
    n -= 11;
  } else {
    if (!o || o->version != version || o->complete)
      return 0;
    p += 4;
    n -= 4;
  }
  if (n > o->size - o->used)
    return 0;
  memcpy(o->data + o->used, p, n);
  o->used += n;
  o->complete = last;
  return last == (o->used == o->size);
}
static int composition(PgsDecoder *d, const uint8_t *p, int n, double start, double duration) {
  if (n < 11 || p[9] >= PALETTES || p[10] > PGS_RECTS)
    return 0;
  int w = be16(p), h = be16(p + 2);
  if (!w || !h || w > 4096 || h > 2160)
    return 0;
  /* Only a normal, continuous composition can refer to an earlier palette or object. */
  if (d->active || (p[7] & 0xc0) || w != d->w || h != d->h)
    reset(d);
  d->active = 1;
  d->segments = 0;
  d->w = w;
  d->h = h;
  d->pal = p[9];
  d->count = p[10];
  d->start = start;
  /* An explicit clear or replacement also ends the preceding event. A missing
     clear (e.g. a sparse index) must never leave a caption up indefinitely. */
  d->end = start + (duration > 0 ? (duration > 60 ? 60 : duration) : 8);
  int at = 11;
  for (int i = 0; i < d->count; ++i) {
    if (at + 8 > n)
      return 0;
    const uint8_t *b = p + at;
    Ref *r = &d->ref[i];
    *r = (Ref){ .id = be16(b), .x = be16(b + 4), .y = be16(b + 6), .forced = !!(b[3] & 0x40) };
    at += 8;
    if (b[3] & 0x80) {
      if (at + 8 > n)
        return 0;
      r->cx = be16(b + 8);
      r->cy = be16(b + 10);
      r->cw = be16(b + 12);
      r->ch = be16(b + 14);
      if (!r->cw || !r->ch)
        return 0;
      at += 8;
    }
  }
  return at == n;
}
/* Decode exactly h rows. A run may not cross a row, even outside the crop. */
static int raster(const Object *o, const Ref *r, const PgsRect *rect, uint8_t *dst) {
  const uint8_t *p = o->data, *end = p + o->size;
  int x = 0, y = 0;
  while (p < end && y < o->h) {
    int color = *p++, run = 1;
    if (!color) {
      if (p == end)
        return 0;
      int flags = *p++;
      if (!flags) {
        if (x != o->w)
          return 0;
        x = 0;
        ++y;
        continue;
      }
      run = flags & 63;
      if (flags & 64) {
        if (p == end)
          return 0;
        run = (run << 8) | *p++;
      }
      if (flags & 128) {
        if (p == end)
          return 0;
        color = *p++;
      }
    }
    if (!run || run > o->w - x)
      return 0;
    if (y >= r->cy && y < r->cy + rect->h) {
      int left = x < r->cx ? r->cx : x;
      int right = x + run > r->cx + rect->w ? r->cx + rect->w : x + run;
      if (right > left)
        memset(dst + (y - r->cy) * rect->w + (left - r->cx), color, right - left);
    }
    x += run;
  }
  return y == o->h && p == end;
}
static PgsFrame *display(PgsDecoder *d) {
  if (d->count && !d->present[d->pal])
    return NULL;
  for (int i = 0; i < d->objects; ++i)
    if (!d->obj[i].complete)
      return NULL;
  PgsRect rect[PGS_RECTS] = { 0 };
  int pixels = 0;
  for (int i = 0; i < d->count; ++i) {
    Ref *r = &d->ref[i];
    Object *o = object(d, r->id);
    if (!o)
      return NULL;
    int w = r->cw ? r->cw : o->w, h = r->ch ? r->ch : o->h;
    if (r->cx + w > o->w || r->cy + h > o->h || r->x + w > d->w || r->y + h > d->h || w * h > PGS_PIXELS - pixels)
      return NULL;
    rect[i] = (PgsRect){ r->x, r->y, w, h, r->forced };
    pixels += w * h;
  }
  PgsFrame *f = malloc(sizeof *f + pixels);
  if (!f)
    return NULL;
  *f = (PgsFrame){ .start = d->start, .end = d->end, .w = d->w, .h = d->h, .count = d->count, .pixels = pixels };
  memcpy(f->rect, rect, sizeof rect);
  memcpy(f->rgba, d->palette[d->pal], sizeof f->rgba);
  uint8_t *dst = f->data;
  for (int i = 0; i < d->count; ++i) {
    Ref *r = &d->ref[i];
    if (!raster(object(d, r->id), r, &rect[i], dst)) {
      free(f);
      return NULL;
    }
    dst += rect[i].w * rect[i].h;
  }
  return f;
}
int pgs_decode(PgsDecoder *d, const uint8_t *p, long n, double start, double duration, PgsFrame **out) {
  *out = NULL;
  if (!d)
    return -1;
  if (!p || n <= 0 || n > RLE_LIMIT)
    goto bad;
  int compositions = 0;
  while (n >= 3) {
    int id = p[0], len = be16(p + 1);
    p += 3;
    n -= 3;
    if (len > n)
      goto bad;
    if (id == 0x16) {
      if (++compositions > 1 || !composition(d, p, len, start, duration))
        goto bad;
    } else if (!d->active || ++d->segments > MAX_SEGMENTS)
      goto bad;
    else if (id == 0x14) {
      if (!palette(d, p, len))
        goto bad;
    } else if (id == 0x15) {
      if (!fragment(d, p, len))
        goto bad;
    } else if (id == 0x17) {
      if (!len || p[0] > 2 || len != 1 + p[0] * 9)
        goto bad; /* window coordinates are already absolute in the composition */
    } else if (id == 0x80) {
      if (len || n || !(*out = display(d)))
        goto bad;
      d->active = 0;
      return 1;
    } else
      goto bad;
    p += len;
    n -= len;
  }
  if (!n)
    return 0;
bad:
  reset(d);
  return -1;
}
