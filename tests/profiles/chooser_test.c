/* "Who's watching?" as a viewer uses it: the arrows go where they point in a right-to-left language too. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/profiles.c"
#pragma GCC diagnostic pop
#include "world.h"
#define X STUB
X(SDL_StartTextInput) X(SDL_StopTextInput) X(app_go) X(app_quit) X(board_invalidate_all) X(board_rebuild)
X(form_touch) X(gfx_alpha_tex) X(gfx_image) X(gfx_layout_h) X(gfx_layout_w) X(gfx_offset_pop) X(gfx_offset_push)
X(gfx_opacity_pop) X(gfx_opacity_push) X(gfx_radial_tex) X(gfx_rect) X(gfx_ring) X(gfx_ring_out) X(gfx_rrect)
X(gfx_rrect_v) X(gfx_scale_pop) X(gfx_scale_push) X(gfx_shadow) X(hit_act) X(hit_add) X(hit_shield) X(icon_draw)
X(img_get_shaped) X(login_back_to_form) X(login_backdrop_draw) X(login_profile_go) X(login_retry_profiles)
X(noir_scrim) X(nudge_start) X(nudge_tick) X(nudge_x) X(nudge_y) X(nv_profile_can_open) X(nv_profile_current)
X(nv_profile_locks_fresh) X(nv_profile_pin_wait) X(nv_profiles_loading) X(nv_pull_profiles) X(prof_add)
X(prof_kept) X(prof_pin_set) X(prof_rename) X(prof_select) X(prof_verify_pin) X(sync_after_switch) X(text_draw)
X(text_draw_wrapped) X(text_line_height) X(text_width) X(touch_pressed)
#undef X

/* the keys of the PIN pad and of the keyboard keep their order in every language: 1 is left of 2 */
static void arrows(int right_to_left) {
  rtl = right_to_left;
  profiles_open_set_pin();
  assert(P.pinMode && P.pad == 0);
  press(K_RIGHT);
  press(K_OK);
  press(K_RIGHT);
  press(K_DOWN);
  press(K_OK);
  press(K_LEFT);
  press(K_OK);
  assert(!strcmp(P.pin, "265"));
  press(K_BACK);
  assert(!P.open);
  profiles_open_add();
  assert(P.addMode && P.osk.open);
  press(K_RIGHT);
  press(K_RIGHT);
  press(K_OK);
  press(K_LEFT);
  press(K_OK);
  assert(!strcmp(P.addName, "32"));
  close_now();
}
int main(void) {
  arrows(0);
  arrows(1);
  puts("The PIN pad and the keyboard follow the arrows in both directions of writing: passed");
  return 0;
}
