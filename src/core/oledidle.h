#ifndef SB_OLEDIDLE_H
#define SB_OLEDIDLE_H

typedef struct {
  double activeAt;
} OledIdle;

typedef struct {
  float shade, dx, dy;
} OledDim;

OledDim oled_idle(OledIdle *idle, double now, double activity, int minutes, int blocked);

#endif
