/* tests/bghd: which backdrops have a Full HD copy, and its address */
#include "core/bghd.h"
static int fails;
#define CHECK(c) ((c) ? (void)0 : (void)(fprintf(stderr, "FAIL %d: %s\n", __LINE__, #c), fails++))
int main(void) {
  char b[512], tiny[40];
  CHECK(bg_hd_url("https://image.tmdb.org/t/p/w1280/abc.jpg", b, sizeof b));
  CHECK(!strcmp(b, "https://image.tmdb.org/t/p/w1920_and_h1080_multi_faces/abc.jpg"));
  CHECK(!bg_hd_url("https://image.tmdb.org/t/p/w780/abc.jpg", b, sizeof b));
  CHECK(!bg_hd_url("https://image.tmdb.org/t/p/w1280/", b, sizeof b));
  CHECK(!bg_hd_url("https://live.metahub.space/background/medium/tt1/img", b, sizeof b));
  CHECK(!bg_hd_url("https://example.org/?u=https://image.tmdb.org/t/p/w1280/abc.jpg", b, sizeof b));
  CHECK(!bg_hd_url("", b, sizeof b) && !bg_hd_url(NULL, b, sizeof b));
  CHECK(!bg_hd_url("https://image.tmdb.org/t/p/w1280/abc.jpg", tiny, sizeof tiny)); /* never a cut address */
  puts(fails ? "bghd: failed" : "bghd: ok");
  return fails != 0;
}
