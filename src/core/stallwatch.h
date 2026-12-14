/* Early rebuffering on a converted stream. The caller supplies a monotonic clock and excludes startup, seeks and
   pauses. A single slow request, or network trouble late in the film, shouldn't change the playback route. */
#ifndef SB_STALLWATCH_H
#define SB_STALLWATCH_H

#define SW_WATCH_S 300.0
#define SW_MIN_WATCH_S 30.0
#define SW_MIN_BUF_S 10.0
#define SW_FRACTION 0.2
#define SW_MAX_STEP_S 1.0

typedef struct {
  double last, bufS, playS;
  int active, wasBuffering, nStalls, done;
} StallWatch;

static inline void sw_reset(StallWatch *w) {
  *w = (StallWatch){ 0 };
}

/* Sample once per frame. After an interruption, wait for playback before counting a new buffering spell. */
static inline int sw_tick(StallWatch *w, double now, int buffering, int excused) {
  if (w->done)
    return 0;
  double dt = now - w->last;
  w->last = now;
  if (excused || !w->active || dt < 0) {
    w->active = !excused && !buffering;
    w->wasBuffering = 0;
    return 0;
  }
  if (dt > SW_MAX_STEP_S)
    dt = SW_MAX_STEP_S;
  double left = SW_WATCH_S - w->playS - w->bufS;
  if (dt > left)
    dt = left;
  if (buffering) {
    w->bufS += dt;
    if (!w->wasBuffering)
      w->nStalls++;
  } else
    w->playS += dt;
  w->wasBuffering = buffering;
  double seen = w->bufS + w->playS;
  int stalled = buffering && w->nStalls >= 2 && seen >= SW_MIN_WATCH_S && w->bufS >= SW_MIN_BUF_S &&
                w->bufS >= SW_FRACTION * seen;
  w->done = stalled || seen >= SW_WATCH_S;
  return stalled;
}
#endif
