/* tests/homeslots: Home's row order rule (src/core/homeslots.c): the default order, a saved order and hidden rows, a
   catalog not in the saved order after the row it follows, the live row, old position keys moved to stable ones, and
   Nuvio Noir's rows (Top 10, Taste's, For you on, the rows the person moved or hid) */
#include "core/homeslots.h"
#include "core/store.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <SDL2/SDL.h>
Uint32 SDL_GetTicks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (Uint32)(t.tv_sec * 1000 + t.tv_nsec / 1000000); }
void plat_thread_background(int n) { (void)n; }
int live_type(const char *t) { return t && (!strcmp(t, "tv") || !strcmp(t, "channel")); }
static int fails, checks;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)
static CatalogDef D[4];
static void def(int i, const char *key, const char *okey, const char *type, const char *title) { memset(&D[i], 0, sizeof D[i]); snprintf(D[i].key, sizeof D[i].key, "%s", key); snprintf(D[i].okey, sizeof D[i].okey, "%s", okey); snprintf(D[i].type, sizeof D[i].type, "%s", type); snprintf(D[i].title, sizeof D[i].title, "%s", title); }
static const char *order(HomeSlot *s, int n) { static char b[400]; b[0] = 0; for (int i = 0; i < n; i++) { strcat(b, s[i].key); if (s[i].hidden) strcat(b, "*"); if (i < n - 1) strcat(b, ","); } return b; }
int main(void) {
  const char *dir = "/tmp/sb_homeslots_test"; char cmd[200]; snprintf(cmd, sizeof cmd, "rm -rf %s && mkdir -p %s", dir, dir); if (system(cmd)) {} store_init(dir);
  def(0, "hAAA", "a0_0", "movie", "Popular"); def(1, "hBBB", "a0_1", "series", "Series"); def(2, "hCCC", "a1_0", "tv", "Channels"); def(3, "hDDD", "a2_0", "movie", "Other");
  HomeSlot s[16]; int n;
  n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "cw,up,fy*,live,c:hAAA,c:hBBB,c:hDDD"), "default: cw, up, For you (off), live, the catalogs (a live one held by the live row)");
  n = home_slots(s, 10, D, 4, 0, 0); CHECK(!strcmp(order(s, n), "cw,up,fy*,c:hAAA,c:hBBB,c:hCCC,c:hDDD"), "no live row: a live catalog is a row of its own");
  store_set("homeLayout", "{\"o\":[\"c:hDDD\",\"cw\",\"live\",\"up\",\"c:hAAA\"],\"h\":[\"up\"]}");
  n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "c:hDDD,cw,live,up*,fy*,c:hAAA,c:hBBB"), "saved order and hidden; one not saved goes after the row it follows");
  store_set("homeLayout", "{\"o\":[\"c:a2_0\",\"cw\",\"up\",\"live\",\"c:a0_0\"],\"h\":[\"c:a0_1\"]}");
  n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "c:hDDD,cw,up,fy*,live,c:hAAA,c:hBBB*"), "old position keys read as the catalogs that have them now");
  CHECK(strstr(store_get("homeLayout", ""), "c:hDDD") && !strstr(store_get("homeLayout", ""), "c:a"), "and saved again in the stable keys");
  n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "c:hDDD,cw,up,fy*,live,c:hAAA,c:hBBB*"), "the same order the next time");
  def(0, "hAAA", "a1_0", "movie", "Popular"); def(3, "hDDD", "a3_0", "movie", "Other"); /* (an addon installed before them: positions shift, keys do not) */
  n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "c:hDDD,cw,up,fy*,live,c:hAAA,c:hBBB*"), "an addon installed elsewhere moves no saved row");
  store_set("homeLayout", "not json"); n = home_slots(s, 10, D, 4, 1, 0); CHECK(n == 7 && !strcmp(s[0].key, "cw"), "a broken layout: the default order");
  store_set("homeLayout", "{\"o\":[\"cw\",\"fy\",\"up\",\"live\"],\"h\":[]}"); n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "cw,fy,up,live,c:hAAA,c:hBBB,c:hDDD"), "For you turned on and moved: shown where it was put");
  store_set("homeLayout", "{\"o\":[\"cw\",\"fy\",\"up\"],\"h\":[\"fy\"]}"); n = home_slots(s, 10, D, 4, 1, 0); CHECK(!strcmp(order(s, n), "cw,fy*,live,c:hAAA,c:hBBB,c:hDDD,up"), "For you turned off again (the rows not saved follow it, as any row)");
  /* Nuvio Noir: its own default order and rows; For you on unless the person hid it; the rows moved or hid marked */
  store_set("homeLayout", ""); n = home_slots(s, 16, D, 4, 1, HS_F_NOIR | HS_F_TOP10);
  CHECK(!strcmp(order(s, n), "cw,fy,t10m,t10s,b1,b2,up,gem,new,live,c:hAAA,c:hBBB,c:hDDD"), "Noir: cw, For you (on), Top 10, Because, Upcoming, gems, new, live, the catalogs");
  n = home_slots(s, 16, D, 4, 1, HS_F_NOIR); CHECK(!strcmp(order(s, n), "cw,fy,b1,b2,up,gem,new,live,c:hAAA,c:hBBB,c:hDDD"), "Noir without Top 10 (no key, or turned off)");
  CHECK(s[2].kind == HS_BECAUSE1 && s[3].kind == HS_BECAUSE2 && s[5].kind == HS_GEMS && s[6].kind == HS_NEW, "Taste's rows' kinds");
  n = home_slots(s, 16, D, 4, 1, HS_F_TOP10); CHECK(!strcmp(order(s, n), "cw,up,fy*,t10m,t10s,live,c:hAAA,c:hBBB,c:hDDD"), "not Noir: no Taste rows, For you off");
  store_set("homeLayout", "{\"o\":[\"cw\",\"up\",\"fy\",\"live\"],\"h\":[\"fy\"]}"); n = home_slots(s, 16, D, 4, 1, HS_F_NOIR);
  { int fy = -1; for (int i = 0; i < n; i++) if (!strcmp(s[i].key, "fy")) fy = i; CHECK(fy >= 0 && !s[fy].hidden && !strcmp(s[1].key, "up"), "Noir: Origin's For you off, saved by a move of another row, does not hide it"); }
  store_set("homeLayout", "{\"o\":[\"cw\",\"fy\",\"c:hBBB\"],\"h\":[\"fy\"],\"m\":[\"fy\",\"c:hBBB\"]}"); n = home_slots(s, 16, D, 4, 1, HS_F_NOIR);
  { int fy = -1, bb = -1, cw = -1; for (int i = 0; i < n; i++) { if (!strcmp(s[i].key, "fy")) fy = i; if (!strcmp(s[i].key, "c:hBBB")) bb = i; if (!strcmp(s[i].key, "cw")) cw = i; }
    CHECK(fy >= 0 && s[fy].hidden && s[fy].touched, "Noir: For you hidden by the person stays hidden"); CHECK(bb >= 0 && s[bb].touched && cw == 0 && !s[cw].touched, "the rows moved are marked, the others not"); }
  /* Noir's cold start (SPEC 4.6): "Pick a few you love" second while it shows, For you after it; never outside Noir */
  store_set("homeLayout", ""); n = home_slots(s, 16, D, 4, 1, HS_F_NOIR | HS_F_TOP10 | HS_F_COLD);
  CHECK(!strcmp(order(s, n), "cw,pick,fy,t10m,t10s,b1,b2,up,gem,new,live,c:hAAA,c:hBBB,c:hDDD") && s[1].kind == HS_COLD, "Noir, a new profile: cw, Pick a few you love, For you, ...");
  n = home_slots(s, 16, D, 4, 1, HS_F_TOP10 | HS_F_COLD); { int pk = 0; for (int i = 0; i < n; i++) pk += !strcmp(s[i].key, "pick"); CHECK(!pk, "not Noir: no cold start row"); }
  store_set("homeLayout", "{\"o\":[\"cw\",\"fy\",\"c:hBBB\"]}"); n = home_slots(s, 16, D, 4, 1, HS_F_NOIR | HS_F_COLD); CHECK(!strcmp(s[0].key, "cw") && !strcmp(s[1].key, "pick") && !strcmp(s[2].key, "fy"), "a saved order without it: it follows Continue Watching");
  if (fails) printf("%d of %d checks failed\n", fails, checks); else printf("all ok (%d checks)\n", checks);
  return fails != 0; }
