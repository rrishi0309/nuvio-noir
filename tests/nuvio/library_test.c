/* The real library filters and status chooser against a replaceable local profile. */
#include "screens/lib.c"
#include "../glass_stubs.h"
#include <assert.h>

Scr SCR = SCR_LIB;
Screen *app_overlay;
static unsigned scope = 1;
static int saves, nuvio = 1;
static cJSON *library;
unsigned store_scope_serial(void) { return scope; }
const char *store_get(const char *k, const char *d) { return !strcmp(k, "libSort") ? "imdb" : d; }
int acct_is_nuvio(void) { return nuvio; }
int lib_has(const char *id) { return lib_get(id) != NULL; }
cJSON *lib_get(const char *id) { return cJSON_GetObjectItem(library, id); }
void lib_save(cJSON *it) { assert(it && nuvio); saves++; }
void toast(const char *s, int ms, const char *k) { assert(s[0]); }
const char *T(const char *s) { return s; }
const char *i18n_lang(void) { return "en"; }
int app_rtl(void) { return 0; }
void gfx_rect(float x, float y, float w, float h, uint32_t c) {}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t c) {}
void icon_draw(const char *s, float x, float y, float w, uint32_t c) {}
void hit_add(float x, float y, float w, float h, HitFn f, HitFn a, int i, int b) {}
void hit_act(float x, float y, float w, float h, HitFn a, int i, int b) {}
void hit_shield(float x, float y, float w, float h) {}
int text_line_height(int px) { return px; }
float text_draw(const char *s, float x, float y, int px, int wt, uint32_t c, float t, float w, int a) {
  assert(x >= 0 && y >= 0 && x + w <= SB_W && y + px <= SB_H);
  return w;
}

int main(void) {
  LibIt entries[] = {
    { .it = { .type = "series", .id = "a", .name = "Alpha", .catalog = { .runtime = 90, .imdbScore = 8 } },
      .status = NM_HOLD },
    { .it = { .type = "movie", .id = "b", .name = "Beta", .catalog = { .runtime = 120, .imdbScore = 9 } },
      .status = NM_PLAN },
    { .it = { .type = "movie", .catalog = { .runtime = 150 } }, .status = NM_COMPLETED },
    { .it = { .type = "movie" }, .status = NM_PLAN },
    { .it = { .type = "tv" } },
  };
  L.all = entries;
  L.nall = 5;
  render();
  assert(L.n == 4 && at(0) == &entries[1] && at(1) == &entries[0] && L.counts[CHANNELS] == 1);
  for (int i = 1; i <= 3; i++) {
    L.limit = i;
    render();
    assert(L.n == i);
  }
  L.status = NM_HOLD;
  render();
  assert(L.n == 1 && at(0) == entries);
  L.tab = CHANNELS;
  render();
  assert(L.n == 1 && !strcmp(at(0)->it.type, "tv") && LH == LW);
  char buf[40];
  assert(!finish_time(&entries[3], 0, buf, sizeof buf));
  assert(finish_time(&entries[0], 23 * 3600, buf, sizeof buf) && !strcmp(buf, "12:30 AM"));
  entries[0].cw = 1;
  entries[0].left = 12;
  assert(finish_time(&entries[0], 23 * 3600, buf, sizeof buf) && !strcmp(buf, "11:12 PM"));
  library = cJSON_Parse("{\"a\":{\"type\":\"series\",\"removed\":false,\"nvStatus\":\"hold\"},"
                        "\"b\":{\"type\":\"movie\",\"removed\":false}}");
  lib_status_show(&entries[0].it);
  assert(app_overlay && picker.n == 5 && picker.pos == 2);
  app_overlay->draw();
  app_overlay->key(K_DOWN);
  app_overlay->key(K_OK);
  assert(saves == 1 && !app_overlay && nm_status(lib_get("a")) == NM_COMPLETED);
  lib_status_show(&entries[1].it);
  assert(app_overlay && picker.n == 3);
  scope++;
  app_overlay->key(K_OK);
  assert(!app_overlay && saves == 1);
  nuvio = 0;
  lib_status_show(&entries[1].it);
  assert(!app_overlay);
  cJSON_Delete(library);
  free(L.items);
  puts("My List filters, sorting, finish clock, channel grid and chooser passed");
}
