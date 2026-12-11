#include "ui/noirkit.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/store.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/* ---- focus ---- */
#define NK_N 24
#define NK_GLARE 0.5f /* the glare's one pass (seconds, wall clock) */
typedef struct { unsigned long long key; Tween k; double t0; unsigned seen; int on; } NkFocus;
static NkFocus NF[NK_N]; static unsigned nkFrame;
unsigned long long nk_key(const void *owner, int index) { return (unsigned long long)(uintptr_t)owner * 1000003ull + (unsigned)index + 1; }
/* once a frame, from the first focus drawn in it: no hook in the app's tick */
static void nk_tick(void) {
  unsigned f = gfx_frame(); if (f == nkFrame) return; nkFrame = f; float dt = app_dt();
  for (int i = 0; i < NK_N; i++) { NkFocus *e = &NF[i]; if (!e->key) continue;
    if (e->seen + 2 < f || (!e->on && !e->k.on && e->k.v <= 0.0001f)) { e->key = 0; continue; } /* gone, or settled back */
    tween_tick(&e->k, dt); }
}
static NkFocus *nk_find(unsigned long long key, int make) {
  NkFocus *fr = NULL;
  for (int i = 0; i < NK_N; i++) { if (NF[i].key == key) return &NF[i]; if (!NF[i].key && !fr) fr = &NF[i]; }
  if (!make) return NULL;
  if (!fr) { fr = &NF[0]; for (int i = 1; i < NK_N; i++) if (NF[i].k.v < fr->k.v) fr = &NF[i]; } /* full: the most settled */
  memset(fr, 0, sizeof *fr); fr->key = key; return fr;
}
float nk_focus_begin(unsigned long long key, int focused, float x, float y, float w, float h, float r) {
  nk_tick(); NkFocus *e = nk_find(key, focused); float k = 0; int rm = ui_reduce_motion();
  if (e) { e->seen = gfx_frame();
    if (focused && !e->on) { e->on = 1; tween_to(&e->k, 1, rm ? M_FADE_RM : M_FOCUS, rm ? EASE_LINEAR : EASE_SNAP); e->t0 = app_now(); }
    else if (!focused && e->on) { e->on = 0; tween_to(&e->k, 0, rm ? M_FADE_RM : M_FOCUS, rm ? EASE_LINEAR : EASE_SNAP); }
    k = e->k.v; }
  float s = 1 + ui_motion_zoom(NX_LIFT) * k;
  gfx_scale_push(s, s, x + w / 2, y + h / 2);
  if (!rm && k > 0.002f) gfx_shadow_under(x, y + 12, w, h, r, 30, BLACK_A((int)(140 * k)), x, y, w, h, r); /* (the card is opaque: nothing filled under it) */
  return k;
}
void nk_ring(float x, float y, float w, float h, float r, float a) { if (a > 0.003f) gfx_ring_out(x, y, w, h, r, NX_RING_W, col_alpha(C_FOCUS, a)); }
void nk_focus_end(unsigned long long key, float x, float y, float w, float h, float r, float a) {
  NkFocus *e = nk_find(key, 0);
  if (e && e->k.v > 0.002f) { float k = e->k.v * a;
    if (e->on && !ui_reduce_motion()) { float p = (float)((app_now() - e->t0) / NK_GLARE); /* one sweep, then nothing (no resting glare) */
      if (p < 1) { float q = ease_apply(EASE_IN_OUT, p < 0 ? 0 : p); gfx_glare(x, y, w, h, r, -0.2f + 1.4f * q, WHITE_A((int)(NX_GLARE_A * sinf(3.14159f * q) * k))); } }
    nk_ring(x, y, w, h, r, k); }
  gfx_scale_pop();
}

/* ---- chips ---- */
static int chip_px(float h) { int px = (int)(h * 0.55f + 0.5f); return px < 18 ? 18 : px > T_LABEL.px ? T_LABEL.px : px; } /* (nothing under 18) */
void nk_chip_label(char *out, size_t cap, const char *what, const char *plays, NkChip st) {
  if (st == NK_FALLBACK && plays && *plays) snprintf(out, cap, "%s \xe2\x86\x92 %s", what, plays);
  else if (st == NK_UNKNOWN) snprintf(out, cap, "%s ?", what);
  else snprintf(out, cap, "%s", what);
}
float nk_chip_w(const char *label, float h) { return text_width(label, chip_px(h), T_LABEL.weight, 0) + 2 * roundf(h * 0.4f); }
float nk_chip(float x, float y, float h, const char *label, NxInk ink, NkChip st, float a) {
  float w = nk_chip_w(label, h); int px = chip_px(h); if (a <= 0.003f) return w;
  if (st == NK_EXACT) { gfx_rrect(x, y, w, h, RAD_CHIP, col_alpha(ink.fill, a)); gfx_ring(x, y, w, h, RAD_CHIP, 1, col_alpha(ink.line, a)); }
  else gfx_ring(x, y, w, h, RAD_CHIP, 1.5f, col_alpha(ink.line, a)); /* outline only: not a claim */
  uint32_t tc = col_alpha(ink.text, a * (st == NK_EXACT ? 1 : CHIP_DIM));
  text_draw(label, x + w / 2, y + (h - text_line_height(px)) / 2, px, T_LABEL.weight, tc, 0, 0, ALIGN_CENTER);
  return w;
}
float nk_chips_w(const char *const *labels, int n, float h, float gap) { float w = 0; for (int i = 0; i < n; i++) w += nk_chip_w(labels[i], h) + (i ? gap : 0); return w; }

