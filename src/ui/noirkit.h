/* Nuvio Noir's widgets (docs/design/SPEC.md): the focus ring and lift, format chips in their three states, pill and
   round buttons, the kicker, the progress bar, and key hints that appear only once this remote has sent that key.
   Everything draws with the tokens (ui/tokens.h) and keeps no per-frame allocation; text goes through the line cache. */
#ifndef SB_NOIRKIT_H
#define SB_NOIRKIT_H
#include "ui/tokens.h"
#include <stddef.h>

/* ---- focus: a 4 px white ring outside the shape, a 1.03 lift with a soft shadow, one glare as it lands ----
   nk_focus_begin before the element's art (its scale, about its centre), nk_focus_end after it (glare, ring, scale
   pops). One state per key (any stable number: nk_key(owner, index)); a key nobody draws for two frames is forgotten.
   Reduce Motion: the ring alone, fading in. a: the whole focus's strength (a row melting away) */
unsigned long long nk_key(const void *owner, int index);
float nk_focus_begin(unsigned long long key, int focused, float x, float y, float w, float h, float r);
void  nk_focus_end(unsigned long long key, float x, float y, float w, float h, float r, float a);
void  nk_ring(float x, float y, float w, float h, float r, float a);   /* the ring alone (no lift) */

/* ---- format chips (section 5.2): exact filled, fallback and unknown outlined with dimmed text ---- */
typedef enum { NK_EXACT, NK_FALLBACK, NK_UNKNOWN } NkChip;
/* a chip's words: "DV 8.1", "TrueHD Atmos → DD 5.1" (fallback: what plays comes from the decision, never a constant),
   "DD+ Atmos ?" (unknown) */
void  nk_chip_label(char *out, size_t cap, const char *what, const char *plays, NkChip st);
float nk_chip_w(const char *label, float h);
float nk_chip(float x, float y, float h, const char *label, NxInk ink, NkChip st, float a); /* returns its width */
float nk_chips_w(const char *const *labels, int n, float h, float gap);                      /* a run of them */

/* ---- buttons: focused = white fill with C_ON_FOCUS words (the only large white on screen) ---- */
float nk_pill_w(float h, float minW, const char *icon, const char *label);
float nk_pill(float x, float y, float h, float minW, const char *icon, const char *label, int focused, float bar, float a); /* bar: a resume bar in its foot (0 none) */
void  nk_round(float x, float y, float d, const char *icon, const char *name, int focused, float a); /* its name under it only while focused */

/* ---- words ---- */
void  nk_upper(const char *s, char *out, size_t cap);   /* the kicker's capitals (made once, when its words change) */
float nk_kicker(const char *upper, float x, float y, float maxW, uint32_t c, int align); /* T_LABEL at +1.2 */

/* ---- progress: a track at 25% and what is played in C_TEXT1 (buffered between, at 45%) ---- */
void  nk_progress(float x, float y, float w, float h, float played, float buffered, float a);

/* ---- key hints: shown only after this remote has sent that key once (kept in the store) ---- */
void  nk_key_seen(int key);
int   nk_key_was_seen(int key);
float nk_key_hint(float x, float y, int key, const char *label, uint32_t col, int alignRight); /* 0 (nothing drawn) until seen */
#endif
