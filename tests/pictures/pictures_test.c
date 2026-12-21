/* The picture loader (ui/img.c) with a network, a disk and a graphics driver of its own: what it asks for, when it asks
   again, and what it gives back. */
#include "core/net.h"
#include "core/store.h"
#include "platform/plat.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/jpegscale.h"
#include "ui/palette.h"
#include "src/webp/decode.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

/* a clock the test moves */
static _Atomic long clockMs = 1000000;
#undef clock_gettime
int pictures_test_clock(clockid_t c, struct timespec *t) {
  (void)c;
  t->tv_sec = clockMs / 1000;
  t->tv_nsec = (clockMs % 1000) * 1000000;
  return 0;
}
Uint64 SDL_GetPerformanceFrequency(void) {
  return 1000;
}
Uint64 SDL_GetPerformanceCounter(void) {
  return (Uint64)clockMs;
}

/* the network: down (no answer), refusing (an answer that is no picture) or up (a small BMP) */
enum { DOWN, NOT_A_PICTURE, UP };
static _Atomic int net, asked;
unsigned char *net_fetch_sync(const char *url, size_t *len, int *status, int timeoutMs) {
  (void)url;
  (void)timeoutMs;
  asked++;
  *status = net == DOWN ? 0 : 200;
  if (net == DOWN)
    return NULL;
  enum { W = 16, H = 16, N = 54 + W * H * 3 };
  unsigned char *b = calloc(1, N);
  *len = N;
  if (net == NOT_A_PICTURE)
    return b;
  memcpy(b, (unsigned char[]){ 'B', 'M', N & 255, N >> 8 }, 4);
  b[10] = 54;
  b[14] = 40;
  b[18] = W;
  b[22] = H;
  b[26] = 1;
  b[28] = 24;
  memset(b + 54, 0x80, N - 54);
  return b;
}
void net_keep_this_thread(void) {}

/* nothing on the disk */
unsigned char *cache_read(const char *key, long maxAgeSec, size_t *len) {
  (void)key;
  (void)maxAgeSec;
  (void)len;
  return NULL;
}
int cache_file(const char *key, long maxAgeSec, char *path, size_t cap) {
  (void)key;
  (void)maxAgeSec;
  (void)path;
  (void)cap;
  return 0;
}
int cache_known(const char *key, long maxAgeSec) {
  (void)key;
  (void)maxAgeSec;
  return 0;
}
void cache_write(const char *key, const unsigned char *data, size_t len) {
  (void)key;
  (void)data;
  (void)len;
}

static int textures; /* made and not given back */
static GLuint lastTex;
GLuint gfx_tex_create(const unsigned char *px, int w, int h, int ch, int linear) {
  (void)px;
  (void)w;
  (void)h;
  (void)ch;
  (void)linear;
  textures++;
  return ++lastTex;
}
void gfx_tex_update(GLuint t, const unsigned char *px, int x, int y, int w, int h, int ch) {
  (void)t;
  (void)px;
  (void)x;
  (void)y;
  (void)w;
  (void)h;
  (void)ch;
}
void gfx_tex_free(GLuint t) {
  (void)t;
  textures--;
}
void gfx_tex_recycle(GLuint t, int w, int h, int ch, int linear) {
  (void)w;
  (void)h;
  (void)ch;
  (void)linear;
  gfx_tex_free(t);
}
void gfx_tex_fade_in(GLuint t) {
  (void)t;
}
void gfx_tex_set_corner(GLuint t, float r) {
  (void)t;
  (void)r;
}
int gfx_etc_caps(void) {
  return 0;
}
GLuint gfx_ctex_create(int fmt, const unsigned char *d, int w, int h) {
  (void)fmt;
  return gfx_tex_create(d, w, h, 4, 1);
}
void gfx_ctex_update(GLuint t, int fmt, const unsigned char *d, int y, int w, int rows) {
  (void)t;
  (void)fmt;
  (void)d;
  (void)y;
  (void)w;
  (void)rows;
}
void gfx_mem(long *b, int *n, long *p) {
  if (b)
    *b = 0;
  if (n)
    *n = 0;
  if (p)
    *p = 0;
}
void gfx_pool_trim(long bytes) {
  (void)bytes;
}
void gfx_pool_clear(void) {}
void etc1_encode(const unsigned char *px, int w, int h, unsigned char *out) {
  (void)px;
  (void)w;
  (void)h;
  (void)out;
}
void etc2_eac_encode(const unsigned char *px, int w, int h, unsigned char *out) {
  etc1_encode(px, w, h, out);
}
size_t etc_size(int w, int h, int alpha) {
  (void)alpha;
  return (size_t)w * h;
}
void palette_of(const unsigned char *px, int w, int h, int alpha, int stride, Palette *out) {
  (void)px;
  (void)w;
  (void)h;
  (void)alpha;
  (void)stride;
  memset(out, 0, sizeof *out);
}
unsigned char *jpeg_scaled_rgba(const unsigned char *d, size_t n, float sc, int *w, int *h) {
  (void)d;
  (void)n;
  (void)sc;
  (void)w;
  (void)h;
  return NULL;
}
void fill_dev_decode_delay(void) {}
int plat_mem_total_mb(void) {
  return 0;
}
void plat_thread_background(int nice) {
  (void)nice;
}
/* (no WebP is served here) */
int WebPGetInfo(const uint8_t *d, size_t n, int *w, int *h) {
  (void)d;
  (void)n;
  (void)w;
  (void)h;
  return 0;
}
uint8_t *WebPDecodeRGBA(const uint8_t *d, size_t n, int *w, int *h) {
  (void)d;
  (void)n;
  (void)w;
  (void)h;
  return NULL;
}
VP8StatusCode WebPDecode(const uint8_t *d, size_t n, WebPDecoderConfig *c) {
  (void)d;
  (void)n;
  (void)c;
  return VP8_STATUS_BITSTREAM_ERROR;
}
int WebPInitDecoderConfigInternal(WebPDecoderConfig *c, int v) {
  (void)c;
  (void)v;
  return 0;
}
void WebPFreeDecBuffer(WebPDecBuffer *b) {
  (void)b;
}

/* `sec` seconds of a screen that shows this poster, ten frames a second; what is drawn at the end */
static GLuint watch(const char *url, int sec) {
  GLuint t = 0;
  for (int i = 0; i < sec * 10; i++) {
    clockMs += 100;
    img_frame();
    t = img_get_shaped(url, 40, 60, 8, 1);
    for (int k = 0; k < 200; k++) { /* (the loader's own threads: given the time to finish, the clock standing still) */
      int queued, waiting;
      img_queue_stats(&queued, &waiting);
      if (!queued)
        break;
      usleep(100);
    }
    img_pump();
  }
  return t;
}
/* the TV wakes before its network does: a poster on the screen comes in once the network is there, however long it took */
static void network_back(void) {
  net = DOWN;
  asked = 0;
  assert(!watch("https://pictures.invalid/late", 600));
  assert(asked >= 6 && asked <= 40); /* ten minutes with no network: a few tries, never a flood */
  net = UP;
  assert(watch("https://pictures.invalid/late", 40));
  int was = asked;
  assert(watch("https://pictures.invalid/late", 60) && asked == was);
}
/* a file that is not a picture will not become one */
static void broken_file(void) {
  net = NOT_A_PICTURE;
  asked = 0;
  assert(!watch("https://pictures.invalid/broken", 1200));
  assert(asked == 6);
}
int main(void) {
  assert(img_init("/nonexistent"));
  network_back();
  broken_file();
  puts("Pictures return with the network, and a broken one is not asked for again: passed");
  return 0;
}
