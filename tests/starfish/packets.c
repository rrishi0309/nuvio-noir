#include "platform/webos/starfish/demux.h"
#include <assert.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cancelled;
static int cancel(void *unused) {
  (void)unused;
  return cancelled;
}
static int read_at(void *opaque, int64_t pos, uint8_t *dst, int len, int64_t *size) {
  FILE *fp = opaque;
  assert(pos >= 0 && len > 0);
  fseek(fp, 0, SEEK_END);
  *size = ftell(fp);
  assert(pos <= *size);
  fseek(fp, pos, SEEK_SET);
  return (int)fread(dst, 1, len, fp);
}
int main(int argc, char **argv) {
  assert(argc == 5 || argc == 6);
  void *lib = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
  assert(lib);
  SfGetDemux get = (SfGetDemux)dlsym(lib, "sf_demux_v1");
  const SfDemux *api = get();
  FILE *fp = fopen(argv[2], "rb");
  assert(fp);
  SfFormat f;
  SfInput *s = api->open(read_at, cancel, fp, &f);
  int audio = atoi(argv[3]), hevc = atoi(argv[4]);
  if (audio < 0) {
    assert(!s);
  } else {
    assert(s && f.hevc == hevc && f.audio == audio && f.channels == (argc == 6 ? atoi(argv[5]) : 2) &&
           f.sampleRate == 48000);
    assert(f.duration > 4.9 && f.duration < 5.2 && f.fpsNum == 25 * f.fpsDen);
    SfPacket packet;
    int nv = 0, na = 0, rc;
    while ((rc = api->next(s, &packet)) == 1) {
      const unsigned char *p = packet.data;
      if (packet.video) {
        assert(packet.bytes > 4 && !p[0] && !p[1] && (p[2] == 1 || (!p[2] && p[3] == 1)));
        nv++;
      } else {
        if (audio == SF_AAC) {
          assert(p[0] == 255 && p[1] == 241);
          assert((((p[3] & 3) << 11) | (p[4] << 3) | (p[5] >> 5)) == packet.bytes);
        } else
          assert(p[0] == 0x0b && p[1] == 0x77);
        na++;
      }
    }
    assert(!rc && nv == 125 && na > 140);
    assert(api->seek(s, 3.6) && api->next(s, &packet) == 1);
    assert(packet.video && packet.ns >= 2800000000 && packet.ns <= 3600000000);
    int64_t first = packet.ns;
    for (int i = 0; i < 20; i++) {
      assert(api->next(s, &packet) == 1);
      if (packet.video)
        assert(packet.ns >= first); /* no RASL from the previous GOP */
    }
    assert(!api->seek(s, 300));
    cancelled = 1;
    assert(api->next(s, &packet) < 0);
    api->close(s);
  }
  fclose(fp);
  dlclose(lib);
  printf("checked %s\n", argv[2]);
}
