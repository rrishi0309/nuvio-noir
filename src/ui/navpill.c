/* Nuvio Noir's pill and drawer on Home (ui/navpill.h, docs/design/SPEC.md 3.1) */
#include "ui/navpill.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/glass.h"
#include "ui/tokens.h"
#include "ui/motion.h"
#include "ui/sound.h"
#include "core/app.h"
#include "core/anim.h"
#include "core/hit.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/profiles.h"
#include "screens/whos.h"
#include "screens/homeedit.h"
#include "screens/board.h"
#include <math.h>
#include <string.h>

void board_from_bar(void);   /* screens/board.c: the focus into Home's first row */

#define PX 28.0f      /* the pill's and the drawer's corner (mirrored right to left) */
#define PY 32.0f
#define PH 64.0f
#define PFACE 48.0f
#define DW 416.0f     /* the drawer */
#define DH 1016.0f
#define IH 88.0f      /* its items: 88 high, round ends, inset 16 */
#define IIN 16.0f
#define IGAP 8.0f
#define ITOP 24.0f    /* the first item below the drawer's top; the face stands 24 apart from the places */
#define ICON 36.0f
enum { IT_FACE, IT_SEARCH, IT_HOME, IT_DISC, IT_LIB, IT_SET, IT_N };
static const char *const itIcon[IT_N] = { NULL, "nav_search", "nx_home", "nx_disc", "nx_lib", "nav_set" };
static const int itNav[IT_N] = { -1, NAV_SEARCH, NAV_HOME, NAV_DISC, NAV_LIB, NAV_SET };

static struct { Tween pill, dk, hy, fk; int open, sel, fromRow, baking; Nudge pn, dn; SGlass g; } N; /* (fk: the pill's white fill, focused) */

int navpill_on(void) { return SCR == SCR_HOME && board_noir() && !homeedit_on(); }
static int has_face(void) { return profiles_on(); }
static int first_item(void) { return has_face() ? IT_FACE : IT_SEARCH; }
static float dur(float d) { return ui_motion_dur(d); }
static int rtl(void) { return app_rtl(); }
static const char *it_label(int i) { return i == IT_SEARCH ? T("Search") : i == IT_HOME ? T("Home") : i == IT_DISC ? T("Discover") : i == IT_LIB ? T("Library") : T("Settings"); }
static float drawer_x(void) { return rtl() ? SB_W - PX - DW : PX; }
static float item_y(int i) { float y = PY + ITOP; if (has_face()) { if (i == IT_FACE) return y; y += IH + ITOP; } return y + (i - IT_SEARCH) * (IH + IGAP); }
/* the pill: the face, the page's name, a chevron; as wide as its words */
static float pill_w(void) { static float w; static unsigned lg; if (!w || lg != i18n_gen()) { lg = i18n_gen(); w = 8 + PFACE + 16 + text_width(T("Home"), T_META.px, 600, 0) + 12 + 24 + 22; } return w; } /* (measured once a language) */
static float pill_x(void) { return rtl() ? SB_W - PX - pill_w() : PX; }
void navpill_face_slot(float *cx, float *cy, float *d) { *d = PFACE; *cy = PY + PH / 2; *cx = rtl() ? pill_x() + pill_w() - 8 - PFACE / 2 : pill_x() + 8 + PFACE / 2; }
static void face_at(float cx, float cy, float d) {
  if (has_face()) { whos_bar_face(cx, cy, d, 0); return; }
  gfx_circle(cx, cy, d / 2, C_SURF3); icon_draw("nx_user", cx - 13, cy - 13, 26, C_TEXT1); } /* signed out: a plain figure */

/* ---- open and close ---- */
static void hl_to(int i, int snap) { float y = item_y(i); if (snap || ui_reduce_motion()) tween_set(&N.hy, y); /* (Reduce Motion: the white is on the new place at once) */ else tween_to(&N.hy, y, dur(app_key_held() ? M_GLIDE_HELD : M_GLIDE), app_key_held() ? EASE_OUT : EASE_ROW); }
void navpill_open(int fromRow) {
  if (!navpill_on() || N.open) return;
  /* its glass: the page under it, baked once now (its targets were made when Home first showed: no framebuffer made here) */
  N.baking = 1; sglass_bake(&N.g, drawer_x(), PY, DW, DH); N.baking = 0;
  N.open = 1; N.fromRow = fromRow; N.sel = IT_HOME; hl_to(N.sel, 1);
  tween_to(&N.dk, 1, dur(M_SHEET_IN), EASE_STD);
  topNav.active = 1; topNav.idx = NAV_HOME; /* the keys are the drawer's now (the top bar's focus) */
  sound_focus(); }
