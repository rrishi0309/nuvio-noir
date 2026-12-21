/* Sign in with the remote: the account switch and the keyboard follow the arrows, in a right-to-left language too. */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "../../src/screens/login.c"
#pragma GCC diagnostic pop
#define SCREEN_KEY key
#include "world.h"
#define X STUB
X(SDL_StartTextInput) X(SDL_StopTextInput) X(acct_is_nuvio) X(acct_restore_kept) X(app_go) X(app_quit)
X(app_scroll_hold) X(board_invalidate_all) X(form_touch) X(gfx_layout_h) X(gfx_layout_w) X(gfx_offset_pop)
X(gfx_offset_push) X(gfx_opacity_pop) X(gfx_opacity_push) X(gfx_ring) X(gfx_rrect_v) X(gfx_shadow) X(hit_add)
X(icon_draw) X(net_account) X(net_cancel) X(net_json) X(nudge_start) X(nudge_tick) X(nudge_x) X(nudge_y)
X(nv_login_cancel) X(nv_login_email) X(nv_logout) X(nv_profile_can_open) X(nv_profile_count) X(nv_profile_current)
X(nv_profile_get) X(nv_profile_locks_fresh) X(nv_pull_profiles) X(nv_qr_code) X(nv_qr_link) X(nv_qr_poll)
X(nv_qr_poll_s) X(nv_qr_start) X(nv_signed_in) X(plat_text_input) X(prof_kept) X(prof_select) X(profiles_at_start)
X(profiles_gate_start) X(profiles_is_open) X(profiles_open) X(profiles_switch) X(sb_auth_key) X(sb_finish_login)
X(sb_login) X(sb_pull_library) X(sb_sync_addons) X(splash_start) X(sync_after_switch) X(text_draw)
X(text_line_height) X(text_width) X(toast)
/* GCC's sanitizer keeps the entire loginScreen callback table, including drawing. */
X(gfx_clip_pop) X(gfx_clip_push) X(gfx_image) X(gfx_rect) X(gfx_rrect) X(gfx_rrect_h) X(gfx_scale_pop)
X(gfx_scale_push) X(hit_act) X(img_cover_uv) X(img_get) X(lglass_rim) X(plat_open_url) X(qr_draw)
X(splash_art_uri) X(splash_wordmark_draw) X(splash_wordmark_width) X(text_draw_wrapped) X(touch_pressed)
X(version_footer)
#undef X

/* Exercise the real editor without starting SDL or touching the system clipboard. */
char *SDL_GetClipboardText(void) { assert(0); return NULL; }
int SDL_SetClipboardText(const char *s) { (void)s; assert(0); return -1; }
char *SDL_strdup(const char *s) { return strdup(s); }
void SDL_free(void *p) { free(p); }

int nv_configured(void) {
  return 1;
}
static void arrows(int right_to_left) {
  rtl = right_to_left;
  memset(&L, 0, sizeof L);
  L.zone = 3;
  L.svc = 1;
  L.qrOk = 1;
  press(K_RIGHT); /* Nuvio | Stremio: the same order in every language */
  assert(L.svc == 0);
  L.qrOk = 1;
  press(K_LEFT);
  assert(L.svc == 1);
  L.zone = 0;
  press(K_OK);
  assert(L.editing && L.osk.open);
  press(K_RIGHT);
  press(K_OK);
  press(K_RIGHT);
  press(K_RIGHT);
  press(K_OK);
  press(K_LEFT);
  press(K_OK);
  assert(!strcmp(L.email, "243"));
  /* Switch from the on-screen keys to a text event, then erase one UTF-8 character. */
  text("あ");
  assert(!strcmp(L.email, "243あ"));
  text("\b");
  assert(!strcmp(L.email, "243"));
}
int main(void) {
  arrows(0);
  arrows(1);
  puts("Signing in follows the arrows in both directions of writing: passed");
  return 0;
}
