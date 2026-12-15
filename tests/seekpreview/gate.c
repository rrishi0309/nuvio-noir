/* Exercise the player itself with no network, decoder, GL context or video backend. */
#include "../../src/screens/player.c"
#include <assert.h>

static const char *setting;
static VidState state = VID_PLAYING;
static int touch, requests, clears, images;
static double requested;
float gfx_layout_w = 1920, gfx_layout_h = 1080;

const char *store_get(const char *key, const char *fallback) {
  assert(!strcmp(key, "seekPreviews") && !strcmp(fallback, "false"));
  return setting ? setting : fallback;
}
VidState video_state(void) {
  return state;
}
int form_touch(void) {
  return touch;
}
double video_duration(void) {
  return 100;
}
unsigned seek_preview(const char *url, double seconds) {
  assert(url == P.url);
  requests++;
  requested = seconds;
  return 1;
}
void seek_preview_clear(void) {
  clears++;
}
void gfx_rrect(float x, float y, float w, float h, float r, uint32_t color) {}
void gfx_image(GLuint tex, float x, float y, float w, float h, float radius, uint32_t tint, float u0, float v0,
               float u1, float v1) {
  assert(tex == 1 && x >= 12 && x + w <= SB_W - 12 && y >= 12 && w * 9 == h * 16);
  images++;
}
static void no_preview(void) {
  int before = requests;
  preview_draw(100, 400);
  assert(requests == before && images == before);
}
int main(void) {
  strcpy(P.type, "movie");
  strcpy(P.url, "https://example.invalid/movie.mkv");
  P.open = P.started = P.live = 1;
  P.seekT = 23.5;
  P.seekCommitAt = 10;
  no_preview();
  setting = "false";
  no_preview();
  setting = "true";
  preview_draw(0, 400);
  assert(requests == 1 && images == 1 && requested == 23.5 && P.seekT == 23.5 && P.seekCommitAt == 10);
  cancel_seek();
  assert(clears == 1 && P.seekT < 0);
  no_preview();
  P.osd = P.hvOn = 1;
  P.hvP = .25;
  state = VID_PAUSED;
  preview_draw(SB_W, 400);
  assert(requests == 2 && images == 2 && requested == 25 && P.seekT < 0);
  P.osd = 0;
  no_preview();
  P.osd = 1;
  state = VID_BUFFERING;
  no_preview();
  state = VID_PLAYING;
  P.st.p2p = 1;
  no_preview();
  P.st.p2p = 0;
  strcpy(P.st.url, "http://127.0.0.1:1234/stream/file");
  no_preview();
  P.st.url[0] = 0;
  P.isHls = 1;
  no_preview();
  P.isHls = 0;
  P.dts.conv = 2;
  no_preview();
  P.dts.conv = 0;
  P.isTrailer = 1;
  no_preview();
  P.isTrailer = 0;
  P.altTried = 1;
  no_preview();
  P.altTried = 0;
  strcpy(P.type, "tv");
  no_preview();
  strcpy(P.type, "series");
  touch = 1;
  no_preview();
  touch = 0;
  P.closing = 1;
  no_preview();
  P.closing = 0;
  assert(preview_time() == 25);
  setting = "false";
  no_preview();
  puts("seek previews: disabled by default, remote, hover, geometry, cancellation and exclusions OK");
}
