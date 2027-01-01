/* What an open card says over its picture: the marks the poster had and where the viewer is, in every row alike. */
#include "../../src/ui/widgets.c"
#include <assert.h>

Scr SCR = SCR_HOME;
static int checks, chips, bars, lookups, watched, saved, standing, havePic = 1, rtl;
static unsigned ver = 1;
static CwInfo place;
static char said[160];
static float fill, alpha[8];
static int depth;
int app_rtl(void) { return rtl; }
double app_now(void) { return 100; }
unsigned lib_version(void) { return ver; }
unsigned i18n_gen(void) { return 1; }
int lib_item_watched(const Item *it) { return watched; }
int lib_has(const char *id) { return saved; }
int lib_id_is_anime(const char *type, const char *id) { return !strncmp(id, "kitsu:", 6); }
static cJSON entry;
cJSON *lib_get(const char *id) { lookups++; return standing ? &entry : NULL; }
int lib_standing(const cJSON *l, const Item *it, CwInfo *p) { *p = place; return standing; }
const char *sb_bg_card(const Item *it, char *b, size_t cap) { snprintf(b, cap, "%s", havePic ? "pic" : ""); return b; }
void sb_episode_words(int s, int e, char *out, size_t cap) { snprintf(out, cap, "S%d E%d", s, e); }
void sb_fmt_runtime(int m, char *out, size_t cap) { snprintf(out, cap, "%dmin", m); }
const char *T(const char *en) { return en; }
const char *T1(const char *en, const char *k, const char *v) {
  static char b[64];
  snprintf(b, sizeof b, "%s left", v);
  return b;
}
int text_line_height(int px) { return px; }
float text_width(const char *s, int px, int w, float t) { return 10 * strlen(s); }
float text_draw(const char *s, float x, float y, int px, int w, uint32_t c, float t, float m, int a) {
  snprintf(said, sizeof said, "%s", s);
  chips++;
  return 0;
}
void icon_draw(const char *n, float x, float y, float s, uint32_t c) { checks += !strcmp(n, "check") ? 1 : 10; }
void gfx_rrect_h(float x, float y, float w, float h, float r, uint32_t a, uint32_t b) { bars++; fill = w; }
void gfx_opacity_push(float a) { alpha[depth++] = a; }
void gfx_opacity_pop(void) { depth--; }
void gfx_scale_push(float a, float b, float c, float d) {}
void gfx_scale_pop(void) {}
void gfx_shadow(float x, float y, float w, float h, float r, float b, uint32_t c) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) {}
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t t, uint32_t b) {}
void gfx_ring(float x, float y, float w, float h, float r, float t, uint32_t c) {}

