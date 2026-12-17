/* Generated display sets, a byte-addressable MKV, and a recording texture sink.
   No video, device, GL context, or network requests. */
#include "../../src/core/mkvsubs.c"
#include "ui/pgssubs.h"
#include "ui/gfx.h"
#include <assert.h>
#include <stdatomic.h>

static cu8 picture[] = {
  0x16, 0, 19, 7, 128, 4, 56, 0x10, 0, 1, 0x80, 0, 0, 1, 0, 7, 0, 0x40, 0, 100, 3, 132,
  0x17, 0, 10, 1, 0, 0, 100, 3, 132, 0, 4, 0, 2,
  0x14, 0, 17, 0, 0, 0, 16, 128, 128, 0, 1, 235, 128, 128, 255, 2, 63, 240, 102, 128,
  /* 4 x 2 object in two fragments. The split is inside a run. */
  0x15, 0, 14, 0, 7, 1, 0x80, 0, 0, 18, 0, 4, 0, 2, 1, 0, 0x82,
  0x15, 0, 15, 0, 7, 1, 0x40, 2, 0, 1, 0, 0, 0, 0xc0, 4, 1, 0, 0,
  0x80, 0, 0
};
static cu8 update[] = {
  0x16, 0, 35, 7, 128, 4, 56, 0x10, 0, 2, 0, 0x80, 0, 2,
  0, 7, 0, 0x80, 0, 50, 0, 60, 0, 1, 0, 0, 0, 2, 0, 1,
  0, 7, 1, 0, 0, 4, 0, 5,
  0x14, 0, 7, 0, 1, 2, 16, 128, 128, 90, 0x80, 0, 0
};
static cu8 clear[] = { 0x16, 0, 11, 7, 128, 4, 56, 0x10, 0, 3, 0, 0, 0, 0, 0x80, 0, 0 };
static void decoder_test(void) {
  PgsDecoder *d = pgs_new();
  PgsFrame *f;
  int split = 72;
  assert(pgs_decode(d, picture, split, 5, 2.5, &f) == 0 && !f);
  assert(pgs_decode(d, picture + split, sizeof picture - split, 6, 0, &f) == 1);
  assert(f->start == 5 && f->end == 7.5 && f->count == 1 && f->w == 1920 && f->h == 1080);
  assert(f->rect[0].x == 100 && f->rect[0].y == 900 && f->rect[0].forced);
  assert(f->pixels == 8 && !memcmp(f->data, (cu8[]){ 1, 2, 2, 0, 1, 1, 1, 1 }, 8));
  assert(f->rgba[0][3] == 0 && f->rgba[1][0] == 255 && f->rgba[1][3] == 255);
  assert(f->rgba[2][0] >= 254 && f->rgba[2][1] <= 2 && f->rgba[2][2] <= 2 && f->rgba[2][3] == 128);
  free(f);
  assert(pgs_decode(d, update, sizeof update, 7, -1, &f) == 1);
  assert(f->pixels == 10 && f->count == 2 && f->rect[0].w == 2 && f->rect[0].h == 1);
  assert(f->data[0] == 2 && f->data[1] == 2 && f->data[2] == 1 && f->rgba[2][3] == 90);
  free(f);
  assert(pgs_decode(d, clear, sizeof clear, 8, -1, &f) == 1 && !f->count);
  free(f);
  uint8_t epoch[sizeof update];
  memcpy(epoch, update, sizeof epoch);
  epoch[10] = 0x80;
  assert(pgs_decode(d, epoch, sizeof epoch, 8, -1, &f) == -1 && !f);
  assert(pgs_decode(d, update, sizeof update, 8, -1, &f) == -1 && !f);

  /* Each prefix, including valid segment boundaries, must withhold the image. */
  for (size_t i = 0; i < sizeof picture; ++i)
    assert(pgs_decode(d, picture, i, 0, 0, &f) <= 0 && !f);
  uint8_t bad[sizeof picture];
  const int corrupt[][2] = {
    { 3, 0xff }, { 13, 3 }, { 18, 0x80 }, { 38, 8 }, { 62, 0xff }, /* canvas, refs, crop, palette, RLE size */
    { 61, 0xc0 }, { 78, 0 }, { 71, 0x84 }, { 86, 5 }, { 88, 1 }, /* fragments, overlong runs, missing EOL */
  };
  for (size_t i = 0; i < sizeof corrupt / sizeof *corrupt; ++i) {
    memcpy(bad, picture, sizeof bad);
    bad[corrupt[i][0]] = corrupt[i][1];
    assert(pgs_decode(d, bad, sizeof bad, 0, 0, &f) == -1 && !f);
  }
  memcpy(bad, picture, sizeof bad);
  bad[65] = 7;
  bad[66] = 128;
  bad[67] = 4;
  bad[68] = 56; /* 1920x1080 object exceeds pixel limit */
  assert(pgs_decode(d, bad, sizeof bad, 0, 0, &f) == -1 && !f);
  for (size_t i = 0; i < sizeof bad; ++i)
    for (unsigned j = 1; j <= 128; j *= 2) {
      memcpy(bad, picture, sizeof bad);
      bad[i] ^= j;
      int status = pgs_decode(d, bad, sizeof bad, 0, 0, &f);
      assert((status == 1) == !!f);
      free(f);
    }
  assert(pgs_decode(d, picture, sizeof picture, 1, 1e12, &f) == 1 && f->end == 61);
  free(f);
  pgs_free(d);
}