static void drawer_close(int instant) {
  if (!N.open) return; N.open = 0;
  if (instant) tween_set(&N.dk, 0); else tween_to(&N.dk, 0, dur(M_SHEET_OUT), EASE_STD);
  if (N.fromRow) topNav.active = 0; /* back where it was opened: the row's first card, or the pill */
}
int navpill_back(void) { if (!N.open || !navpill_on()) return 0; drawer_close(0); return 1; }
float navpill_dim(void) { return navpill_on() ? N.dk.v : 0; }
static void activate(int i) {
  if (i == IT_FACE) { drawer_close(1); topNav.active = 0; whos_open(0); return; }
  if (i == IT_HOME) { N.fromRow = 1; drawer_close(0); board_from_bar(); return; } /* the page already shown: into its rows */
  drawer_close(1); topnav_go(itNav[i]); }

/* ---- keys ---- */
int navpill_key(int k) {
  if (N.open) {
    if (k == K_UP || k == K_DOWN) { int d = k == K_DOWN ? 1 : -1, j = N.sel + d;
      if (j < first_item() || j >= IT_N) { nudge_start(&N.dn, k); return 1; }
      N.sel = j; hl_to(j, 0); sound_focus(); return 1; }
    if (k == K_OK) { activate(N.sel); return 1; }
    if (k == K_RIGHT) { drawer_close(0); return 1; }
    if (k == K_LEFT) { nudge_start(&N.dn, k); return 1; }
    return 1; }
  if (k == K_OK) { navpill_open(0); return 1; }
  if (k == K_DOWN) { topNav.active = 0; board_from_bar(); return 1; }
  if (k == K_LEFT || k == K_RIGHT || k == K_UP) nudge_start(&N.pn, k);
  return 1;
}

/* ---- the pointer ---- */
static void pill_focus(int a, int b) { (void)a; (void)b; if (!topNav.active) { topNav.active = 1; topNav.idx = NAV_HOME; } }
static void pill_act(int a, int b) { (void)a; (void)b; pill_focus(0, 0); navpill_open(0); }
static void item_focus(int i, int b) { (void)b; if (N.open && N.sel != i) { N.sel = i; hl_to(i, 0); } }
static void item_act(int i, int b) { (void)b; if (N.open) { N.sel = i; activate(i); } }
static void out_act(int a, int b) { (void)a; (void)b; drawer_close(0); }

void navpill_tick(float dt) {
  if (!navpill_on()) { if (N.open) drawer_close(1); tween_set(&N.pill, 0); tween_set(&N.fk, 0); return; } /* (back on Home later: the pill at rest, never a white frame) */
  { static int made; if (!made && board_home_ready() && app_idle() > 1.0f) made = sglass_prepare(&N.g, DW, DH); } /* Home under Noir, up and resting: the drawer's targets made, one a frame (its first opening makes none) */
  int show = N.open || topNav.active || (board_noir_top() && app_idle() < IDLE_PILL); /* row 1, and a key in the last 8 s (the OLED) */
  if (show != (N.pill.to > 0.5f)) tween_to(&N.pill, show, dur(show ? M_SHEET_IN : M_SHEET_OUT), EASE_STD);
  tween_to(&N.fk, topNav.active && !N.open, dur(M_FOCUS), EASE_SNAP); /* (ticked here, once a frame: the drawer's glass draws the pill again) */
  tween_tick(&N.pill, dt); tween_tick(&N.dk, dt); tween_tick(&N.hy, dt); tween_tick(&N.fk, dt); nudge_tick(&N.pn, dt); nudge_tick(&N.dn, dt); sglass_tick(&N.g, dt);
}

