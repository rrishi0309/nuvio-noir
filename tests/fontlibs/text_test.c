/* src/ui/text.c as it is, over a recording atlas: letters that reach outside the line box are drawn whole, joined
   letters stay joined, and long file names are cut at a dot or dash. */
#include "ui/text.c"
#include <assert.h>

static unsigned char *shot;
static int shotW, shotH;
static float quadY, quadH;
void atlas_frame(void) {}
int atlas_put(const unsigned char *a, int w, int h, int page, int keep, AtlasSlot *out) {
  (void)page, (void)keep;
  free(shot);
  shot = malloc((size_t)w * h);
  memcpy(shot, a, (size_t)w * h);
  shotW = w, shotH = h;
  *out = (AtlasSlot){ .page = 0, .w = w, .h = h };
  return 1;
}
int atlas_valid(const AtlasSlot *s) { return s->page >= 0; }
void atlas_touch(const AtlasSlot *s) { (void)s; }
void atlas_release(const AtlasSlot *s) { (void)s; }
GLuint atlas_tex(int page) { return (GLuint)page + 1; }
void atlas_uv(const AtlasSlot *s, float *u0, float *v0, float *u1, float *v1) {
  (void)s;
  *u0 = *v0 = 0;
  *u1 = *v1 = 1;
}
GLuint gfx_tex_create(const unsigned char *p, int w, int h, int c, int l) {
  (void)p, (void)w, (void)h, (void)c, (void)l;
  return 1;
}
void gfx_tex_free(GLuint t) { (void)t; }
float gfx_scale(void) { return 1; }
int gfx_mirrored(void) { return 0; }
void gfx_alpha_tex_uv(GLuint t, float x, float y, float w, float h, uint32_t c, float u0, float v0, float u1, float v1) {
  (void)t, (void)x, (void)w, (void)c, (void)u0, (void)v0, (void)u1, (void)v1;
  quadY = y, quadH = h;
}

const char *i18n_lang(void) { return "en"; }
void plat_thread_background(int nice) { (void)nice; }
stbi_uc *stbi_load_from_memory(const stbi_uc *b, int n, int *x, int *y, int *c, int want) {
  (void)b, (void)n, (void)x, (void)y, (void)c, (void)want;
  return NULL; /* (colour emoji pictures) */
}
/* (SDL gives only the time; its library is not linked) */
Uint32 SDL_GetTicks(void) { return 0; }
Uint64 SDL_GetPerformanceCounter(void) { return 0; }
Uint64 SDL_GetPerformanceFrequency(void) { return 1; }
void stbi_image_free(void *p) { free(p); }

/* how far the font itself draws a letter above and below the baseline */
static void extent(const char *file, unsigned cp, int px, int *up, int *down) {
  FT_Library lib;
  FT_Face face;
  assert(!FT_Init_FreeType(&lib) && !FT_New_Face(lib, file, 0, &face) && !FT_Set_Pixel_Sizes(face, 0, px));
  assert(!FT_Load_Char(face, cp, FT_LOAD_NO_HINTING));
  FT_BBox b;
  FT_Outline_Get_CBox(&face->glyph->outline, &b);
  *up = (int)(b.yMax >> 6), *down = (int)(-b.yMin >> 6);
  FT_Done_Face(face);
  FT_Done_FreeType(lib);
}
static int lowest_ink(void) {
  int y = shotH;
  while (y > 0 && !row_inked(shot + (size_t)(y - 1) * shotW, shotW))
    y--;
  return y;
}

static void test_tails(const char *font) {
  /* jeem, ain: their bowls go lower than the box a Latin line needs */
  static const struct { unsigned cp; const char *s; } letters[] = { { 0x062C, "\xD8\xAC" }, { 0x0639, "\xD8\xB9" } };
  for (int px = 22; px <= 60; px += 19)
    for (unsigned i = 0; i < sizeof letters / sizeof *letters; i++) {
      int up, down;
      extent(font, letters[i].cp, px, &up, &down);
      text_draw(letters[i].s, 300, 100, px, 400, 0xffffffff, 0, 0, ALIGN_LEFT);
      const SbLine *l = text_line(letters[i].s, px, 400, 0, 0);
      assert(l && l->h == text_line_height(px));
      assert(shotH == l->h + (int)l->above + (int)l->below);
      assert(l->baseline + down > l->h - 1 ? l->below > 0 : 1);
      assert(lowest_ink() >= (int)l->above + l->baseline + down - 1);
      /* the box stays where the layout put it */
      assert(fabsf(quadY + l->above - 100) < .01f && fabsf(quadH - shotH) < .01f);
    }
  /* a plain line takes no more texture than its box */
  const SbLine *l = text_line("Typography", 30, 400, 0, 0);
  assert(l && l->above == 0 && l->below == 0 && shotH == l->h);
}
static void test_tracking(void) {
  const char *paused = "\xD9\x85\xD8\xAA\xD9\x88\xD9\x82\xD9\x81";
  assert(text_width(paused, 30, 600, 4) == text_width(paused, 30, 600, 0));
  assert(text_width("PAUSED", 30, 600, 4) > text_width("PAUSED", 30, 600, 0) + 15);
}
static void test_file_names(void) {
  const char *name = "The.Last.Meridian.2026.IMAX.2160p.WEB-DL.DDP5.1.Atmos.DV.H265-LUMEN.mkv";
  for (int w = 300; w < 900; w += 37) {
    size_t next = 0;
    assert(text_wrap_page(name, w, 1, 24, 400, 0, &next) == 1);
    assert(next == strlen(name) || strchr(".-", name[next - 1]));
  }
  /* no such place: the word fills the line */
  const char *word = "Donaudampfschifffahrtsgesellschaftskapitaensmuetze";
  size_t next = 0;
  char part[64];
  text_wrap_page(word, 300, 1, 24, 400, 0, &next);
  assert(next > 4 && next < strlen(word));
  snprintf(part, sizeof part, "%.*s", (int)next + 1, word);
  assert(text_width(part, 24, 400, 0) > 300);
}

int main(int argc, char **argv) {
  char font[1024];
  assert(argc == 2);
  snprintf(font, sizeof font, "%s/fonts/NotoSansArabic.ttf", argv[1]);
  setenv("SB_TEXT_SYNC", "1", 1);
  assert(text_init(argv[1], 1));
  text_frame_begin();
  test_tails(font);
  test_tracking();
  test_file_names();
  free(shot);
  puts("text lines OK");
  return 0;
}
