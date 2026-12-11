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

/* A fast quartile can reject occasional upload stalls. Ignore implausible samples
   (including a driver that returned straight away despite interval 1). */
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
static inline int pace_for_video(int base, float fps) {
  return base == 60 && ((fps > 24.9f && fps < 25.1f) || (fps > 49.9f && fps < 50.1f)) ? 50 : base;
}
#endif
