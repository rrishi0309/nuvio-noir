/* The glass of the side sheets and pop-up cards: the part of the page a sheet covers, drawn once small and soft
   when it opens (the page as it shows there: backdrop, posters, words; a dark neutral tint, a faint accent at the
   edges, a light sheen at the top), then stretched over the sheet by the GPU. One small bake per opening, one textured
   quad per frame: no blur is ever drawn per frame. */
#ifndef SB_GLASS_H
#define SB_GLASS_H
#include "ui/gfx.h"
#include "core/anim.h"
typedef struct {
  GfxTarget t;
  int ok;
  Tween a;
} SGlass;
/* bakes the page region (layout units) the sheet will cover; the glass then fades in over 0.3 s */
void sglass_bake(SGlass *g, float x, float y, float w, float h);
void sglass_tick(SGlass *g, float dt);
/* the sheet's surface: its opaque base and the glass over it, corners rounded by r */
void sglass_draw(const SGlass *g, float x, float y, float w, float h, float r);
void sglass_free(SGlass *g);
/* liquid glass, drawn: a see-through shell (body: its colour, 0 none; k 1 at rest, more when lit), the lit accent one,
   its rim alone, and a moving pill's stretch (0..1, kept in s and last) */
void lglass_shell(float x, float y, float w, float h, float r, uint32_t body, float k);
void lglass_accent(float x, float y, float w, float h, float r, float a);
void lglass_rim(float x, float y, float w, float h, float r, float a0, float a1, int topLeft);
void lglass_light(
    float at); /* the light on the next pieces of glass, along their top: 0 the top-left corner (until set again) */
void lglass_switch(float x, float y, float w, float h, float k, float c,
                   int lit); /* a switch: knob at k, colours turned c, on a lit row */
float lglass_stretch(float *s, float *last, float x, float dt);
/* the bar's liquid glass over a picture `t` (uv of the box's part of it; t 0: the plain shell), its light wandering on
   its own timing (seed), dimmed by `dark` (the page's shading there, 0..1); small: the softer touch of a little pill */
void lglass_soft(float k); /* the next lglass_liquid bends less (k of its usual bend; then back to 1) */
void lglass_liquid(GLuint t, float x, float y, float w, float h, float r, float u0, float v0, float u1, float v1,
                   float k, float dark, int seed, int small);

/* ---- Noir Prism design tokens & shared cinema surfaces ------------------------------------ */
#define NOIR_OBS_TOP RGB(22, 28, 42)
#define NOIR_OBS_MID RGB(15, 19, 30)
#define NOIR_OBS_BASE RGB(10, 13, 21)
#define NOIR_PEARL_TOP RGB(248, 250, 255)
#define NOIR_PEARL_BOT RGB(222, 230, 244)
#define NOIR_INK RGB(10, 14, 23)
#define NOIR_INK_SUB RGBA(10, 14, 23, 184)
#define NOIR_GOLD RGB(245, 197, 24)
#define NOIR_LIVE RGB(56, 217, 138)

static inline void noir_scrim(float a) {
  if (a <= 0.002f)
    return;
  gfx_rect(0, 0, SB_W, SB_H, RGBA(4, 6, 12, (int)(188 * a + 0.5f)));
}

static inline void noir_divider(float x, float y, float w, float a) {
  if (w <= 2.0f || a <= 0.002f)
    return;
  float hw = w * 0.5f;
  uint32_t mid = WHITE_A((int)(62 * a + 0.5f)), edge = WHITE_A(0);
  gfx_rrect_h(x, y, hw, 1.5f, 0, edge, mid);
  gfx_rrect_h(x + hw, y, w - hw, 1.5f, 0, mid, edge);
}

static inline void noir_card_frame(const SGlass *g, float x, float y, float w, float h, float r) {
  if (g && g->ok && g->a.v >= 0.999f && gfx_opacity_now() >= 0.999f)
    gfx_shadow_under(x, y + 26, w, h, r, 76, BLACK_A(170), x, y, w, h, r);
  else
    gfx_shadow(x, y + 26, w, h, r, 76, BLACK_A(170));
  if (g && g->ok) {
    sglass_draw(g, x, y, w, h, r);
  } else {
    gfx_rrect_v(x, y, w, h, r, NOIR_OBS_TOP, NOIR_OBS_BASE);
    gfx_rrect_v(x, y, w, h * 0.38f, r, WHITE_A(14), WHITE_A(0));
    lglass_rim(x, y, w, h, r, 0, 0.30f, 1);
  }
  gfx_ring(x, y, w, h, r, 1.2f, WHITE_A(38));
}

static inline void noir_pill(float x, float y, float w, float h, float r, int focused, int selected) {
  if (focused) {
    gfx_shadow(x, y + 6, w, h, r, 22, BLACK_A(112));
    gfx_rrect_v(x, y, w, h, r, NOIR_PEARL_TOP, NOIR_PEARL_BOT);
    gfx_ring(x, y, w, h, r, 1.5f, WHITE_A(250));
  } else if (selected) {
    extern uint32_t ACC, ACC2;
    gfx_rrect_v(x, y, w, h, r, col_alpha(ACC2 | 0xff000000u, 0.28f), col_alpha(ACC | 0xff000000u, 0.20f));
    gfx_rrect_v(x, y, w, h, r, WHITE_A(18), WHITE_A(0));
    gfx_ring(x, y, w, h, r, 1.5f, col_alpha(ACC2 | 0xff000000u, 0.62f));
  } else {
    gfx_rrect_v(x, y, w, h, r, RGBA(255, 255, 255, 20), RGBA(255, 255, 255, 11));
    gfx_ring(x, y, w, h, r, 1.0f, WHITE_A(28));
  }
}

static inline void noir_cta(float x, float y, float w, float h, float r, int focused, int primary) {
  if (primary && focused) {
    extern uint32_t ACC2;
    lglass_accent(x, y, w, h, r, 1.0f);
    gfx_ring_out(x, y, w, h, r, 3.5f, col_alpha(ACC2 | 0xff000000u, 0.38f));
  } else if (primary) {
    extern uint32_t ACC, ACC2;
    gfx_rrect_v(x, y, w, h, r, col_alpha(ACC2 | 0xff000000u, 0.32f), col_alpha(ACC | 0xff000000u, 0.22f));
    gfx_rrect_v(x, y, w, h, r, WHITE_A(22), WHITE_A(0));
    gfx_ring(x, y, w, h, r, 1.5f, col_alpha(ACC2 | 0xff000000u, 0.68f));
  } else {
    noir_pill(x, y, w, h, r, focused, 0);
  }
}
#endif
