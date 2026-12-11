#include "screens/pausescr.h"
#include "ui/text.h"
#include "ui/tokens.h"
#include "core/app.h"

#define PZ_IN  0.6   /* the controls going, the card coming: calm, a held picture */
#define PZ_OUT 0.25  /* a key: out of the way quickly */
#define PZ_X   104.0f
static struct { int on; double at, since; float from; } S;

static float ease(float k) { k = k < 0 ? 0 : k > 1 ? 1 : k; return k * k * (3 - 2 * k); }
float pausescr_alpha(double now) { float k = ease((float)((now - S.at) / (S.on ? PZ_IN : PZ_OUT))); return S.on ? S.from + (1 - S.from) * k : S.from * (1 - k); }
int pausescr_on(void) { return S.on; }
void pausescr_set(int on, double now) {
  if (!on == !S.on) return; S.from = pausescr_alpha(now); S.on = on; S.at = now;
  if (on && S.from <= 0.001f) S.since = now; /* (a fresh showing: the drift starts at its place) */
}
/* 0 1 2 3 4 3 2 1: a walk that never jumps back */
static int tri8(long n) { n %= 8; return n <= 4 ? (int)n : (int)(8 - n); }
void pausescr_draw(const PauseCard *c, double now) {
  float a = pausescr_alpha(now); if (a <= 0.001f) return;
  long st = (long)((now - S.since) / PAUSE_DRIFT_S); if (st < 0) st = 0;
  float dx = (float)((tri8((st + 1) / 2 + 2) - 2) * 2), dy = (float)((tri8(st / 2 + 2) - 2) * 2); /* each step: one axis, 2 px */
  gfx_opacity_push(a);
  gfx_rrect_h(0, 0, 1180, SB_H, 0, BLACK_A(196), BLACK_A(0)); /* the left shade the words sit in */
  gfx_rrect_v(0, SB_H - 440, SB_W, 440, 0, BLACK_A(0), BLACK_A(140));
  gfx_rrect_v(0, 0, SB_W, 200, 0, BLACK_A(120), BLACK_A(0)); /* (and under the clock) */
  gfx_offset_push(dx, dy);
  /* from the bottom up: the story (two lines), the episode line, the logo or the name */
  float y = SB_H - 104, sw = 820;
  if (c->story && *c->story) { int n = text_wrap_count(c->story, sw, 2, T_BODY.px, T_BODY.weight, T_BODY.track); y -= n * T_BODY.lh;
    text_draw_wrapped(c->story, PZ_X, y, sw, 2, T_BODY.px, T_BODY.weight, C_TEXT2, T_BODY.track, ALIGN_LEFT, T_BODY.lh); y -= SP_24; }
  if (c->line && *c->line) { y -= T_META.lh; text_draw(c->line, PZ_X, y, T_META.px, T_META.weight, C_TEXT1, 0, 1000, ALIGN_LEFT); y -= SP_24; }
  if (c->logo && c->lw > 0 && c->lh > 0) { float k = 480 / c->lw; if (140 / c->lh < k) k = 140 / c->lh; if (k > 1) k = 1; float w = c->lw * k, h = c->lh * k;
    gfx_image(c->logo, PZ_X, y - h, w, h, 0, WHITE_A(255), 0, 0, 1, 1); }
  else if (c->name && *c->name) { int n = text_wrap_count(c->name, 1000, 2, T_HERO.px, T_HERO.weight, T_HERO.track); y -= n * T_HERO.lh;
    text_draw_wrapped(c->name, PZ_X, y, 1000, 2, T_HERO.px, T_HERO.weight, C_TEXT1, T_HERO.track, ALIGN_LEFT, T_HERO.lh); }
  /* top right: the pages' clock and when it would end, where the controls keep them */
  app_clock_face_next(); app_clock_draw(SB_W - 64, 46, 1);
  if (c->ends && *c->ends) text_draw(c->ends, SB_W - 64, 46 + text_line_height(38) / 2 + 38 + 14, 20, 600, WHITE_A(178), 1.6f, 0, ALIGN_RIGHT);
  gfx_offset_pop(); gfx_opacity_pop();
}
