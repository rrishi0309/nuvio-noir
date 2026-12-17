#include "ui/pgssubs.h"
#if SB_WEBOS
#include "ui/gfx.h"
#include <stdlib.h>
#include <string.h>

static struct {
  unsigned serial;
  int w, h, count;
  PgsRect rect[PGS_RECTS];
  GLuint tex[PGS_RECTS];
} image;

void pgssubs_clear(void) {
  for (int i = 0; i < image.count; ++i)
    gfx_tex_free(image.tex[i]);
  memset(&image, 0, sizeof image);
}
static void upload(const PgsFrame *f) {
  pgssubs_clear();
  image.w = f->w;
  image.h = f->h;
  image.serial = f->serial;
  const uint8_t *src = f->data;
  /* Expand one rectangle at a time, only on a change. gfx_image uses straight alpha. */
  for (int i = 0; i < f->count; ++i) {
    PgsRect r = f->rect[i];
    int pixels = r.w * r.h;
    uint8_t *rgba = malloc(pixels * 4);
    if (!rgba)
      goto fail;
    for (int j = 0; j < pixels; ++j)
      memcpy(rgba + 4 * j, f->rgba[*src++], 4);
    image.tex[i] = gfx_tex_create(rgba, r.w, r.h, 4, 1);
    free(rgba);
    if (!image.tex[i])
      goto fail;
    image.rect[i] = r;
    ++image.count;
  }
  return;
fail:
  pgssubs_clear();
  image.serial = f->serial; /* don't retry an allocation failure every frame */
}
int pgssubs_draw(MkvSession *mkv, int track, double time, float x, float y, float w, float h, float opacity) {
  PgsFrame *f = mkv_pgs_at(mkv, track, time, &image.serial);
  if (!image.serial) {
    pgssubs_clear();
    return 0;
  }
  if (f) {
    upload(f);
    free(f);
  }
  if (!image.count)
    return 0;
  float sx = w / image.w, sy = h / image.h;
  for (int i = 0; i < image.count; ++i) {
    PgsRect r = image.rect[i];
    gfx_image(image.tex[i], x + sx * r.x, y + sy * r.y, sx * r.w, sy * r.h, 0,
              WHITE_A((int)(opacity * 255 + .5f)), 0, 0, 1, 1);
  }
  return 1;
}
#endif
