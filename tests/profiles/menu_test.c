/* The profile menu: what OK does is the row the light is on, also when the account's profiles change under it. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/profpanel.c"
#pragma GCC diagnostic pop
#include "world.h"
#define X STUB
X(app_color_key) X(app_profile_pic) X(gfx_circle) X(gfx_clip_pop) X(gfx_clip_push) X(gfx_layout_h) X(gfx_layout_w)
X(gfx_offset_pop) X(gfx_offset_push) X(gfx_opacity_pop) X(gfx_opacity_push) X(gfx_ring) X(gfx_rrect)
X(gfx_rrect_h) X(gfx_rrect_v) X(gfx_shadow) X(hit_act) X(hit_add) X(icon_draw) X(lglass_rim) X(logcard_show)
X(nudge_start) X(nudge_tick) X(nudge_x) X(nudge_y) X(profile_avatar_draw_r) X(profiles_is_open) X(profiles_open)
X(profiles_open_pin) X(sb_user_email) X(text_draw) X(text_line_height) X(text_width) X(topnav_focus)
X(topnav_leave) X(update_avail) X(update_open)
#undef X

static int quits, settings, switched;
void app_quit(void) {
  quits++;
}
void app_open_settings(void) {
  settings++;
}
void profiles_switch(int i) {
  switched = i + 1;
}
int sb_signed_in(void) {
  return 1;
}
static void open_on(int idx) {
  app_overlay = NULL;
  assert(profpanel_open());
  for (int i = 0; i < idx; i++)
    press(K_DOWN);
  assert(PP.idx == idx);
}
int main(void) {
  profiles = 4; /* rows: four profiles, Settings, Share logs, Exit */
  open_on(4);
  profiles = 5; /* one more, made on the phone */
  ov.tick(.016f);
  press(K_OK);
  assert(settings == 1 && !switched && !quits);
  profiles = 4;
  open_on(5);
  profiles = 1; /* removed on the phone: Share logs is still Share logs, never Exit */
  ov.tick(.016f);
  press(K_OK);
  assert(settings == 1 && !quits && !app_overlay);
  profiles = 4;
  open_on(3);
  profiles = 2; /* the last profile's row is gone: the nearest one left */
  ov.tick(.016f);
  assert(PP.idx == 1);
  puts("The profile menu keeps its row when the profiles change: passed");
  return 0;
}
