/* Host tests can exercise the worker even when there is no local FFmpeg build. */
#include "core/seekpreview.h"
#include <string.h>
int sp_decode_v1(SpRead read, void *ctx, double seconds, unsigned char *rgb) {
  unsigned char pixel;
  int64_t size = -1;
  if (read(ctx, seconds < 3 ? 0 : 1, &pixel, 1, &size) != 1)
    return 0;
  memset(rgb, 0, SP_BYTES);
  rgb[pixel == 'B' ? 2 : 0] = 255;
  return 1;
}