static int failed;
static void expect(const char *what, const Item *it, int marks, const char *chip, float want) {
  checks = chips = bars = 0;
  said[0] = 0;
  fill = 0;
  ver++;
  card_open_info(it, 48, 186, 532, 281, 1, 1);
  int ok = checks == marks && !strcmp(said, chip) && fabsf(fill - 500 * want) < 0.5f && !depth &&
           (card_open_chip_w(it) > 0) == (chip[0] != 0);
  failed += !ok;
  printf("%s %s: marks %d, \"%s\", bar %.0f of 500\n", ok ? "ok  " : "FAIL", what, checks, said, fill);
}
static void poster(const char *what, const Item *it, int label, const char *chip, float want) {
  bars = 0;
  said[0] = 0;
  fill = 0;
  ver++;
  poster_place(it, 48, 186, 232, 348, label);
  int ok = !strcmp(said, chip) && fabsf(fill - 200 * want) < 0.5f;
  failed += !ok;
  printf("%s %s: \"%s\", bar %.0f of 200\n", ok ? "ok  " : "FAIL", what, said, fill);
}
int main(void) {
  Item film = { .id = "tt1", .type = "movie", .name = "F" }, show = { .id = "tt2", .type = "series", .name = "S" };
  expect("never started", &film, 0, "", 0);
  watched = 1;
  expect("film seen", &film, 1, "", 0);
  saved = 1;
  expect("film seen and saved", &film, 11, "", 0);
  watched = saved = 0;
  standing = LIB_PLACE;
  place = (CwInfo){ .vid = "tt1", .pct = 0.4f, .leftMin = 50 };
  expect("film half way, any row", &film, 0, "50min left", 0.4f);
  place = (CwInfo){ .vid = "tt2:2:4", .pct = 0.25f, .leftMin = 30 };
  expect("series half way, any row", &show, 0, "S2 E4 \xC2\xB7 30min left", 0.25f);
  standing = LIB_BEGUN;
  expect("series begun, no place", &show, 0, "", 0);
  watched = 1;
  standing = LIB_WATCHED | LIB_PLACE;
  expect("series seen: its check, no bar", &show, 1, "S2 E4", 0);
  place = (CwInfo){ .vid = "tt1", .pct = 0.22f, .leftMin = 122 };
  expect("film seen: its check alone", &film, 1, "", 0);
  Item again = { .id = "tt1", .type = "movie", .videoId = "tt1", .progress = 0.22f, .left = 122, .cw = 1 };
  expect("film seen, in Continue Watching", &again, 1, "", 0);
  poster("poster seen", &film, 0, "", 0);
  watched = 0;
  poster("poster of a film half way", &film, 0, "", 0.22f);
  place = (CwInfo){ .vid = "tt2:2:4", .pct = 0.25f, .leftMin = 30 };
  poster("poster of a series half way", &show, 0, "S2 E4", 0.25f);
  poster("the same with its name on it", &show, 1, "", 0.25f);
  standing = 0;
  poster("poster never started", &show, 0, "", 0);
  standing = LIB_PLACE;
  ver++;
  lookups = 0;
  Item many[48] = { 0 };
  for (int f = 0; f < 60; f++)
    for (int i = 0; i < 48; i++) {
      snprintf(many[i].id, sizeof many[i].id, "tt%07d", 90000 + i * 37);
      strcpy(many[i].type, "movie");
      poster_place(&many[i], 0, 0, 232, 348, 0);
    }
  printf("%s 48 posters looked up %d time(s) in 60 frames\n", lookups <= 48 ? "ok  " : "FAIL", lookups);
  failed += lookups > 48;
  watched = standing = 0;
  Item cw = { .id = "tt2", .type = "series", .videoId = "tt2:1:5", .progress = 0.5f, .left = 30, .cw = 1 };
  lookups = 0;
  expect("Continue Watching", &cw, 0, "S1 E5 \xC2\xB7 30min left", 0.5f);
  Item up = { .id = "tt2", .type = "series", .videoId = "tt2:1:6", .up = 1, .upSe = 1, .upEp = 6 };
  expect("Continue Watching, next episode", &up, 0, "S1 E6 \xC2\xB7 Up next", 0);
  Item an = { .id = "kitsu:9", .type = "series", .videoId = "kitsu:9:17", .progress = 0.5f, .left = 9 };
  expect("anime", &an, 0, "E17 \xC2\xB7 9min left", 0.5f);
  failed += lookups != 0; /* its items bring their place */
  Item tm = { .id = "tmdb:603", .type = "movie", .videoId = "tmdb:603", .progress = 0.5f, .left = 9 };
  expect("film numbered by TMDB has no episode", &tm, 0, "9min left", 0.5f);
  rtl = 1;
  expect("right to left", &cw, 0, "S1 E5 \xC2\xB7 30min left", 0.5f);
  rtl = 0;
  standing = LIB_PLACE;
  lookups = 0;
  for (int i = 0; i < 60; i++)
    card_open_info(&show, 0, 0, 800, 396, 1, 1);
  printf("%s looked up %d time(s) in 60 frames\n", lookups <= 1 ? "ok  " : "FAIL", lookups);
  failed += lookups > 1;
  havePic = 0;
  watched = 1;
  checks = 0;
  ver++;
  card_open_info(&show, 0, 0, 800, 396, 1, 1);
  printf("%s no wide picture: marks drawn once, by the card itself\n", checks ? "FAIL" : "ok  ");
  return failed + checks != 0;
}
