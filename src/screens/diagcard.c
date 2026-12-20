#include "screens/diagcard.h"
#if SB_WEBOS || SB_PREVIEW
#include "core/app.h"
#include "core/diag.h"
#include "core/hit.h"
#include "core/httpd.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "ui/gfx.h"
#include "ui/glass.h"
#include "ui/qr.h"
#include "ui/text.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static Screen card;
static int choice, left, failed;
static char url[128];
static double nextAddress;

static void choose(int i, int unused) {
  (void)unused;
  if (left && i == 1) {
    app_overlay = NULL;
    return;
  }
  if (!left && i == 0) {
    app_overlay = NULL;
    return;
  }
  failed = !diag_set(left ? 0 : i == 1 ? 2 : 8);
  choice = 0;
  nextAddress = 0;
}
static int key(int k) {
  int count = left ? 2 : 3;
  if (k == K_BACK || k == K_EXIT) {
    app_overlay = NULL;
    if (k == K_EXIT)
      app_quit();
  } else if (k == K_UP)
    choice = (choice + count - 1) % count;
  else if (k == K_DOWN)
    choice = (choice + 1) % count;
  else if (k == K_OK)
    choose(choice, 0);
  return 1;
}
static void tick(float dt) {
  (void)dt;
  int remain = diag_left();
  if (!!remain != !!left)
    choice = 0;
  left = remain;
  if (!left)
    url[0] = 0;
  else if (app_now() >= nextAddress) {
    httpd_diag_url(url, sizeof url);
    nextAddress = app_now() + 1;
  }
}
static void option(float y, int i, const char *label) {
  const float x = 292, w = 420, h = 60;
  int foc = choice == i;
  noir_pill(x, y, w, h, 16, foc, 0);
  text_draw(T(label), x + 24, y + 11, 30, 600, foc ? NOIR_INK : WHITE_A(245), 0, w - 48, ALIGN_LEFT);
  hit_act(x, y, w, h, choose, i, 0);
}
static void draw(void) {
  noir_scrim(0.78f);
  hit_shield(0, 0, SB_W, SB_H);
  float scale = fminf(SB_W / 1920.0f, SB_H / 1080.0f);
  gfx_offset_push((SB_W - 1920 * scale) / 2, (SB_H - 1080 * scale) / 2);
  gfx_scale_push(scale, scale, 0, 0);
  noir_card_frame(NULL, 236, 300, 1448, 480, 32);
  text_draw(T("Remote diagnostics"), 292, 346, 42, 700, WHITE_A(255), 0, 0, ALIGN_LEFT);
  noir_divider(292, 400, 1336, 0.8f);
  if (left) {
    char timeLeft[24];
    snprintf(timeLeft, sizeof timeLeft, "%d:%02d:%02d", left / 3600, left / 60 % 60, left % 60);
    text_draw(T1("Time left: {time}", "time", timeLeft), 292, 414, 28, 600, WHITE_A(225), 0, 1000, ALIGN_LEFT);
    text_draw(url[0] ? url : T("Waiting for the TV’s network address…"), 292, 463, 26, 500, WHITE_A(230),
              0, 1000, ALIGN_LEFT);
    if (url[0])
      qr_draw(url, 1320, 398, 300, 18, 20);
    option(550, 0, "Turn off");
    option(624, 1, "Back");
  } else {
    text_draw(T("Allow the watcher to read playback diagnostics on your home network."), 292, 414, 28, 500,
              WHITE_A(225), 0, 1270, ALIGN_LEFT);
    option(482, 0, "Off");
    option(555, 1, "On for 2 hours");
    option(628, 2, "On for 8 hours");
  }
  if (failed)
    text_draw(T("Could not save or start remote diagnostics."), 292, 714, 24, 500, WHITE_A(225), 0, 970, ALIGN_LEFT);
  gfx_scale_pop();
  gfx_offset_pop();
}
static Screen card = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };

void diagcard_show(void) {
  choice = left = failed = 0;
  nextAddress = 0;
  tick(0);
  app_overlay = &card;
}
#endif
