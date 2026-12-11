/* The player's format strip under Noir (docs/design/SPEC.md 3.8, 5.5): picture, sound and frame as chips 40 high,
   then the file's Mb/s. Drawing only: the words and their states come from fmtfacts_now() (core/fmtfacts.c). The
   labels are made once when the facts change (signalhud_set); a frame only draws them. */
#ifndef SB_SIGNALHUD_H
#define SB_SIGNALHUD_H
#include "core/fmtfacts.h"
#include <stddef.h>
#define HUD_H 40.0f
typedef struct { char label[3][80]; FmtInk ink[3]; FmtChipState st[3]; int n; char rate[24]; } SignalHud;
int   signalhud_set(SignalHud *h, const FmtNowFacts *f);   /* 1 when what it shows changed */
float signalhud_draw(const SignalHud *h, float x, float y, float a); /* the strip's width (0: nothing to show) */
void  signalhud_words(const char *in, char *out, size_t cap); /* "DV > HDR10" as shown: "DV → HDR10" (the trays, the Info sheet) */
#endif