/* Minimal EBML writer. All sizes use two bytes, offsets are relative to the Segment and Cluster data. */
static uint8_t movie[8192];
static int size;
static void put(unsigned v, int bytes) {
  assert(size + bytes <= (int)sizeof movie);
  while (bytes--)
    movie[size++] = v >> (bytes * 8);
}
static int begin(unsigned id) {
  put(id, id > 0xffffff ? 4 : id > 0xffff ? 3 : id > 255 ? 2 : 1);
  put(0, 2);
  return size;
}
static void patch(int at, int v) {
  movie[at] = v >> 8;
  movie[at + 1] = v;
}
static void finish(int start) {
  patch(start - 2, 0x4000 + size - start);
}
static int number(unsigned id, int value) {
  int at = begin(id);
  put(value, 2);
  finish(at);
  return at;
}
static void bytes(unsigned id, cu8 *p, int n) {
  int at = begin(id);
  assert(size + n <= (int)sizeof movie);
  memcpy(movie + size, p, n);
  size += n;
  finish(at);
}
static void track(int num, const char *codec, int encrypted) {
  int tr = begin(ID_TRACKENTRY);
  number(ID_TRACKNUM, num);
  number(ID_TRACKTYPE, 17);
  bytes(ID_CODECID, (cu8 *)codec, strlen(codec));
  number(ID_FLAGFORCED, 1);
  if (encrypted) {
    int enc = begin(ID_ENCODINGS), e = begin(ID_ENCODING);
    finish(begin(ID_ENCRYPTION));
    finish(e);
    finish(enc);
  }
  finish(tr);
}
static void file(int indexed) {
  size = 0;
  finish(begin(ID_EBML));
  int seg = begin(ID_SEGMENT), tracks = begin(ID_TRACKS);
  track(1, "S_VOBSUB", 0);
  track(2, "S_HDMV/PGS", 1);
  track(3, "S_HDMV/PGS", 0);
  finish(tracks);
  int time[] = { 1000, 2000, 3000, 4000 }, offsets[4], positions[4];
  if (indexed) {
    int cues = begin(ID_CUES);
    for (int j = 0; j < 4; ++j) {
      int cp = begin(ID_CUEPOINT);
      number(ID_CUETIME, time[j]);
      int tp = begin(ID_CUETRACKPOS);
      number(ID_CUETRACK, 3);
      offsets[j] = number(ID_CUECLUSTER, 0);
      positions[j] = number(ID_CUEREL, 0);
      finish(tp);
      finish(cp);
    }
    finish(cues);
  }
  int base = size - seg, cl = begin(ID_CLUSTER);
  number(ID_TIMESTAMP, 0);
  for (int j = 0; j < 4; ++j) {
    if (indexed) {
      patch(offsets[j], base);
      patch(positions[j], size - cl);
    }
    int group = j == 3 ? begin(ID_BLOCKGROUP) : 0;
    int block = begin(group ? ID_BLOCK : ID_SIMPLEBLOCK);
    put(0x83, 1);
    put(time[j], 2);
    put(0, 1);
    cu8 *data = j == 1 ? update : j == 2 ? clear : picture;
    int len = j == 1 ? sizeof update : j == 2 ? sizeof clear : sizeof picture;
    memcpy(movie + size, data, len);
    size += len;
    finish(block);
    if (group) {
      number(ID_BLOCKDUR, 500);
      finish(group);
    }
  }
  finish(cl);
  finish(seg);
}
static atomic_int closed, reads;
NetRange *net_range_new(void) {
  return calloc(1, 1);
}
void net_range_free(NetRange *r) {
  free(r);
  closed = 1;
}
void net_range_strict(NetRange *r, int on) {
  (void)r;
  (void)on;
}
void plat_thread_background(int level) {
  (void)level;
}
int net_range_get(NetRange *r, const char *url, long long start, long len, unsigned char **out, long *got,
                  long long *total, int *http, int timeout) {
  (void)r;
  (void)url;
  (void)timeout;
  assert(start >= 0 && start < size && len > 0);
  ++reads;
  *total = size;
  *http = 206;
  *got = len > size - start ? size - start : len;
  *out = malloc(*got);
  memcpy(*out, movie + start, *got);
  return NR_OK;
}

