#include "screens/tvreport.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/httpd.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/tvprobe.h"
#include "ui/gfx.h"
#include "ui/qr.h"
#include "ui/text.h"
#include "ui/widgets.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { ROWS = 25, COLS = 52 };
typedef struct {
  const char *start;
  int len;
} Line;
static Screen reportScreen;
static struct {
  char *report;
  Line *lines;
  int count, top, busy, phoneUnavailable;
  unsigned revision;
  char url[256];
} R;

/* Split the technical text into screen rows without dropping long config values or extension lists. */
static void layout_lines(void) {
  int cap = 0;
  const char *p = R.report;
  for (R.count = 0; *p;) {
    if (R.count == cap) {
      cap = cap ? 2 * cap : 128;
      Line *v = realloc(R.lines, (size_t)cap * sizeof *v);
      if (!v)
        break;
      R.lines = v;
    }
    const char *q = p, *space = NULL;
    for (int col = 0; col < COLS && *q && *q != '\n'; col++) {
      if (*q == ' ' && col > COLS / 2)
        space = q;
      do {
        q++;
      } while (((unsigned char)*q & 0xc0) == 0x80);
    }
    if (space && *q && *q != '\n')
      q = space;
    R.lines[R.count++] = (Line){ p, (int)(q - p) };
    p = q + (*q == '\n' || *q == ' ');
  }
}
static void scroll(int delta) {
  R.top += delta;
  if (R.top > R.count - ROWS)
    R.top = R.count - ROWS;
  if (R.top < 0)
    R.top = 0;
}
static void tick(float dt) {
  (void)dt;
  char *s = tvprobe_read(&R.revision, &R.busy);
  if (s) {
    free(R.report);
    free(R.lines);
    R.lines = NULL;
    R.report = s;
    layout_lines();
    scroll(0);
  }
}
static int key(int k) {
  switch (k) {
  case K_BACK:
  case K_EXIT:
    free(R.report);
    free(R.lines);
    memset(&R, 0, sizeof R);
    app_overlay = NULL;
    if (k == K_EXIT)
      app_quit();
    return 1;
  case K_UP:
    scroll(-1);
    break;
  case K_DOWN:
    scroll(1);
    break;
  case K_CH_UP:
    scroll(-ROWS);
    break;
  case K_CH_DOWN:
    scroll(ROWS);
    break;
  case K_OK:
    tvprobe_refresh();
    break;
  case K_RIGHT:
    R.phoneUnavailable = !httpd_url("/tvprobe", R.url, sizeof R.url);
    break;
  }
  return 1;
}
static void click(int k, int unused) {
  (void)unused;
  key(k);
}

static void control(float x, int k, const char *label) {
  key_hint(x, 988, app_mirror_key(k), T(label), WHITE_A(220), 0);
  hit_act(x, 958, 235, 60, click, k, 0);
}
static void draw(void) {
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(200));
  hit_shield(0, 0, SB_W, SB_H);
  float scale = fminf(SB_W / 1920.0f, SB_H / 1080.0f);
  gfx_offset_push((SB_W - 1920 * scale) / 2, (SB_H - 1080 * scale) / 2);
  gfx_scale_push(scale, scale, 0, 0);
  gfx_rrect(78, 58, 1764, 976, 32, RGB(16, 15, 24));
  text_draw(T("This TV"), 132, 92, 47, 800, WHITE_A(255), 0, 0, ALIGN_LEFT);
  gfx_rect(132, 160, 1656, 1, WHITE_A(38));
  if (R.report) {
    for (int i = R.top; i < R.count && i < R.top + ROWS; i++) {
      Line l = R.lines[i];
      char s[COLS * 4 + 1];
      if (!l.len)
        continue;
      int n = l.len < (int)sizeof s - 1 ? l.len : (int)sizeof s - 1;
      memcpy(s, l.start, (size_t)n);
      s[n] = 0;
      int heading = s[0] == '[';
      text_draw(s, 132, 185 + (i - R.top) * 29, 23, heading ? 700 : 500, heading ? ACC2 : WHITE_A(225), 0, 1240,
                ALIGN_LEFT);
    }
  } else {
    text_draw(T(R.busy ? "Measuring this TV…" : "The report is unavailable. Press OK to try again."), 132, 185, 26, 600,
              WHITE_A(225), 0, 1240, ALIGN_LEFT);
  }
  if (R.count > ROWS) {
    float h = 725.0f * ROWS / R.count;
    if (h < 18)
      h = 18;
    gfx_rrect(1405, 185, 5, 725, 2.5f, WHITE_A(35));
    gfx_rrect(1405, 185 + (725 - h) * R.top / (R.count - ROWS), 5, h, 2.5f, ACC2);
  }
  if (R.url[0]) {
    qr_draw(R.url, 1482, 202, 280, 18, 20);
    text_draw_wrapped(T("Scan with a phone on the same network to copy the report."), 1622, 511, 280, 4, 24, 500,
                      WHITE_A(225), 0, ALIGN_CENTER, 31);
  } else if (R.phoneUnavailable) {
    text_draw_wrapped(T("The phone page is unavailable. Check the TV’s network connection and try again."), 1622, 202,
                      280, 5, 24, 500, WHITE_A(225), 0, ALIGN_CENTER, 31);
  }
  gfx_rect(132, 941, 1656, 1, WHITE_A(38));
  key_hint(132, 988, K_UP, "", WHITE_A(220), 0);
  key_hint(184, 988, K_DOWN, T("Scroll"), WHITE_A(220), 0);
  hit_act(132, 958, 48, 60, click, K_UP, 0);
  hit_act(184, 958, 160, 60, click, K_DOWN, 0);
  control(380, K_OK, R.report && R.busy ? "Refreshing…" : "Refresh");
  control(658, K_RIGHT, "Copy to phone");
  control(965, K_BACK, "Back");
  gfx_scale_pop();
  gfx_offset_pop();
}
static Screen reportScreen = { .key = key, .tick = tick, .draw = draw, .instantClose = 1 };

void tvreport_show(void) {
  app_overlay = &reportScreen;
  tick(0);
}
