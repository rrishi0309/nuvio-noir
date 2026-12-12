/* Preview settings and the TV's muted startup use no real account or device. */
#include "../../src/core/bgtrailer.c"
#include <assert.h>

static int ram = 2400;
static char mode[24], master[24], volume[24];
int plat_mem_total_mb(void) { return ram; }
static char *pref(const char *key) {
  if (!strcmp(key, "bgTrailer")) return master;
  if (!strcmp(key, "bgPreview")) return mode;
  assert(!strcmp(key, "bgTrailerVol"));
  return volume;
}
void store_set(const char *key, const char *value) {
  snprintf(pref(key), sizeof mode, "%s", value);
}
const char *store_get(const char *key, const char *fallback) {
  return *pref(key) ? pref(key) : fallback;
}
int main(void) {
  assert(!strcmp(bgt_preference(), "imdb") && bgt_volume() == 0);
  ram = 900;
  assert(!strcmp(bgt_preference(), "off"));
  bgt_set_preference("bgPreview", "trailer");
  assert(!strcmp(bgt_preference(), "trailer") && bgt_volume() == 0);
  store_set("bgTrailerVol", "5");
  assert(bgt_volume() == 5);
  bgt_set_preference("bgTrailer", "false");
  assert(!strcmp(bgt_preference(), "off") && bgt_volume() == 0);
  bgt_set_preference("bgTrailer", "true");
  assert(!strcmp(bgt_preference(), "trailer") && bgt_volume() == 5);
  bgt_set_preference("bgPreview", "off");
  assert(!strcmp(master, "false") && bgt_volume() == 0);
  bgt_set_preference("bgTrailer", "true");
  assert(!strcmp(bgt_preference(), "imdb"));
  store_set("bgTrailerVol", "70");
  assert(bgt_volume() == 70);
  clip = 1;
  assert(bgt_volume() == 0);
  clip = 0;
  const char *bad[] = { "0", "-1", "bad", "100x", "101", "9999999999999999999999" };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
    store_set("bgTrailerVol", bad[i]);
    assert(bgt_volume() == 0);
  }
  puts("Preview volume and master switch passed");
}
