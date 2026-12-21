/* The facts line under a title's name (IMDb, year, length, genres): in Arabic it runs from the right, the same parts at
   the same distances from where it starts. */
#include "ui/widgets.c"
#include <assert.h>
static int rtl, ndrawn;
static struct {
  char s[24];
  float x0, x1; /* its two ends */
} drawn[16];
int app_rtl(void) {
  return rtl;
}
unsigned i18n_gen(void) {
  return 1;
}
int text_line_height(int px) {
  return px + 6;
}
float text_width(const char *s, int px, int weight, float track) {
  return strlen(s) * 10;
}
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t color, float track, float maxw, int align) {
  float w = strlen(s) * 10, x0 = align == ALIGN_CENTER ? x - w / 2 : align == ALIGN_RIGHT ? x - w : x;
  snprintf(drawn[ndrawn].s, sizeof drawn[0].s, "%s", s);
  drawn[ndrawn].x0 = x0;
  drawn[ndrawn++].x1 = x0 + w;
  return w;
}
void gfx_circle(float x, float y, float r, uint32_t color) {
  strcpy(drawn[ndrawn].s, ".");
  drawn[ndrawn].x0 = x - r;
  drawn[ndrawn++].x1 = x + r;
}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t color) {
}
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom) {
}
int sb_runtime_min(const char *s) {
  return strstr(s, "48 min") ? 48 : 0;
}
void sb_fmt_runtime(int min, char *out, size_t cap) {
  snprintf(out, cap, "%dmin", min);
}
int main(void) {
  static const char *order[] = { "IMDb", "8.4", ".", "2019-", ".", "48min", ".", "Adventure, Sci-Fi" };
  enum { N = sizeof order / sizeof *order };
  float from[N], to[N];
  MetaParts p;
  meta_prep(&p, "2019- 48 min IMDb 8.4", "Adventure, Sci-Fi", NULL, 27);
  assert(p.w > 0 && ndrawn == 0); /* (only measured) */
  assert(meta_draw_p(&p, 84, 100, 0xffffffff, ALIGN_START) == p.w && ndrawn == N);
  for (int i = 0; i < N; i++) {
    assert(!strcmp(drawn[i].s, order[i]) && (!i || drawn[i].x0 >= drawn[i - 1].x1));
    from[i] = drawn[i].x0 - 84, to[i] = drawn[i].x1 - 84;
  }
  assert(fabsf(to[N - 1] - p.w) < 0.01f);
  rtl = 1;
  ndrawn = 0;
  assert(meta_draw_p(&p, 1836, 100, 0xffffffff, ALIGN_START) == p.w && ndrawn == N);
  /* (the dots sit a hair off the middle of their gap) */
  for (int i = 0; i < N; i++)
    assert(!strcmp(drawn[i].s, order[i]) && fabsf(1836 - drawn[i].x1 - from[i]) < 0.7f &&
           fabsf(1836 - drawn[i].x0 - to[i]) < 0.7f);
  puts("The facts line runs the way the language does");
  return 0;
}
