/* development: SB_NOIRDEMO=1 draws Nuvio Noir's test page over everything (tools/shot.sh shoots it): tabular figures
   beside proportional ones (A2) and every noirkit widget (A3). */
#include "ui/noirkit.h"
#include "ui/text.h"
#include "core/app.h"
#include "core/keys.h"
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
static void label(const char *s, float x, float y) { text_draw(s, x, y, T_CAPTION.px, T_CAPTION.weight, C_TEXT3, 0, 0, ALIGN_LEFT); }
void noirdemo_draw(void) {
  if (!noirdemo_on()) return;
  gfx_rect(0, 0, SB_W, SB_H, C_PAGE);
  text_draw("Noir test page", NX_GUTTER, 48, T_H1.px, T_H1.weight, C_TEXT1, 0, 0, ALIGN_LEFT);
  label("A2 tabular figures: right column tnum, left proportional", NX_GUTTER, 104);
  num_col(NX_GUTTER + 280, 150, 0, "PROPORTIONAL");
  num_col(NX_GUTTER + 560, 150, 1, "TABULAR");
  /* A3: focus ring and lift on two posters (one focused), a 16:9 card */
  float X = 820, Y = 150; label("A3 focus: ring + 1.03 lift + one glare (left), at rest (right)", X, 104);
  for (int i = 0; i < 2; i++) { float x = X + i * (NX_POSTER_W + NX_GAP); unsigned long long k = nk_key(noirdemo_draw, i);
    nk_focus_begin(k, i == 0, x, Y, NX_POSTER_W, NX_POSTER_H, RAD_CARD);
    gfx_rrect_v(x, Y, NX_POSTER_W, NX_POSTER_H, RAD_CARD, RGB(60, 70, 96), RGB(24, 22, 30));
    text_draw(i ? "Poster" : "Focused", x + 20, Y + NX_POSTER_H - 50, T_META.px, 700, C_TEXT1, 0, 0, ALIGN_LEFT);
    nk_focus_end(k, x, Y, NX_POSTER_W, NX_POSTER_H, RAD_CARD, 1); }
  { float x = X + 2 * (NX_POSTER_W + NX_GAP); gfx_rrect_v(x, Y, NX_WIDE_W, NX_WIDE_H, RAD_CARD, RGB(80, 52, 40), RGB(20, 18, 22));
    gfx_rrect_v(x, Y + NX_WIDE_H * 0.45f, NX_WIDE_W, NX_WIDE_H * 0.55f, RAD_CARD, BLACK_A(0), BLACK_A(200));
    text_draw("Continue Watching", x + 20, Y + NX_WIDE_H - 84, T_META.px, 700, C_TEXT1, 0, NX_WIDE_W - 40, ALIGN_LEFT);
    text_draw("S2 E4 \xc2\xb7 23m left", x + 20, Y + NX_WIDE_H - 52, T_CAPTION.px, T_CAPTION.weight | TEXT_TNUM, C_TEXT2, 0, 0, ALIGN_LEFT);
    nk_progress(x + 12, Y + NX_WIDE_H - 16, NX_WIDE_W - 24, 4, 0.62f, 0, 1);
    nk_ring(x, Y, NX_WIDE_W, NX_WIDE_H, RAD_CARD, 1); label("ring only (Reduce Motion)", x, Y + NX_WIDE_H + 14); }
  /* chips: exact, fallback, unknown, warn */
  float cy = 560; label("A3 chips: exact (filled), fallback and unknown (outline, text at 70%), warn", X, cy - 40);
  { char b[96]; float x = X; float h = 40;
    x += nk_chip(x, cy, h, "4K", INK_NEUTRAL, NK_EXACT, 1) + 12;
    x += nk_chip(x, cy, h, "DV 8.1", INK_DV, NK_EXACT, 1) + 12;
    x += nk_chip(x, cy, h, "DD+ Atmos 5.1", INK_ATMOS, NK_EXACT, 1) + 12;
    x += nk_chip(x, cy, h, "Instant", INK_INSTANT, NK_EXACT, 1) + 12;
    x = X; cy += 56;
    nk_chip_label(b, sizeof b, "TrueHD Atmos", "DD 5.1", NK_FALLBACK); x += nk_chip(x, cy, h, b, INK_ATMOS, NK_FALLBACK, 1) + 12;
    nk_chip_label(b, sizeof b, "DV 7", "8.1", NK_FALLBACK); x += nk_chip(x, cy, h, b, INK_DV, NK_FALLBACK, 1) + 12;
    nk_chip_label(b, sizeof b, "DD+ Atmos", NULL, NK_UNKNOWN); x += nk_chip(x, cy, h, b, INK_ATMOS, NK_UNKNOWN, 1) + 12;
    x = X; cy += 56;
    x += nk_chip(x, cy, h, "HDR10", INK_HDR, NK_EXACT, 1) + 12;
    x += nk_chip(x, cy, h, "English", INK_LANG, NK_EXACT, 1) + 12;
    nk_chip_label(b, sizeof b, "DTS-HD MA", "DD 5.1", NK_FALLBACK); x += nk_chip(x, cy, h, b, INK_AUDIO, NK_FALLBACK, 1) + 12;
    x += nk_chip(x, cy, h, "Won't play here", INK_WARN, NK_EXACT, 1) + 12; }
  /* buttons */
  float by = 800; label("A3 buttons: Play pill (focused, resume bar), Sources pill, round 80 (focused shows its name)", X, by - 40);
  { float x = X; x += nk_pill(x, by, 80, 320, "play", "Resume S2 E4", 1, 0.4f, 1) + 16;
    x += nk_pill(x, by, 80, 0, NULL, "Sources (42)", 0, 0, 1) + 16;
    nk_round(x, by, 80, "trailer", "Trailer", 0, 1); x += 96; nk_round(x, by, 80, "plus", "My List", 1, 1); x += 96; nk_round(x, by, 80, "star", "Rate", 0, 1); }
  /* kicker, progress, key hints */
  { static char up[96]; if (!up[0]) nk_upper("Because you watched Arrival", up, sizeof up);
    label("A3 kicker, progress (played / buffered), key hints", NX_GUTTER, 700);
    nk_kicker(up, NX_GUTTER, 740, 640, C_TEXT1, ALIGN_LEFT);
    nk_progress(NX_GUTTER, 790, 600, 6, 0.38f, 0.6f, 1);
    nk_key_seen(K_YELLOW); /* (the demo's remote has sent Yellow; Blue never: its hint stays away) */
    float w = nk_key_hint(NX_GUTTER, 850, K_YELLOW, "Sort", C_TEXT2, 0); w += nk_key_hint(NX_GUTTER + w + 24, 850, K_BLUE, "Instant only", C_TEXT2, 0);
    label(nk_key_was_seen(K_BLUE) ? "(Blue seen)" : "(Blue not seen yet: no hint)", NX_GUTTER + w + 32, 838); }
}
