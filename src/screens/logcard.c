/* Share logs: prepare a local snapshot and show its temporary phone link. */
#include "screens/logcard.h"
#include "screens/confirmcard.h"
#include "core/app.h"
#include "core/applog.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/hit.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/glass.h"
#include "ui/qr.h"
#include "ui/widgets.h"
#include "core/httpd.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static struct {
  int open, started, state;
  double at, doneAt, outAt;
  const char *err;
  char url[600];
} C;
static SGlass glass;
#define CW 1040.0f
#define CH 470.0f
static void close_card(void) {
  if (!C.open)
    return;
  C.open = 0;
  C.outAt = app_now();
}
static int key(int k) {
  if (!C.open) {
    app_overlay = NULL;
    app_key(app_mirror_key(k), 1, 0);
    return 1;
  } /* on its way out: the key is the page's */
  (void)k;
  close_card();
  return 1; /* any key (Back too) closes it */
}
static void tick(float dt) {
  sglass_tick(&glass, dt);
  if (!C.open) {
    if (app_now() - C.outAt >= 0.32 && app_overlay == &logCard)
      app_overlay = NULL;
    return;
  }
  if (!C.started && app_now() - C.at >= 0.6) {
    C.started = 1;
    httpd_logs_revoke();
    applog_share_start();
  } /* the latest lines reach the kept log first */
  if (C.started && !C.state) {
    int st = applog_share_state();
    if (st > 0) {
      C.state = httpd_url("/logs", C.url, sizeof C.url) ? 1 : -1;
      C.err = T("Could not start the phone page. Check your network connection.");
      C.doneAt = app_now();
    } else if (st < 0 || app_now() - C.at > 10) {
      C.state = -1;
      C.err = T("Could not prepare the logs. Try again in a moment.");
    }
  }
}
static void on_click(int a, int b) {
  (void)a;
  (void)b;
  close_card();
}
static float ease_q(float x) {
  return x <= 0 ? 0 : x >= 1 ? 1 : 1 - powf(1 - x, 4);
} /* ~ cubic-bezier(.23,1,.32,1) */
static void draw(void) {
  float op, dy, sc;
  if (C.open) {
    float k = ease_q((float)(app_now() - C.at) / 0.3f);
    op = k;
    dy = 18 * (1 - k);
    sc = 0.97f + 0.03f * k;
  } else {
    float t = (float)(app_now() - C.outAt), k = ease_q(t / 0.22f), o = t / 0.18f;
    o = o > 1 ? 1 : o;
    op = 1 - (o < 0.5f ? 2 * o * o : 1 - powf(-2 * o + 2, 2) / 2);
    dy = 14 * k;
    sc = 1 - 0.03f * k;
  }
  if (op <= 0.001f)
    return;
  if (C.open)
    hit_act(0, 0, SB_W, SB_H, on_click, 0, 0); /* a click anywhere closes it */
  int rtl = app_rtl();
  int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  float x = SB_W / 2 - CW / 2, y = SB_H / 2 - CH / 2, P = 56, QS = 280, cx = SB_W / 2;
  float tx = rtl ? x + CW - P : x + P, tw = CW - 3 * P - QS, qx = rtl ? x + P : x + CW - P - QS,
        qy = y + (CH - QS) / 2 - 10;
  gfx_opacity_push(op);
  gfx_offset_push(0, dy);
  gfx_scale_push(sc, sc, cx, y + CH / 2);
  if (glass.ok && glass.a.v >= 0.999f)
    gfx_shadow_under(x, y + 30, CW, CH, 32, 80, BLACK_A(150), x, y, CW, CH, 32);
  else
    gfx_shadow(x, y + 30, CW, CH, 32, 80, BLACK_A(150));
  sglass_draw(&glass, x, y, CW, CH, 32);
  gfx_ring(x, y, CW, CH, 32, 1, WHITE_A(22));
  float ty = y + P;
  text_draw(T("Share logs"), tx, ty, 40, 700, WHITE_A(255), -0.5f, tw, al);
  ty += text_line_height(40) + 14;
  float plh = 26 * 1.4f;
  const char *msg = C.state > 0 ? T("Scan with your phone on the same Wi-Fi. The link expires in 15 minutes.")
                    : C.state < 0 ? C.err
                                  : T("Preparing your logs…");
  text_draw_wrapped(msg, tx, ty, C.state < 0 ? CW - 2 * P : tw, 4, 26, 400, WHITE_A(220), 0, al, plh);
  if (C.state > 0) {
    float k = ease_q((float)(app_now() - C.doneAt) / 0.3f);
    gfx_opacity_push(k);
    qr_draw(C.url, qx, qy + 10 * (1 - k), QS, 28, 26);
    gfx_opacity_pop();
  } else if (!C.state) { /* the running line */
    float sx = tx - (rtl ? 220 : 0), sy = ty + 40;
    gfx_rrect(sx, sy, 220, 3, 1.5f, WHITE_A(31));
    float ph = (float)(app_now() - C.at) / 1.1f;
    ph -= (int)ph;
    ph = ph < 0.5f ? 2 * ph * ph : 1 - powf(-2 * ph + 2, 2) / 2;
    float lx = sx - 88 + ph * (88 + 220);
    gfx_clip_push(sx, sy, 220, 3);
    gfx_rrect_h(lx, sy, 44, 3, 0, col_alpha(ACC2, 0), ACC2);
    gfx_rrect_h(lx + 44, sy, 44, 3, 0, ACC2, col_alpha(ACC2, 0));
    gfx_clip_pop();
    gfx_rrect(qx, qy, QS, QS, 28, WHITE_A(18));
    gfx_ring(qx, qy, QS, QS, 28, 1, WHITE_A(26));
  }
  key_hint(rtl ? x + CW - P : x + P, y + CH - P + 6, K_OK, T("Close"), WHITE_A(200),
           rtl); /* the way out: the remote's key */
  gfx_scale_pop();
  gfx_offset_pop();
  gfx_opacity_pop();
}
Screen logCard = { NULL, NULL, key, tick, draw, NULL, NULL, NULL };
static void logcard_open(void) {
  C.url[0] = 0;
  C.state = 0;
  C.started = 0;
  C.at = app_now();
  C.open = 1;
  sglass_bake(&glass, SB_W / 2 - CW / 2, SB_H / 2 - CH / 2, CW, CH);
  app_overlay = &logCard;
}
static void on_asked(int yes, void *ud) {
  (void)ud;
  if (yes)
    logcard_open();
}
/* Confirm before enabling the phone page. */
void logcard_show(void) {
  confirm_show(T("Share your logs?"),
               T("Recent logs stay on this device. You can open a scrubbed copy on your home Wi-Fi for 15 minutes."),
               T("Share"), T("Cancel"), on_asked, NULL);
}
