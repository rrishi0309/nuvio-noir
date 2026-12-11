/* development: SB_NOIRDEMO=1 draws Nuvio Noir's test page over everything (tools/shot.sh shoots it). Tabular figures
   beside proportional ones: the same numbers in two right-aligned columns, and one clock ticking in each. */
#include "ui/tokens.h"
#include "ui/text.h"
#include "core/app.h"
#include <stdio.h>
#include <stdlib.h>

int noirdemo_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("SB_NOIRDEMO"); on = e && *e && *e != '0'; } return on; }
static void num_col(float right, float y, int tnum, const char *head) {
  static const char *const N[] = { "1:11:11", "0:48:00", "10:09:58", "18.4 GB", "111.1 GB", "7.0 GB", "24 Mb/s", "8 Mb/s", "312 Mb/s" };
  text_draw(head, right, y, T_LABEL.px, T_LABEL.weight, C_TEXT3, 1.2f, 0, ALIGN_RIGHT); y += 48;
  for (int i = 0; i < 9; i++, y += T_META.lh) text_draw(N[i], right, y, T_META.px, T_META.weight | (tnum ? TEXT_TNUM : 0), C_TEXT1, 0, 0, ALIGN_RIGHT);
  /* a clock ticking a tenth at a time: its digits change in place */
  double t = app_now(); int s = (int)t, d = (int)((t - s) * 10); char b[32]; snprintf(b, sizeof b, "%d:%02d:%02d.%d", s / 3600, s / 60 % 60, s % 60, d);
  text_draw(b, right, y + 24, T_H1.px, T_H1.weight | (tnum ? TEXT_TNUM : 0), C_FOCUS, 0, 0, ALIGN_RIGHT);
}
void noirdemo_draw(void) {
  if (!noirdemo_on()) return;
  gfx_rect(0, 0, SB_W, SB_H, C_PAGE);
  text_draw("Noir test page", NX_GUTTER, 64, T_H1.px, T_H1.weight, C_TEXT1, 0, 0, ALIGN_LEFT);
  text_draw("Tabular figures (A2): right column tnum, left proportional", NX_GUTTER, 120, T_CAPTION.px, T_CAPTION.weight, C_TEXT2, 0, 0, ALIGN_LEFT);
  num_col(NX_GUTTER + 300, 180, 0, "PROPORTIONAL");
  num_col(NX_GUTTER + 640, 180, 1, "TABULAR");
}
