/* My List, as it is opened, filtered and looked at. */
#define SB_LIB_TEST 1
#include "screens/lib.c"
#include "resume.h"
/* The sanitizer can retain the status chooser's screen callbacks even though this
   fixture only opens the list. Supply their drawing and pointer dependencies. */
uint32_t ACC, ACC2;
void toast(const char *msg, int ms, const char *key) {}
void hit_act(float x, float y, float w, float h, HitFn act, int a, int b) {}
void hit_add(float x, float y, float w, float h, HitFn focus, HitFn act, int a, int b) {}
void hit_shield(float x, float y, float w, float h) {}
void gfx_rect(float x, float y, float w, float h, uint32_t color) {}
void gfx_rrect_h(float x, float y, float w, float h, float r, uint32_t left, uint32_t right) {}
void gfx_rrect_v(float x, float y, float w, float h, float r, uint32_t top, uint32_t bottom) {}
void gfx_ring(float x, float y, float w, float h, float r, float thickness, uint32_t color) {}
void gfx_shadow(float x, float y, float w, float h, float r, float blur, uint32_t color) {}
void lglass_rim(float x, float y, float w, float h, float r, float a0, float a1, int topLeft) {}
void icon_draw(const char *name, float x, float y, float size, uint32_t color) {}
float text_draw(const char *s, float x, float y, int px, int weight, uint32_t color, float track, float maxw, int align) {
  return 0;
}

void list_open(int tab) {
  L.tab = L.ri = tab;
  L.idx = 0;
  L.zone = 1;
  if (L.built && L.ver == lib_version())
    render();
  enter(NULL);
}
/* a frame with My List on the screen: what the library did meanwhile shows */
void list_tick(void) {
  tick(0.016f);
}
const char *list_ids(void) {
  static char ids[1024];
  size_t n = 0;
  ids[0] = 0;
  for (int i = 0; i < L.n && n < sizeof ids; i++)
    n += (size_t)snprintf(ids + n, sizeof ids - n, "%s%s", n ? " " : "", at(i)->it.id);
  return ids;
}
int list_count(int tab) {
  return L.counts[tab];
}
int list_size(void) {
  return L.n;
}
void list_select(const char *id) {
  L.zone = 1;
  for (int i = 0; i < L.n; i++)
    if (!strcmp(at(i)->it.id, id))
      L.idx = i;
}
const Item *list_focused(void) {
  return focused();
}
int list_leaving(void) { /* the card fading out, by its place; -1 none */
  return L.remAt > 0 ? L.remIdx : -1;
}
int list_order(void) {
  return sort_key();
}
