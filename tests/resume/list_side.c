/* My List, as it is opened, filtered and looked at. */
#define SB_LIB_TEST 1
#include "screens/lib.c"
#include "resume.h"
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
