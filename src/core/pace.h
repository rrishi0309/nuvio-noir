/* Frame pacing: every frame starts a fixed period after the last one, so motion stays even. The
   period is one of a few steps that divide the display's refresh (60, 30, 20 a second on a 60 Hz TV); a screen that
   keeps running late steps down at once, and steps back up after a calm while. Also keeps the numbers that say whether
   frames really were even (period spread, worst frame, late frames). */
#ifndef SB_PACE_H
#define SB_PACE_H
void pace_init(void);
void pace_wait(double workMs); /* after the swap: sleeps until the next frame is due */
void pace_set_hz(int hz); /* the rate the screen takes frames at, as measured (48 on a webOS 4 TV) */
double pace_period(void); /* the current step, ms */
void pace_report(char *out, int cap); /* the numbers since the last report, then starts again */
/* per-screen numbers for a stress run: frames are counted against the tag set before them */
void pace_tag(int tag); /* 0..31 */
void pace_tag_report(const char *const *names, int n); /* prints p50 / p95 / worst / late frames per tag */
void pace_observe(void); /* SB_VSYNC=1: time the frames the driver paces */

/* Only a settled TV Home can use the slower clock. Raw pointer/key events and
   app actions (including a phone remote) both restart the idle interval. */
enum { PACE_IDLE_SECONDS = 30, PACE_IDLE_MS = 33 };
typedef struct {
  double appIdle, inputIdle;
  int home, overlay, moving, video, pictures, probing;
} PaceHome;
static inline int pace_home_idle(PaceHome h) {
  return h.appIdle >= PACE_IDLE_SECONDS && h.inputIdle >= PACE_IDLE_SECONDS && h.home && !h.overlay &&
         !h.moving && !h.video && !h.pictures && !h.probing;
}
static inline int pace_idle_wait_ms(unsigned workMs) {
  return workMs < PACE_IDLE_MS ? PACE_IDLE_MS - (int)workMs : 0;
}

/* Ignore implausible intervals, including drivers that return immediately
   despite swap interval 1. The UI has a 60 Hz ceiling. */
static inline int pace_refresh(float ms) {
  const int rates[] = { 48, 50, 60, 120 };
  float closest = 0.6f;
  int hz = 0;
  for (int i = 0; i < 4; i++) {
    float d = ms - 1000.0f / rates[i];
    if (d < 0)
      d = -d;
    if (d < closest) {
      closest = d;
      hz = rates[i];
    }
  }
  return hz > 60 ? 60 : hz;
}
/* The lower quartile alone can select a short burst from a mixed sample.
   Require a two-thirds majority around the median and leave the current
   target alone when the driver is still settling. Input is sorted. */
static inline int pace_probe_rate(const float *sorted, int count) {
  if (count < 3)
    return 0;
  float median = sorted[count / 2];
  int rate = pace_refresh(median);
  if (!rate)
    return 0;
  int matches = 0;
  for (int i = 0; i < count; i++)
    if (sorted[i] > median - 1 && sorted[i] < median + 1 && pace_refresh(sorted[i]) == rate)
      matches++;
  return matches * 3 >= count * 2 ? rate : 0;
}
static inline int pace_for_video(int base, float fps) {
  return base == 60 && ((fps > 24.9f && fps < 25.1f) || (fps > 49.9f && fps < 50.1f)) ? 50 : base;
}
#endif
