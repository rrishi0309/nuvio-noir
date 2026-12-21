/* The title page's button and what OK on it does, without a renderer. */
#define SB_DETAIL_NAV_TEST 1
/* the press ends here, at the player's door */
#define player_choose_best test_choose_best
#define player_shuffle_episodes test_shuffle
#define player_prepare test_prepare
#define sb_resume_stream test_resume_stream
#include "screens/detail.c"
#include <assert.h>
#include "resume.h"
void page_open(const Item *it, const char *meta) {
  page_close();
  D.p.it = *it;
  D.meta = meta ? cJSON_Parse(meta) : NULL;
  if (!meta)
    return;
  assert(D.meta);
  load_watched();
  saved_note();
  if (is_series()) {
    char vid[80];
    build_seasons();
    load_watched();
    opening_video(vid, sizeof vid);
    D.p.it.videoId[0] = 0;
    select_episode(vid, 0, 0, 0);
  }
}
int page_select(const char *vid) {
  return select_episode(vid, 0, 0, 0);
}
const char *page_video(void) {
  return D.eps && D.epIdx < D.neps ? js_str(D.eps[D.epIdx], "id", "") : "";
}
const char *page_label(void) {
  static char out[PLAY_LABEL_CAP];
  const char *icon;
  btn_label_now(B_PLAY, out, sizeof out, &icon);
  return out;
}
int page_restart(void) {
  char vid[80];
  Stream s;
  return restart_target(vid, sizeof vid, &s);
}
void page_press(void) {
  play_press();
  if (D.playWait)
    snprintf(pressed.how, sizeof pressed.how, "wait");
}
void page_back_from_player(void) {
  detail_refresh_watched();
}
int page_seasons(void) {
  return D.nseasons;
}
int page_season(void) {
  return D.nseasons ? D.seasons[D.seasonIdx].n : -1;
}
const char *page_player_label(const char *vid) {
  static char out[200];
  ep_label(vid, out, sizeof out);
  return out;
}
float page_rise(float y, float formats, float facts, float buttons, float *formatsA, float *factsA) {
  D.btnsA.v = buttons;
  return eps_rise(y, formats, facts, formatsA, factsA);
}
void page_close(void) {
  free_seasons();
  free_watched();
  cJSON_Delete(D.meta);
  memset(&D, 0, sizeof D);
}