/* ---- buttons ---- */
static int btn_px(float h) { return h >= 72 ? T_META.px : T_LABEL.px; }
float nk_pill_w(float h, float minW, const char *icon, const char *label) {
  float is = h * 0.4f, w = 2 * roundf(h * 0.4f) + (icon ? is + (label && *label ? 12 : 0) : 0) + (label && *label ? text_width(label, btn_px(h), 600, 0) : 0);
  return w < minW ? minW : w; }
float nk_pill(float x, float y, float h, float minW, const char *icon, const char *label, int focused, float bar, float a) {
  float w = nk_pill_w(h, minW, icon, label), r = h / 2, is = h * 0.4f; int px = btn_px(h); if (a <= 0.003f) return w;
  uint32_t fg = focused ? C_ON_FOCUS : C_TEXT1;
  if (focused) gfx_rrect(x, y, w, h, r, col_alpha(C_FOCUS, a));
  else { gfx_rrect(x, y, w, h, r, col_alpha(C_SURF2, a)); gfx_ring(x, y, w, h, r, 1, col_alpha(C_LINE, a)); }
  float cw = (icon ? is + (label && *label ? 12 : 0) : 0) + (label && *label ? text_width(label, px, 600, 0) : 0), cx = x + (w - cw) / 2; /* (icon and words centred together) */
  if (icon) { icon_draw(icon, cx, y + (h - is) / 2, is, col_alpha(fg, a)); cx += is + 12; }
  if (label && *label) text_draw(label, cx, y + (h - text_line_height(px)) / 2, px, 600, col_alpha(fg, a), 0, 0, ALIGN_LEFT);
  if (bar > 0) { float bw = w - 2 * r, p = bar > 1 ? 1 : bar; /* the resume bar in its foot, inside the round ends */
    gfx_rrect(x + r, y + h - 12, bw, 4, 2, col_alpha(focused ? BLACK_A(46) : WHITE_A(46), a)); gfx_rrect(x + r, y + h - 12, bw * p, 4, 2, col_alpha(fg, a)); }
  return w;
}
void nk_round(float x, float y, float d, const char *icon, const char *name, int focused, float a) {
  if (a <= 0.003f) return; float r = d / 2, is = d * 0.4f;
  if (focused) gfx_circle(x + r, y + r, r, col_alpha(C_FOCUS, a));
  else { gfx_circle(x + r, y + r, r, col_alpha(C_SURF2, a)); gfx_ring(x, y, d, d, r, 1, col_alpha(C_LINE, a)); }
  if (icon) icon_draw(icon, x + r - is / 2, y + r - is / 2, is, col_alpha(focused ? C_ON_FOCUS : C_TEXT1, a));
  if (focused && name && *name) text_draw(name, x + r, y + d + 12, T_CAPTION.px, T_CAPTION.weight, col_alpha(C_TEXT1, a), 0, 0, ALIGN_CENTER);
}

/* ---- words ---- */
void nk_upper(const char *s, char *out, size_t cap) { snprintf(out, cap, "%s", s ? s : ""); text_upper(out, cap); }
float nk_kicker(const char *upper, float x, float y, float maxW, uint32_t c, int align) {
  if (!upper || !*upper) return 0; return text_draw(upper, x, y, T_LABEL.px, T_LABEL.weight, c, 1.2f, maxW, align); }

/* ---- progress ---- */
void nk_progress(float x, float y, float w, float h, float played, float buffered, float a) {
  if (a <= 0.003f || w <= 0) return; float r = h / 2; played = clampf(played, 0, 1); buffered = clampf(buffered, played, 1);
  gfx_rrect(x, y, w, h, r, col_alpha(WHITE_A(64), a));
  if (buffered > played) gfx_rrect(x, y, w * buffered, h, r, col_alpha(WHITE_A(115), a));
  if (played > 0) gfx_rrect(x, y, fmaxf(w * played, h), h, r, col_alpha(C_TEXT1, a));
}

/* ---- key hints ---- */
static unsigned long long seenMask; static int seenRead; /* (64 bits: the number keys and the mic, slice G1, fit; the saved hex reads the same) */
static unsigned long long key_bit(int key) { return key > 0 && key < 64 ? 1ull << key : 0; }
static void seen_load(void) { if (seenRead) return; seenRead = 1; seenMask = strtoull(store_get("nkKeysSeen", "0"), NULL, 16); }
void nk_key_seen(int key) {
  unsigned long long b = key_bit(key); if (!b || key == K_CHAR || key == K_CURSOR_SHOW || key == K_CURSOR_HIDE) return;
  seen_load(); if (seenMask & b) return; seenMask |= b; char v[24]; snprintf(v, sizeof v, "%llx", seenMask); store_set("nkKeysSeen", v); }
int nk_key_was_seen(int key) { seen_load(); return (seenMask & key_bit(key)) != 0; }
float nk_key_hint(float x, float y, int key, const char *label, uint32_t col, int alignRight) { return nk_key_was_seen(key) ? key_hint(x, y, key, label, col, alignRight) : 0; }