/* ---- drawing ---- */
static void pill_draw(float a) {
  float w = pill_w(), x = pill_x(), y = PY; int f = topNav.active && !N.open; float fk = N.fk.v;
  if (f) gfx_offset_push(nudge_x(&N.pn), nudge_y(&N.pn));
  gfx_opacity_push(a);
  gfx_rrect(x, y, w, PH, PH / 2, RGBA(22, 22, 26, 214)); gfx_ring(x, y, w, PH, PH / 2, 1, C_LINE); /* at rest: a dark pill, a hairline */
  if (fk > 0.004f) gfx_rrect(x, y, w, PH, PH / 2, col_alpha(C_FOCUS, fk)); /* focused: the white fill */
  uint32_t ink = col_mix(C_TEXT1, C_ON_FOCUS, fk); float cx, cy, d; navpill_face_slot(&cx, &cy, &d); face_at(cx, cy, d);
  float ty = y + PH / 2 - text_line_height(T_META.px) / 2.0f, tx = rtl() ? x + w - 8 - PFACE - 16 : x + 8 + PFACE + 16;
  float tw = text_draw(T("Home"), tx, ty, T_META.px, 600, ink, 0, 0, rtl() ? ALIGN_RIGHT : ALIGN_LEFT);
  float chx = rtl() ? tx - tw - 12 - 24 : tx + tw + 12; icon_draw_rot("nx_chev", chx, y + PH / 2 - 12, 24, col_alpha(ink, 0.8f), rtl() ? 180 : 0);
  gfx_opacity_pop();
  if (f) gfx_offset_pop();
  if (a > 0.5f && !N.open) hit_add_nav(x, y, w, PH, pill_focus, pill_act, 0, 0);
}
static void items_draw(float dx, float a) {
  float ix = dx + IIN, iw = DW - 2 * IIN, hy = N.hy.v, ny = nudge_y(&N.dn), hx = nudge_x(&N.dn);
  gfx_opacity_push(a);
  gfx_rrect(ix + hx, hy + ny, iw, IH, IH / 2, C_FOCUS); /* the focus: a white fill gliding between them */
  for (int i = first_item(); i < IT_N; i++) { float y = item_y(i), span = has_face() && (i == IT_FACE || (i == IT_SEARCH && hy < y)) ? IH + ITOP : IH + IGAP, on = fmaxf(0, 1 - fabsf(hy - y) / span); /* (the face to Search: the wider step) */
    uint32_t ink = col_mix(C_TEXT1, C_ON_FOCUS, on), sub = col_mix(C_TEXT2, RGB(70, 70, 76), on);
    if (i == IT_HOME && on < 0.999f) gfx_ring(ix, y, iw, IH, IH / 2, 1, col_alpha(C_LINE, 1 - on)); /* the page shown: a hairline */
    int nd = on > 0.004f && (hx != 0 || ny != 0); if (nd) gfx_offset_push(hx * on, ny * on); /* (a nudge at the end: the words go with the white under them) */
    float lx = rtl() ? ix + iw - 26 - ICON - 20 : ix + 26 + ICON + 20; int al = rtl() ? ALIGN_RIGHT : ALIGN_LEFT;
    if (i == IT_FACE) { const Profile *p = profiles_get(profiles_active()); float fx = rtl() ? ix + iw - 20 - 24 : ix + 20 + 24, ty = y + (IH - T_META.lh - T_CAPTION.lh) / 2;
      whos_bar_face(fx, y + IH / 2, PFACE, 0); lx = rtl() ? ix + iw - 20 - PFACE - 14 : ix + 20 + PFACE + 14; /* (the name on the places' axis, ix + 82) */
      if (!p || !p->name[0]) text_draw(T("Profiles"), lx, y + IH / 2 - text_line_height(T_META.px) / 2.0f, T_META.px, 600, ink, 0, iw - 100, al);
      else { text_draw(p->name, lx, ty + (T_META.lh - text_line_height(T_META.px)) / 2, T_META.px, 600, ink, 0, iw - 100, al); /* the one watching, and what it is for (words already in every language) */
        text_draw(T("Profiles"), lx, ty + T_META.lh + (T_CAPTION.lh - text_line_height(T_CAPTION.px)) / 2, T_CAPTION.px, T_CAPTION.weight, sub, 0, iw - 100, al); } }
    else { float icx = rtl() ? ix + iw - 26 - ICON : ix + 26; icon_draw(itIcon[i], icx, y + (IH - ICON) / 2, ICON, ink);
      text_draw(it_label(i), lx, y + IH / 2 - text_line_height(T_META.px) / 2.0f, T_META.px, 600, ink, 0, iw - 100, al); }
    if (nd) gfx_offset_pop();
    if (a > 0.5f && N.open) hit_add_nav(ix, y, iw, IH, item_focus, item_act, i, 0); }
  gfx_opacity_pop();
}
void navpill_draw(void) {
  float pa = N.pill.v, k = N.dk.v;
  if (pa > 0.004f && k < 0.999f) pill_draw(pa * (1 - k));
  if (k <= 0.004f || N.baking) return; /* (its own glass's picture: the page without it) */
  float dx = drawer_x(), px = pill_x(), pw = pill_w();
  /* it grows out of the pill: from the pill's place to the drawer's, its glass the part of the bake it covers (Reduce
     Motion: it fades in where it stands, SPEC 1.5) */
  int rm = ui_reduce_motion(); float gk = rm ? 1 : k;
  float x = px + (dx - px) * gk, w = pw + (DW - pw) * gk, h = PH + (DH - PH) * gk, r = PH / 2 + (RAD_SHEET - PH / 2) * gk;
  if (N.open) { hit_add_nav(0, 0, SB_W, SB_H, NULL, out_act, 0, 0); hit_add_nav(x, PY, w, h, NULL, NULL, 0, 0); } /* a click beside it closes it; on it, nothing */
  gfx_opacity_push(rm ? k : fminf(1, k * 2.5f));
  gfx_shadow_under(x, PY + 16, w, h, RAD_SHEET, 60, BLACK_A((int)(150 * k)), x, PY, w, h, r); /* (the glass is opaque: none drawn under it) */
  sglass_draw_in(&N.g, dx, PY, DW, DH, x, PY, w, h, r); gfx_ring(x, PY, w, h, r, 1, C_LINE); /* (a hairline all round, as the pill has) */
  gfx_opacity_pop();
  float ia = rm ? k : k < 0.4f ? 0 : (k - 0.4f) / 0.6f; /* its places come in once it has mostly opened */
  if (ia > 0.004f) { gfx_clip_push(x, PY, w, h); items_draw(dx, ia * ia * (3 - 2 * ia)); gfx_clip_pop(); }
}
