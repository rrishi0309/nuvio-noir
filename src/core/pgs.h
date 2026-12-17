/* Blu-ray Presentation Graphics carried by Matroska (no .sup packet headers).
   Decode on the reader thread. Only indexed pixels leave the decoder. */
#ifndef SB_PGS_H
#define SB_PGS_H
#include <stdint.h>

enum { PGS_RECTS = 2, PGS_PIXELS = 1024 * 1024 };
typedef struct {
  int x, y, w, h, forced;
} PgsRect;
typedef struct {
  double start, end;
  unsigned serial;
  int w, h, count, pixels;
  PgsRect rect[PGS_RECTS];
  uint8_t rgba[256][4];
  uint8_t data[]; /* tightly packed, in rectangle order */
} PgsFrame;
typedef struct PgsDecoder PgsDecoder;

PgsDecoder *pgs_new(void);
void pgs_free(PgsDecoder *d);
/* One or more whole segments. 1 = display set finished (caller frees *out,
   count 0 clears the screen), 0 = more segments needed, -1 = invalid. */
int pgs_decode(PgsDecoder *d, const uint8_t *data, long len, double start, double duration, PgsFrame **out);
#endif
