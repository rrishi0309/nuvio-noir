/* Use the title page's actual rails and focus, with no renderer or device. */
#define SB_DETAIL_NAV_TEST 1
#include "../../src/screens/detail.c"
#include <assert.h>

static int held;
int app_key_held(void) {
  return held;
}

int main(void) {
  D.meta = cJSON_Parse(
      "{\"videos\":[{\"id\":\"one\",\"season\":1,\"episode\":1},"
      "{\"id\":\"two\",\"season\":2,\"episode\":1},"
      "{\"id\":\"other\",\"season\":1,\"episode\":2},"
      "{\"id\":\"special\",\"season\":0,\"episode\":1}]}");
  const cJSON *videos = js_arr(D.meta, "videos");
  assert(cJSON_GetArraySize(videos) == 4);
  EpisodeOrder order = { .videos = calloc(4, sizeof *order.videos), .count = 4, .matched = 2, .regular = 3 };
  assert(order.videos);
  order.videos[0] = cJSON_GetArrayItem(videos, 1);
  order.videos[1] = cJSON_GetArrayItem(videos, 0);
  order.videos[2] = cJSON_GetArrayItem(videos, 2);
  order.videos[3] = cJSON_GetArrayItem(videos, 3);
  build_ordered(order);
  assert(D.nseasons == 3 && D.seasons[0].n == ORDER_MAIN && D.seasons[1].n == ORDER_OTHER && D.seasons[2].n == 0);
  assert(select_episode(NULL, 2, 1, 1) && D.epIdx == 0 && D.eps[0] == order.videos[0]);
  assert(select_episode(NULL, 1, 1, 1) && D.epIdx == 1);
  held = 1;
  assert(!step_episode(K_RIGHT) && D.seasonIdx == 0);
  held = 0;
  assert(step_episode(K_RIGHT) && D.seasonIdx == 1 && D.eps[D.epIdx] == order.videos[2]);
  assert(step_episode(K_RIGHT) && D.seasonIdx == 2 && D.eps[D.epIdx] == order.videos[3]);
  assert(step_episode(K_LEFT) && D.seasonIdx == 1 && D.eps[D.epIdx] == order.videos[2]);
  build_seasons();
  assert(!D.orderVideos && D.nseasons == 3 && D.seasons[0].n == 1);
  assert(select_episode("two", 0, 0, 1) && D.seasons[D.seasonIdx].n == 2);
  free_seasons();
  cJSON_Delete(D.meta);

  OP.n = ORDER_VISIBLE + 2;
  order_page(1, 0);
  assert(OP.pos == ORDER_VISIBLE && OP.top == 1);
  order_hover(0, 0);
  assert(OP.pos == 0 && OP.top == 0);
  puts("Episode order detail navigation passed");
  return 0;
}
