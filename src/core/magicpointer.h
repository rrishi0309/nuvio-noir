/* Filter hover intent, never the coordinates of an actual click. Distances are in 1080p layout units. */
#ifndef SB_MAGIC_POINTER_H
#define SB_MAGIC_POINTER_H
#include <string.h>

typedef enum { MAGIC_STEADY, MAGIC_DIRECT, MAGIC_CLICK, MAGIC_OFF } MagicMode;
typedef struct {
  float x, y;
  double since;
  int anchored, waiting;
} MagicMotion;

static inline MagicMode magic_mode(const char *mode) {
  if (!strcmp(mode, "off"))
    return MAGIC_OFF;
  if (!strcmp(mode, "click"))
    return MAGIC_CLICK;
  return !strcmp(mode, "direct") ? MAGIC_DIRECT : MAGIC_STEADY;
}

/* Measure travel from the last accepted point, so a slow deliberate move still crosses the threshold. */
static inline int magic_move(MagicMotion *p, MagicMode mode, float x, float y) {
  if (mode == MAGIC_OFF)
    return 0;
  float dx = x - p->x, dy = y - p->y;
  if (p->anchored && mode != MAGIC_DIRECT && dx * dx + dy * dy < 9 * 9)
    return 0;
  p->anchored = 1;
  p->x = x;
  p->y = y;
  return 1;
}

/* A brief pass over a poster or menu on the way to a different target shouldn't select it. */
static inline int magic_hover(MagicMotion *p, MagicMode mode, int same, double now) {
  if (mode != MAGIC_STEADY)
    return mode == MAGIC_DIRECT;
  if (!same || !p->waiting) {
    p->since = now;
    p->waiting = 1;
    return 0;
  }
  return now - p->since >= .095;
}
#endif
