/* The pause screen (Noir, docs/design/SPEC.md 3.8): paused IDLE_PAUSE seconds without a key, the controls give way
   to a quiet card over the still picture: a left shade, the logo at the bottom left (480x140 at most, else the name),
   the episode line and two lines of the story; the clock and when it would end at the top right. The whole group
   moves 2 px every PAUSE_DRIFT_S, one axis at a time within 4 px of its place (against burn-in, so Reduce Motion
   keeps it). Drawing and its own fade only: the player says when it shows and hands it the words; Origin's
   screensaver comes over it at its own delay. */
#ifndef SB_PAUSESCR_H
#define SB_PAUSESCR_H
#include "ui/gfx.h"
typedef struct { GLuint logo; float lw, lh; const char *name, *line, *story, *ends; } PauseCard;
void  pausescr_set(int on, double now);   /* shown or not: it fades in (and starts its drift) or out */
int   pausescr_on(void);                  /* asked to show (a key wakes it) */
float pausescr_alpha(double now);         /* its opacity now (0: nothing to draw) */
void  pausescr_draw(const PauseCard *c, double now);
#endif
