/* Run the TV's real release reader and scroll code without a display or a network. */
#define SB_NEWS_TEST 1 /* avoid retaining the entire render callback table under GCC ASan */
#include "../../src/screens/welcome.c"
#include <assert.h>

static const char *version;
const char *update_current(void) { return version; }
const char *plat_asset_dir(void) { return "assets"; }
int icon_exists(const char *name) { return name[0] != 0; }
unsigned anim_moves;

static void check_scroll(void) {
  W.newsView = 590;
  W.newsHeight = 0;
  for (int i = 0; i < W.nnews; ++i) {
    W.news[i].top = W.newsHeight;
    W.newsHeight += i == 2 ? 800 : 150;
  }
  float limit = W.newsHeight - W.newsView;
  assert(limit > 0);
  tween_set(&W.newsY, 0);
  scroll_news(K_UP);
  assert(W.newsY.to == 0);
  scroll_news(K_DOWN);
  scroll_news(K_DOWN);
  assert(W.newsY.to == 300); /* multiple wheel events within one frame */
  scroll_news(K_DOWN);
  assert(W.newsY.to > 300 && W.newsY.to < 890); /* don't skip a tall entry */
  for (int i = 0; i < W.nnews + 10; i++)
    scroll_news(K_DOWN);
  assert(W.newsY.to == limit);
  scroll_news(K_CH_UP);
  assert(W.newsY.to < limit && W.newsY.to > limit - W.newsView);
  scroll_news(K_CH_DOWN);
  assert(W.newsY.to == limit);
  for (int i = 0; i < W.nnews + 10; i++)
    scroll_news(K_UP);
  assert(W.newsY.to == 0);
  W.newsView = W.newsHeight + 1;
  scroll_news(K_DOWN);
  assert(W.newsY.to == 0);
}
int main(int argc, char **argv) {
  assert(argc == 2);
  version = argv[1];
  assert(load(0) && !strcmp(W.news[0].version, version));
  int current = W.nnews;
  assert(load(1) && W.nnews > current && !strcmp(W.news[0].version, version));
  assert(W.news[current].version[0] && strcmp(W.news[current].version, version));
  check_scroll();
  version = "0.4.1";
  assert(load(0) && !strcmp(W.news[0].version, version));
  current = W.nnews;
  assert(load(1) && W.nnews > current && !strcmp(W.news[0].version, version));
  assert(!strcmp(W.news[current].version, "0.4.0"));
  version = "0.4.0";
  assert(load(0) && W.nnews == 8 && !strcmp(W.news[0].version, version));
  check_scroll();
  version = "999.0.0";
  assert(!load(0) && !W.nnews); /* never offer an unrelated release as current */
  puts("Release selection, history and scrolling passed");
}
