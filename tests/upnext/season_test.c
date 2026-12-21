/* Exercise the detail page's actual season ordering and arrow handling without a player or UI. */
#define SB_DETAIL_NAV_TEST 1 /* keep ASan from retaining the screen's entire callback table */
#include "../../src/screens/detail.c"
#include <assert.h>

static int held;
int app_key_held(void) {
  return held;
}

static void arrow(int key, int repeat, int moved, const char *id) {
  held = repeat;
  assert(step_episode(key) == moved);
  assert(D.zone == 2 && !D.sPending && !D.epsStale);
  assert(D.eps == D.seasons[D.seasonIdx].eps && D.neps == D.seasons[D.seasonIdx].neps);
  assert(D.epIdx >= 0 && D.epIdx < D.neps);
  assert(!strcmp(js_str(D.eps[D.epIdx], "id", ""), id));
}

int main(void) {
  /* Unordered, sparse numbering, two single-episode rows, specials displayed last. */
  D.meta = cJSON_Parse("{\"videos\":["
                       "{\"season\":0,\"episode\":1,\"id\":\"special\"},"
                       "{\"season\":7,\"episode\":4,\"id\":\"only\"},"
                       "{\"season\":1,\"episode\":8,\"id\":\"last\"},"
                       "{\"season\":1,\"episode\":1,\"id\":\"first\"},"
                       "{\"season\":1,\"episode\":2,\"id\":\"middle\"}]}");
  assert(D.meta);
  build_seasons();
  assert(select_episode(NULL, 7, 4, 1) && D.zone == 2);
  assert(!strcmp(js_str(D.eps[D.epIdx], "id", ""), "only"));
  assert(!select_episode(NULL, 7, 8, 1));
  assert(select_episode("first", 0, 0, 1));
  arrow(K_LEFT, 0, 0, "first");
  arrow(K_RIGHT, 0, 1, "middle");
  arrow(K_RIGHT, 1, 1, "last");
  unsigned ver = D.ver;
  for (int i = 0; i < 8; i++)
    arrow(K_RIGHT, 1, 0, "last");
  assert(D.ver == ver);

  held = 0;
  D.sPending = 1;
  assert(!step_episode(K_RIGHT) && D.ver == ver);
  D.sPending = 0;
  tween_set(&D.epsX, -EP_W);
  tween_set(&D.epRingX, 2 * EP_W);
  D.epHold = 1;
  arrow(K_RIGHT, 0, 1, "only");
  assert(!D.epHold && D.ver != ver && D.epsX.v == 0 && D.epRingX.v == 0);
  rsEp = D.epIdx;
  rsEps = D.eps;
  arrow(K_RIGHT, 1, 0, "only");
  arrow(K_RIGHT, 0, 1, "special");
  assert(rsEp == D.epIdx && rsEps != D.eps); /* the restart target changes between two one-episode seasons */
  arrow(K_RIGHT, 0, 0, "special");
  arrow(K_LEFT, 0, 1, "only");
  arrow(K_LEFT, 1, 0, "only");
  arrow(K_LEFT, 0, 1, "last");
  assert(D.epsX.v == -EP_W && D.epRingX.v == 2 * EP_W);
  arrow(K_LEFT, 1, 1, "middle");
  arrow(K_LEFT, 1, 1, "first");
  arrow(K_LEFT, 1, 0, "first");

  cJSON_Delete(D.meta);
  D.meta = NULL;
  build_seasons();
  held = 0;
  assert(!step_episode(K_LEFT) && !step_episode(K_RIGHT));
  puts("Detail season navigation passed");
  return 0;
}
