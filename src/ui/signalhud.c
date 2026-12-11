#include "ui/signalhud.h"
#include "ui/noirkit.h"
#include "ui/text.h"
#include "ui/gfx.h"
#include <stdio.h>
#include <string.h>

static NxInk ink_of(FmtInk k) { return k == FMT_INK_DV ? INK_DV : k == FMT_INK_HDR ? INK_HDR : k == FMT_INK_ATMOS ? INK_ATMOS : k == FMT_INK_AUDIO ? INK_AUDIO : INK_NEUTRAL; }
static NkChip st_of(FmtChipState s) { return s == FMT_EXACT ? NK_EXACT : s == FMT_FALLBACK ? NK_FALLBACK : NK_UNKNOWN; }
/* fmtfacts' "DV > HDR10" in the words shown, with the chips' arrow */
void signalhud_words(const char *in, char *out, size_t cap) {
  size_t o = 0; for (const char *p = in; *p && o + 4 < cap; ) { if (!strncmp(p, " > ", 3)) { o += (size_t)snprintf(out + o, cap - o, " \xe2\x86\x92 "); p += 3; } else out[o++] = *p++; }
  out[o] = 0; }
int signalhud_set(SignalHud *h, const FmtNowFacts *f) {
  SignalHud n; memset(&n, 0, sizeof n); const FmtNowChip *c[3] = { &f->picture, &f->sound, &f->frame };
  for (int i = 0; i < 3; i++) if (c[i]->chip.text[0]) { signalhud_words(c[i]->chip.text, n.label[n.n], sizeof n.label[0]); n.ink[n.n] = c[i]->ink; n.st[n.n] = c[i]->chip.state; n.n++; }
  snprintf(n.rate, sizeof n.rate, "%s", f->rate);
  if (!memcmp(&n, h, sizeof n)) return 0; *h = n; return 1;
}
float signalhud_draw(const SignalHud *h, float x, float y, float a) {
  if (!h->n && !h->rate[0]) return 0; float cx = x;
  for (int i = 0; i < h->n; i++) { NkChip st = st_of(h->st[i]); /* over video an outline chip gets a dark ground, never its ink (still not a claim) */
    if (st != NK_EXACT) gfx_rrect(cx, y, nk_chip_w(h->label[i], HUD_H), HUD_H, RAD_CHIP, col_alpha(C_PANEL_VID, 0.8f * a));
    cx += nk_chip(cx, y, HUD_H, h->label[i], ink_of(h->ink[i]), st, a) + SP_12; }
  if (h->rate[0]) cx += text_draw(h->rate, cx + SP_4, y + (HUD_H - text_line_height(T_LABEL.px)) / 2, T_LABEL.px, T_LABEL.weight, col_alpha(C_TEXT2, a), 0, 0, ALIGN_LEFT) + SP_4;
  else cx -= SP_12;
  return cx - x;
}
