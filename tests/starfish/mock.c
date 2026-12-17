/* Minimal offline packet reader for CI. The optional host-library run replaces
   this shared object with FFmpeg and real Matroska fixtures. */
#include "platform/webos/starfish/demux.h"
#include <assert.h>
#include <stdlib.h>
struct SfInput {
  int i;
};
static SfInput *open_input(SfRead read, SfCancel cancel, void *ctx, SfFormat *info) {
  uint8_t buf[10];
  int64_t size = -1;
  if (cancel(ctx) || read(ctx, 0, buf, sizeof buf, &size) != 10 || buf[0] != 'S')
    return NULL;
  *info = (SfFormat){ 0, 320, 180, 25, 1, SF_AAC, 2, 48000, "eng", 5.0 };
  return calloc(1, sizeof(SfInput));
}
static int seek_input(SfInput *s, double sec) {
  s->i = 50 * (int)sec;
  return sec >= 0 && sec < 5;
}
static int next(SfInput *s, SfPacket *out) {
  static const uint8_t video[] = { 0, 0, 0, 1, 5 }, audio[] = { 255, 241 };
  if (s->i >= 250)
    return 0;
  int v = !(s->i % 2);
  *out = (SfPacket){ v ? video : audio, v ? 5 : 2, v, (s->i / 2) * INT64_C(40000000) };
  s->i++;
  return 1;
}
static void close_input(SfInput *s) {
  free(s);
}
const SfDemux *sf_demux_v1(void) {
  static const SfDemux api = { open_input, seek_input, next, close_input };
  return &api;
}