static int uploads, draws, releases;
static float drawnX, drawnY, drawnW, drawnH;
GLuint gfx_tex_create(cu8 *p, int w, int h, int ch, int linear) {
  assert(ch == 4 && linear);
  if (!uploads) {
    assert(w == 4 && h == 2);
    assert(p[0] == 255 && p[3] == 255 && p[7] == 128 && !p[15]);
  }
  return ++uploads;
}
void gfx_tex_free(GLuint tex) {
  assert(tex);
  ++releases;
}
void gfx_image(GLuint tex, float x, float y, float w, float h, float radius, uint32_t tint, float u0, float v0,
               float u1, float v1) {
  assert(tex && !radius && tint == 0x80ffffff && !u0 && !v0 && u1 == 1 && v1 == 1);
  drawnX = x;
  drawnY = y;
  drawnW = w;
  drawnH = h;
  ++draws;
}
static void tick(void) {
  struct timespec delay = { 0, 2000000 };
  nanosleep(&delay, NULL);
}
static int draw(MkvSession *s, double t) {
  return pgssubs_draw(s, 2, t, 10, 20, 960, 540, .5f);
}
static void ready(MkvSession *s) {
  for (int i = 0; i < 2000; ++i) {
    lock(s);
    int done = !s->pics.reset && s->pics.count == 3;
    unlock(s);
    if (done)
      return;
    tick();
  }
  assert(!"reader timed out");
}
static void reader_test(int indexed) {
  file(indexed);
  closed = reads = uploads = releases = draws = 0;
  MkvSession *s = mkv_open("offline", 0, 0);
  for (int i = 0; i < 1000 && mkv_state(s) == MKV_STARTING; ++i)
    tick();
  MkvTrack tracks[3];
  assert(mkv_state(s) == MKV_HARVESTING && mkv_tracks(s, tracks, 3) == 3);
  assert(!tracks[0].pgs && !tracks[1].pgs && !tracks[2].text && tracks[2].pgs && tracks[2].forced);
  assert(tracks[2].n == 2 && !strcmp(tracks[2].codec, "S_HDMV/PGS"));
  assert(reads == 1 + indexed); /* head and optional Cues, no picture reads while off */
  assert(!draw(s, 1));
  mkv_select(s, 2);
  ready(s);
  assert(mkv_track_status(s, 2, 1) == 1 && !mkv_lines_in(s, 2, 0, 100, NULL, 0, NULL, 0));
  assert(!draw(s, 1.5 - .6)); /* delayed */
  assert(draw(s, 1.5 - .5));
  assert(drawnX == 60 && drawnY == 470 && drawnW == 2 && drawnH == 1);
  assert(draw(s, 1.5) && draws == 2 && uploads == 1);
  assert(draw(s, 1.3) && uploads == 1); /* nudging the delay while paused */
  assert(draw(s, 1.75 + .25) && draws == 5 && uploads == 3 && releases == 1);
  assert(!draw(s, 3) && releases == 3); /* explicit clear */
  assert(draw(s, 4) && !draw(s, 4.5) && releases == 4); /* BlockDuration */
  assert(!draw(s, 100)); /* seek across a gap */
  assert(!draw(s, 1)); /* old queue cannot flash back */
  ready(s);
  assert(draw(s, 1));
  mkv_select(s, -1);
  assert(!draw(s, 1) && releases == uploads);
  pgssubs_clear();
  mkv_close(s);
  for (int i = 0; i < 1000 && !closed; ++i)
    tick();
  assert(closed);
}
/* Four full 1 Mi-pixel captions fit. Processing a replacement must resume only
   when the clock frees a slot. Exercise the zlib track path at the same time. */
