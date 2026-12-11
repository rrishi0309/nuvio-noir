#include "core/oledidle.h"
#include <math.h>

OledDim oled_idle(OledIdle *idle, double now, double activity, int minutes, int blocked) {
  if (blocked || minutes <= 0)
    idle->activeAt = now;
  else if (activity > idle->activeAt)
    idle->activeAt = activity;
  double t = now - idle->activeAt - minutes * 60.0;
  if (blocked || minutes <= 0 || t <= 0)
    return (OledDim){ 0 };
  float fade = (float)fmin(t / 2.0, 1);
  return (OledDim){ .shade = 0.62f * fade, .dx = 6 * fade * (float)sin(t / 13),
                   .dy = 5 * fade * (float)sin(t / 19) };
}
