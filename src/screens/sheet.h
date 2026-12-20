/* Shared spring and focus plate for side sheets and detail controls. */
#ifndef SB_SHEET_H
#define SB_SHEET_H
#include <math.h>
#include "core/anim.h"
#include "core/app.h"
#include "ui/gfx.h"

static inline float ease_quint(float x) {
  return x <= 0 ? 0 : x >= 1 ? 1 : 1 - powf(1 - x, 5);
}
typedef Tween QT;
static inline void qt_set(QT *q, float v) {
  tween_set(q, v);
}
static inline void qt_to(QT *q, float to, float dur) {
  tween_to(q, to, dur, GLIDE_EASE);
}
static inline void qt_tick(QT *q, float dt) {
  tween_tick(q, dt);
}

/* the accent highlight: appears in place (never glides in from a stale spot), fades in 0.16 s, then glides; OK gives
   it a small press (0.09 s down, back on the curve) */
typedef struct {
  QT x, y, w, h;
  Tween a;
  int shown;
  float pt;
  int pressing;
} FPill;
static inline void fpill_to(FPill *p, float x, float y, float w, float h, float dur) {
  if (!p->shown) {
    qt_set(&p->x, x);
    qt_set(&p->y, y);
    qt_set(&p->w, w);
    qt_set(&p->h, h);
    p->shown = 1;
    tween_to(&p->a, 1, 0.16f, EASE_IN_OUT);
    return;
  }
  qt_to(&p->x, x, dur);
  qt_to(&p->y, y, dur);
  qt_to(&p->w, w, dur);
  qt_to(&p->h, h, dur);
  tween_to(&p->a, 1, 0.16f, EASE_IN_OUT);
}
static inline void fpill_hide(FPill *p) {
  if (p->shown) {
    p->shown = 0;
    tween_to(&p->a, 0, 0.16f, EASE_IN_OUT);
  }
}
static inline void fpill_snap(FPill *p) {
  p->shown = 0;
  tween_set(&p->a, 0);
}
static inline void fpill_press(FPill *p) {
  p->pressing = 1;
  p->pt = 0;
}
static inline void fpill_tick(FPill *p, float dt) {
  qt_tick(&p->x, dt);
  qt_tick(&p->y, dt);
  qt_tick(&p->w, dt);
  qt_tick(&p->h, dt);
  tween_tick(&p->a, dt);
  if (p->pressing) {
    p->pt += dt;
    if (p->pt > 0.25f)
      p->pressing = 0;
  }
}
/* the press as a scale: down to k in 0.09 s, back in 0.16 s */
static inline float fpill_scale(const FPill *p, float k) {
  if (!p->pressing)
    return 1;
  float t = p->pt;
  return t < 0.09f ? 1 - (1 - k) * ease_quint(t / 0.09f) : k + (1 - k) * ease_quint((t - 0.09f) / 0.16f);
}
static inline void fpill_draw(const FPill *p, float radius, float k) {
  if (p->a.v <= 0.001f)
    return;
  float s = fpill_scale(p, k), cx = p->x.v + p->w.v / 2, cy = p->y.v + p->h.v / 2;
  float r = radius < 0 ? p->h.v / 2 : radius;
  gfx_opacity_push(p->a.v);
  if (s != 1)
    gfx_scale_push(s, s, cx, cy);
  gfx_rrect_v(p->x.v, p->y.v, p->w.v, p->h.v, r, col_mix(ACC2 | 0xff000000u, 0xffffffffu, 0.10f), ACC | 0xff000000u);
  gfx_rrect_v(p->x.v, p->y.v, p->w.v, p->h.v * 0.5f, r, WHITE_A(42), WHITE_A(0));
  gfx_ring(p->x.v, p->y.v, p->w.v, p->h.v, r, 1.2f, WHITE_A(82));
  if (s != 1)
    gfx_scale_pop();
  gfx_opacity_pop();
}

/* the accent's soft halo (4 px outside) on the gliding highlight itself, so it never sits on the target while the
   highlight is still on its way there */
static inline void fpill_halo(const FPill *p, float radius, float k, uint32_t color) {
  if (p->a.v <= 0.001f)
    return;
  float s = fpill_scale(p, k), cx = p->x.v + p->w.v / 2, cy = p->y.v + p->h.v / 2;
  gfx_opacity_push(p->a.v);
  if (s != 1)
    gfx_scale_push(s, s, cx, cy);
  gfx_ring_out(p->x.v, p->y.v, p->w.v, p->h.v, radius < 0 ? p->h.v / 2 : radius, 4, color);
  if (s != 1)
    gfx_scale_pop();
  gfx_opacity_pop();
}

/* a ring landing on its place: from 1.05 and 0.3 opacity to rest (the rings of the grids and the faces) */
static inline float ring_pop_k(float x) {
  return ease_quint(x);
}
#endif