static void budget_test(void) {
  enum { ROWS = 1024, DATA = 6 * ROWS };
  uint8_t source[55 + 14 + DATA + 3];
  memcpy(source, picture, 55);
  source[18] = 0;
  source[19] = source[20] = source[21] = 0;
  memcpy(source + 55, (cu8[]){ 0x15, 24, 11, 0, 7, 1, 0xc0, 0, 24, 4, 4, 0, 4, 0 }, 14);
  for (int i = 0; i < ROWS; ++i)
    memcpy(source + 69 + i * 6, (cu8[]){ 0, 0xc4, 0, 1, 0, 0 }, 6);
  memcpy(source + 69 + DATA, (cu8[]){ 0x80, 0, 0 }, 3);
  uint8_t compressed[sizeof source];
  uLongf len = sizeof compressed;
  assert(compress(compressed, &len, source, sizeof source) == Z_OK);
  Track tr = { .kind = KIND_PGS, .num = 4, .hasComp = 1 };
  MkvSession s = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .sel = 4,
                   .state = MKV_HARVESTING, .nts = 1, .ts = { { .tr = &tr } } };
  Block b = { .payload = compressed, .plen = (long)len };
  lock(&s);
  pictures_prepare(&s, &s.ts[0]);
  for (int i = 1; i <= 4; ++i)
    assert(add_picture(&s, &s.ts[0], &b, i, 1) == (i == 4));
  assert(s.pics.count == 4 && s.pics.pixels == 4 * PGS_PIXELS && pictures_full(&s.pics));
  add_picture(&s, &s.ts[0], &b, 5, 1);
  assert(s.pics.count == 4);
  s.pics.time = 2;
  pictures_prepare(&s, &s.ts[0]);
  assert(!pictures_full(&s.pics) && s.pics.pixels == 3 * PGS_PIXELS);
  assert(add_picture(&s, &s.ts[0], &b, 5, 1));
  unlock(&s);
  fallback(&s, "http");
  unsigned serial = 0;
  assert(mkv_state(&s) == MKV_CACHED && mkv_track_status(&s, 0, 2) == 1);
  PgsFrame *f = mkv_pgs_at(&s, 0, 2, &serial);
  assert(f && f->pixels == PGS_PIXELS && f->data[PGS_PIXELS - 1] == 1);
  free(f);
  assert(!mkv_pgs_at(&s, 0, 6, &serial) && !serial && mkv_track_status(&s, 0, 6) < 0);
  pictures_clear(&s.pics);
  pthread_mutex_destroy(&s.mu);
  pthread_cond_destroy(&s.cv);
}
int main(void) {
  decoder_test();
  budget_test();
  reader_test(1);
  reader_test(0);
  puts("PGS decoding, MKV tracks, timing, seeking and texture lifetime passed");
  return 0;
}
