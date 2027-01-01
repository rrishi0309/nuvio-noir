/* The open card on the cinematic Home keeps its title while its preview plays: the see-through window for the video
   clears whatever was drawn before it, so the logo (or the name) has to come after it. */
#include "../../src/screens/board.c"
#include <assert.h>

Scr SCR = SCR_HOME;
static char order[64]; /* H the video's window, L the logo, N the name, I the watched mark and place, R the card's edge */
static float video, small, scale; /* small: how far the title has stepped back; scale: what it was drawn at */
static int haveLogo, rects;
static float chip, logoW, nameW; /* the place's chip; the room the title was given beside it */
static void mark(char c) {
  size_t n = strlen(order);
  assert(n + 1 < sizeof order);
  order[n] = c;
}
void btr_card_rect(float x, float y, float w, float h) { rects++; }
float btr_card_alpha(void) { return video; }
float btr_title_small(void) { return small; }
void gfx_scale_push(float sx, float sy, float ox, float oy) {
  scale = sx;
  assert(sx == sy && oy == 186 + 396 - 28); /* it shrinks into its own corner */
  assert(ox == 48 + 28 || ox == 48 + 800 - 28);
}
void gfx_scale_pop(void) {}
void gfx_hole(float x, float y, float w, float h, float r, float a) { mark('H'); }
void gfx_ring(float x, float y, float w, float h, float r, float t, uint32_t c) { mark('R'); }
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) {}
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t t, uint32_t b) { mark('s'); }
void gfx_circle(float x, float y, float r, uint32_t c) {}
GLuint img_get(const char *url, int w, int h, float *aspect) {
  *aspect = 3;
  return haveLogo;
}
int img_failed(const char *url) { return 0; }
void card_open_info(const Item *it, float x, float y, float w, float h, float marks, float place) { mark('I'); }
float card_open_chip_w(const Item *it) { return chip; }
int recs_badges(const Item *it) { return 0; }
const TmdbLoc *tmdb_loc(const char *type, const char *id, int light) { return NULL; }
const char *sb_logo_of(const Item *it, char *buf, size_t cap) {
  snprintf(buf, cap, "%s", haveLogo ? "logo.png" : "");
  return buf;
}
int sx_image(const char *k, GLuint t, float x, float y, float w, float h, float r, uint32_t c, float u0, float v0,
             float u1, float v1) {
  mark('L');
  logoW = w;
  return 1;
}
int sx_text_wrapped(const char *k, const char *s, float x, float y, float w, int n, int px, int wt, uint32_t c, float tr,
                    int al, float lh) {
  mark('N');
  nameW = w;
  return 1;
}
const char *T(const char *en) { return en; }
int text_line_height(int px) { return px; }
float text_width(const char *s, int px, int w, float t) { return 0; }
float text_draw(const char *s, float x, float y, int px, int w, uint32_t c, float t, float m, int a) { return 0; }

static int failed;
static void expect(const char *what, int cine, int logo, float va, float ek, const char *want, int wantRects) {
  static Board b;
  Item it = { .name = "A title" };
  memset(order, 0, sizeof order);
  b.cine = cine;
  haveLogo = logo;
  video = va;
  rects = 0;
  card_open_over(&b, &it, 48, 186, 800, 396, ek, 0, 0);
  int ok = !strcmp(order, want) && rects == wantRects;
  failed += !ok;
  printf("%s %s: drew %s, want %s\n", ok ? "ok  " : "FAIL", what, order, want);
}
static void expect_scale(const char *what, int logo, float va, float sm, float ek, int rtl, float want) {
  static Board b;
  Item it = { .name = "A title" };
  memset(order, 0, sizeof order);
  b.cine = 1;
  haveLogo = logo;
  video = va;
  small = sm;
  scale = 1;
  card_open_over(&b, &it, 48, 186, 800, 396, ek, 0, rtl);
  int ok = fabsf(scale - want) < 0.001f;
  failed += !ok;
  printf("%s %s: title at %.3f, want %.3f\n", ok ? "ok  " : "FAIL", what, scale, want);
  small = 0;
}
int main(void) {
  /* s: the soft shade under the title */
  expect("video playing, logo", 1, 1, 1, 1, "HsLIR", 1);
  expect("video playing, no logo", 1, 0, 1, 1, "HsNIR", 1);
  expect("video fading in", 1, 1, 0.5f, 1, "HsLIR", 1);
  expect("open, no video", 1, 1, 0, 1, "sLI", 1);
  expect("still opening", 1, 1, 0, 0.5f, "sLI", 0);
  expect("classic Home, video", 0, 1, 1, 1, "HIR", 1);
  expect("classic Home, open", 0, 1, 0, 1, "I", 1);
  expect("not open", 1, 1, 0, 0, "", 0);
  expect_scale("preview just started", 1, 1, 0, 1, 0, 1);
  expect_scale("halfway smaller", 1, 1, 0.5f, 1, 0, 0.775f);
  expect_scale("small, logo", 1, 1, 1, 1, 0, 0.55f);
  expect_scale("small, name", 0, 1, 1, 1, 0, 0.55f);
  expect_scale("small, right to left", 1, 1, 1, 1, 1, 0.55f);
  expect_scale("card closing", 1, 1, 1, 0.6f, 0, 1);
  /* a narrow Continue Watching card: title and chip side by side */
  static Board b;
  Item it = { .name = "A title" };
  b.cine = 1;
  video = 0;
  chip = 190;
  for (haveLogo = 0; haveLogo < 2; haveLogo++) {
    memset(order, 0, sizeof order);
    cine_card_art(&it, 48, 186, 500, 396, 1, 0, 0);
    float w = haveLogo ? logoW : nameW;
    int ok = w > 100 && 28 + w <= 500 - 14 - 190;
    failed += !ok;
    printf("%s %s beside the chip: %.0f wide\n", ok ? "ok  " : "FAIL", haveLogo ? "logo" : "name", w);
  }
  return failed != 0;
}
